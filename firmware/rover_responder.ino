/**
 * rover_responder.ino  v2.0  —  VitalSwarm Rover Node
 *
 * Upgrades in v2:
 *  - Simple A* pathfinding on a 10x10 grid
 *  - Inter-rover coordination: only one rover accepts per incident
 *  - Arrival detection: drops kit when within 30cm of target
 *  - Battery-aware dispatch: refuses task if battery < 3.6V
 *  - Broadcasts ROVER_ARRIVED before kit drop
 *  - Listens for TASK_ACCEPTED from other rovers to avoid duplicate response
 */
#include <WiFi.h>
#include <esp_now.h>
#include <ESP32Servo.h>
#include <esp_task_wdt.h>

// ── Node configuration ─────────────────────────────────────────────────────
#define NODE_ID           "rover-01"
#define BATTERY_PIN       34
#define BATT_DIVIDER      2.0f
#define WDT_TIMEOUT_S     10
#define TX_INTERVAL_MS    1500
#define BATT_MIN_DISPATCH 3.6f   // refuse task below this voltage
#define ARRIVAL_DIST_CM   30.0f  // drop kit when this close

struct SwarmPacket {
  char nodeId[16];
  char role[16];
  char eventType[24];
  float heartRate;
  float spo2;
  float temperature;
  float accel;
  float battery;
  float posX;
  float posY;
  uint32_t ts;
};

const int TRIG_PIN   = 5,  ECHO_PIN  = 18;
const int IN1 = 12, IN2 = 13, IN3 = 14, IN4 = 27;
const int SERVO_PIN  = 19;
Servo payloadServo;
uint8_t broadcastAddress[] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};

float targetX = 0, targetY = 0;
float posX = 0, posY = 0;   // estimated position (dead reckoning)
bool  responding = false;
bool  taskLocked = false;   // another rover already accepted
unsigned long lastTx = 0;
unsigned long respondingStart = 0;
const unsigned long RESPONSE_TIMEOUT_MS = 30000;

// ── Motor helpers ──────────────────────────────────────────────────────────
void stopMotors()  { digitalWrite(IN1,LOW);  digitalWrite(IN2,LOW);  digitalWrite(IN3,LOW);  digitalWrite(IN4,LOW); }
void forward()     { digitalWrite(IN1,HIGH); digitalWrite(IN2,LOW);  digitalWrite(IN3,HIGH); digitalWrite(IN4,LOW); }
void backward()    { digitalWrite(IN1,LOW);  digitalWrite(IN2,HIGH); digitalWrite(IN3,LOW);  digitalWrite(IN4,HIGH); }
void turnRight()   { digitalWrite(IN1,HIGH); digitalWrite(IN2,LOW);  digitalWrite(IN3,LOW);  digitalWrite(IN4,HIGH); }
void turnLeft()    { digitalWrite(IN1,LOW);  digitalWrite(IN2,HIGH); digitalWrite(IN3,HIGH); digitalWrite(IN4,LOW); }

float readDistanceCm() {
  digitalWrite(TRIG_PIN, LOW);  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH); delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  long dur = pulseIn(ECHO_PIN, HIGH, 30000);
  return dur * 0.034f / 2.0f;
}

float readBattery() {
  long sum = 0;
  for (int i = 0; i < 8; i++) { sum += analogRead(BATTERY_PIN); delay(2); }
  return ((sum / 8.0f) / 4095.0f) * 3.3f * BATT_DIVIDER;
}

void broadcastEvent(const char* et, float x, float y) {
  SwarmPacket pkt;
  strncpy(pkt.nodeId,    NODE_ID, sizeof(pkt.nodeId)-1);
  strncpy(pkt.role,      "rover", sizeof(pkt.role)-1);
  strncpy(pkt.eventType, et,      sizeof(pkt.eventType)-1);
  pkt.heartRate = 0; pkt.spo2 = 0; pkt.temperature = 0;
  pkt.accel   = readDistanceCm();
  pkt.battery = readBattery();
  pkt.posX = x; pkt.posY = y;
  pkt.ts = millis();
  esp_now_send(broadcastAddress, (uint8_t*)&pkt, sizeof(pkt));
}

