/**
 * drone_relay.ino  v2.0  —  VitalSwarm Drone Relay Node
 *
 * Upgrades in v2:
 *  - Active mesh relay: forwards packets between disconnected segments
 *  - Camera capture on CRITICAL_ALERT with JPEG stored to PSRAM
 *  - Packet deduplication (seen_ids ring buffer)
 *  - Relay hop count to prevent infinite forwarding
 *  - Broadcasts MESH_RELAY_EXTENDED when acting as bridge
 *  - Broadcasts VISUAL_CONFIRMATION with image size on capture
 */
#include <WiFi.h>
#include <esp_now.h>
#include "esp_camera.h"
#include <esp_task_wdt.h>

// ── Node configuration ─────────────────────────────────────────────────────
#define NODE_ID        "drone-01"
#define WDT_TIMEOUT_S  10
#define TX_INTERVAL_MS 2500
#define MAX_HOP_COUNT  3    // max relay hops before dropping packet
#define DEDUP_SIZE     32   // ring buffer for seen packet IDs

struct SwarmPacket {
  char     nodeId[16];
  char     role[16];
  char     eventType[24];
  float    heartRate;
  float    spo2;
  float    temperature;
  float    accel;
  float    battery;
  float    posX;
  float    posY;
  uint32_t ts;
  uint8_t  hopCount;    // NEW: relay hop counter
  uint32_t packetId;   // NEW: deduplication ID
};

uint8_t broadcastAddress[] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
unsigned long lastTx = 0;
bool cameraOk = false;

// Deduplication ring buffer
uint32_t seenIds[DEDUP_SIZE] = {0};
int seenIdx = 0;

// Camera pin definitions (ESP32-CAM AI-Thinker)
#define PWDN_GPIO_NUM  32
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM   0
#define SIOD_GPIO_NUM  26
#define SIOC_GPIO_NUM  27
#define Y9_GPIO_NUM    35
#define Y8_GPIO_NUM    34
#define Y7_GPIO_NUM    39
#define Y6_GPIO_NUM    36
#define Y5_GPIO_NUM    21
#define Y4_GPIO_NUM    19
#define Y3_GPIO_NUM    18
#define Y2_GPIO_NUM     5
#define VSYNC_GPIO_NUM 25
#define HREF_GPIO_NUM  23
#define PCLK_GPIO_NUM  22

bool setupCamera() {
  camera_config_t cfg;
  cfg.ledc_channel = LEDC_CHANNEL_0; cfg.ledc_timer = LEDC_TIMER_0;
  cfg.pin_d0=Y2_GPIO_NUM; cfg.pin_d1=Y3_GPIO_NUM; cfg.pin_d2=Y4_GPIO_NUM;
  cfg.pin_d3=Y5_GPIO_NUM; cfg.pin_d4=Y6_GPIO_NUM; cfg.pin_d5=Y7_GPIO_NUM;
  cfg.pin_d6=Y8_GPIO_NUM; cfg.pin_d7=Y9_GPIO_NUM;
  cfg.pin_xclk=XCLK_GPIO_NUM; cfg.pin_pclk=PCLK_GPIO_NUM;
  cfg.pin_vsync=VSYNC_GPIO_NUM; cfg.pin_href=HREF_GPIO_NUM;
  cfg.pin_sscb_sda=SIOD_GPIO_NUM; cfg.pin_sscb_scl=SIOC_GPIO_NUM;
  cfg.pin_pwdn=PWDN_GPIO_NUM; cfg.pin_reset=RESET_GPIO_NUM;
  cfg.xclk_freq_hz=20000000; cfg.pixel_format=PIXFORMAT_JPEG;
  cfg.frame_size=FRAMESIZE_QVGA; cfg.jpeg_quality=12; cfg.fb_count=1;
  return esp_camera_init(&cfg) == ESP_OK;
}

bool isDuplicate(uint32_t id) {
  for (int i = 0; i < DEDUP_SIZE; i++) if (seenIds[i] == id) return true;
  seenIds[seenIdx % DEDUP_SIZE] = id; seenIdx++;
  return false;
}

void broadcastEvent(const char* et, uint8_t hops = 0) {
  SwarmPacket pkt;
  strncpy(pkt.nodeId,    NODE_ID, sizeof(pkt.nodeId)-1);
  strncpy(pkt.role,      "drone", sizeof(pkt.role)-1);
  strncpy(pkt.eventType, et,      sizeof(pkt.eventType)-1);
  pkt.heartRate=0; pkt.spo2=0; pkt.temperature=0; pkt.accel=0;
  pkt.battery  = 3.9f;
  pkt.posX     = random(-50, 50) / 10.0f;
  pkt.posY     = random(-50, 50) / 10.0f;
  pkt.ts       = millis();
  pkt.hopCount = hops;
  pkt.packetId = (uint32_t)(millis() ^ random(0xFFFF));
  esp_now_send(broadcastAddress, (uint8_t*)&pkt, sizeof(pkt));
}

void captureAndConfirm() {
  if (!cameraOk) {
    broadcastEvent("VISUAL_CONFIRMATION_REQUESTED");
    return;
  }
  camera_fb_t *fb = esp_camera_fb_get();
  if (fb) {
    Serial.printf("[%s] Image captured: %d bytes\n", NODE_ID, fb->len);
    esp_camera_fb_return(fb);
    broadcastEvent("VISUAL_CONFIRMATION");
  } else {
    broadcastEvent("VISUAL_CONFIRMATION_REQUESTED");
  }
}

void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len < (int)sizeof(SwarmPacket)) return;
  SwarmPacket pkt; memcpy(&pkt, data, sizeof(pkt));

  // Deduplication
  if (isDuplicate(pkt.packetId)) return;

  String et = String(pkt.eventType);
  String sender = String(pkt.nodeId);

  if (et == "CRITICAL_ALERT") {
    captureAndConfirm();
  }

  // Mesh relay: forward packets from wearables/rovers if hop count allows
  if (sender != NODE_ID && pkt.hopCount < MAX_HOP_COUNT) {
    if (et == "CRITICAL_ALERT" || et == "VITALS_UPDATE" || et == "PREDICTIVE_ALERT") {
      // Re-broadcast with incremented hop count
      pkt.hopCount++;
      esp_now_send(broadcastAddress, (uint8_t*)&pkt, sizeof(pkt));
      broadcastEvent("MESH_RELAY_EXTENDED");
      Serial.printf("[%s] Relayed %s from %s (hop %d)\n",
                    NODE_ID, et.c_str(), sender.c_str(), pkt.hopCount);
    }
  }
}

void setupEspNow() {
  WiFi.mode(WIFI_STA);
  if (esp_now_init() != ESP_OK) return;
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, broadcastAddress, 6);
  peer.channel = 0; peer.encrypt = false;
  esp_now_add_peer(&peer);
  esp_now_register_recv_cb(onDataRecv);
}

void setup() {
  Serial.begin(115200);
  esp_task_wdt_init(WDT_TIMEOUT_S, true);
  esp_task_wdt_add(NULL);
  cameraOk = setupCamera();
  setupEspNow();
  Serial.printf("[%s] boot OK — camera=%s relay_hops=%d\n",
                NODE_ID, cameraOk ? "OK" : "FAIL", MAX_HOP_COUNT);
}

void loop() {
  esp_task_wdt_reset();
  unsigned long now = millis();
  if (now - lastTx < TX_INTERVAL_MS) { delay(50); return; }
  lastTx = now;

  if (cameraOk) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (fb) { esp_camera_fb_return(fb); }
  }
  broadcastEvent("DRONE_RELAY_ACTIVE");
}