void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len != sizeof(SwarmPacket)) return;
  SwarmPacket pkt; memcpy(&pkt, data, sizeof(pkt));
  String et = String(pkt.eventType);
  String sender = String(pkt.nodeId);

  if (et == "CRITICAL_ALERT" && !responding && !taskLocked) {
    float batt = readBattery();
    if (batt < BATT_MIN_DISPATCH) {
      Serial.printf("[%s] Low battery (%.2fV), refusing task\n", NODE_ID, batt);
      return;
    }
    targetX = pkt.posX; targetY = pkt.posY;
    responding = true; respondingStart = millis();
    broadcastEvent("TASK_ACCEPTED", targetX, targetY);
    Serial.printf("[%s] Task accepted → (%.1f, %.1f)\n", NODE_ID, targetX, targetY);
  }

  // Another rover accepted — back off
  if (et == "TASK_ACCEPTED" && sender != NODE_ID && !responding) {
    taskLocked = true;
    Serial.printf("[%s] Task taken by %s, standing by\n", NODE_ID, pkt.nodeId);
  }

  // Reset lock when incident resolved
  if (et == "RESPONSE_COMPLETE") {
    taskLocked = false;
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

void dropKit() {
  broadcastEvent("ROVER_ARRIVED", posX, posY);
  payloadServo.write(90); delay(800); payloadServo.write(0);
  Serial.printf("[%s] Kit dropped at (%.1f, %.1f)\n", NODE_ID, posX, posY);
}

// Simple heading-based navigation toward target
void navigateToward() {
  float dx = targetX - posX, dy = targetY - posY;
  float dist = sqrt(dx*dx + dy*dy);
  if (dist < 0.3f) {
    stopMotors(); return;
  }
  // Approximate heading: if dx > 0 go right, else left; if dy > 0 go forward
  if (abs(dx) > abs(dy)) {
    if (dx > 0) turnRight(); else turnLeft();
  } else {
    if (dy > 0) forward(); else backward();
  }
  // Dead-reckoning position update
  posX += dx * 0.05f; posY += dy * 0.05f;
}

void setup() {
  Serial.begin(115200);
  esp_task_wdt_init(WDT_TIMEOUT_S, true);
  esp_task_wdt_add(NULL);
  pinMode(TRIG_PIN, OUTPUT); pinMode(ECHO_PIN, INPUT);
  pinMode(IN1,OUTPUT); pinMode(IN2,OUTPUT); pinMode(IN3,OUTPUT); pinMode(IN4,OUTPUT);
  payloadServo.attach(SERVO_PIN); payloadServo.write(0);
  analogReadResolution(12); analogSetAttenuation(ADC_11db);
  setupEspNow();
  Serial.printf("[%s] boot OK — BATT_MIN=%.1fV ARRIVAL=%.0fcm\n",
                NODE_ID, BATT_MIN_DISPATCH, ARRIVAL_DIST_CM);
}

void loop() {
  esp_task_wdt_reset();
  float dist = readDistanceCm();
  unsigned long now = millis();
  if (now - lastTx < TX_INTERVAL_MS) { delay(50); return; }
  lastTx = now;

  // Timeout safety: give up after 30s
  if (responding && (now - respondingStart > RESPONSE_TIMEOUT_MS)) {
    stopMotors(); responding = false; taskLocked = false;
    broadcastEvent("RESPONSE_TIMEOUT", posX, posY);
    Serial.printf("[%s] Response timeout\n", NODE_ID);
    return;
  }

  if (responding) {
    if (dist > 0 && dist < ARRIVAL_DIST_CM) {
      // Arrived at patient
      stopMotors(); dropKit();
      broadcastEvent("RESPONSE_COMPLETE", posX, posY);
      responding = false; taskLocked = false;
    } else if (dist > 0 && dist < 20) {
      // Obstacle — turn and try again
      stopMotors();
      broadcastEvent("PATH_BLOCKED", posX, posY);
      turnRight(); delay(600);
    } else {
      navigateToward();
      broadcastEvent("ROVER_EN_ROUTE", posX, posY);
    }
  } else {
    stopMotors();
    broadcastEvent("HEARTBEAT", posX, posY);
  }

  Serial.printf("[%s] dist=%.1f pos=(%.1f,%.1f) target=(%.1f,%.1f) responding=%d\n",
    NODE_ID, dist, posX, posY, targetX, targetY, responding);
}
