# VitalSwarm-Vertex 

Track 1 "Ghost in the Machine" — Vertex Swarm Challenge 2026

A decentralized rural healthcare swarm where ESP32 wearables, rover responders, and a relay drone coordinate over a peer-to-peer mesh **without any cloud orchestrator**.

---

## What's New in v5

| Layer | Upgrade |
|---|---|
| Bridge | Full mesh topology engine: RSSI simulation, packet loss, latency, bandwidth per link; node position persistence with smooth movement; relay path history; `GET /api/mesh` endpoint; WebSocket pushes mesh state on every tick |
| Dashboard | New **Mesh** tab: live topology canvas (60fps), RSSI-colored links, relay path history, link detail panel, 6 mesh KPIs; Mesh button in header; neighbor count in node table |
| Firmware | v2 — Kalman-filtered accel, real SpO2 ratio, trend-based predictive alerts, battery-aware dispatch, rover task negotiation, drone mesh relay with deduplication |

---

## Project Structure

```
firmware/
  wearable_vitals.ino   — SpO2/HR/temp/accel sensing + predictive alerts
  rover_responder.ino   — task negotiation, heading navigation, kit drop
  drone_relay.ino       — mesh relay, packet dedup, camera capture

vertex-integration/
  vertex_bridge.py      — REST + WebSocket bridge v5 (Python, active)
  src/lib.rs            — Rust types (reference)
  src/main.rs           — Rust bridge (alternative backend)

dashboard/
  index.html            — 8-tab dashboard UI (Overview, Nodes, Vitals, Mesh, Log, Manage, Scenarios, Incidents)
  swarm_ws.js           — rendering engine v5
```

---

## Hardware

### Wearable Nodes (×3)
- ESP32 DevKit V1
- MAX30102 — heart rate + SpO2
- MLX90614 — contactless temperature
- MPU6050 — motion / fall detection
- LiPo battery + charging module

### Rover Nodes (×3)
- ESP32 DevKit V1
- 4WD chassis + L298N motor driver
- HC-SR04 ultrasonic obstacle sensor
- SG90 servo for medical kit drop
- LiPo battery

### Relay Drone (×1)
- ESP32-CAM (AI-Thinker)
- Camera module (QVGA JPEG)
- LiPo battery + lightweight frame

---

## Run Locally

### 1. Firmware
Flash each `.ino` to the matching ESP32 board type via Arduino IDE.
Change `#define NODE_ID` at the top of each sketch before flashing.

### 2. Vertex Bridge (Python — no install needed)
```bash
cd vertex-integration
python vertex_bridge.py
```
- REST API: `http://127.0.0.1:8787`
- WebSocket push: `ws://127.0.0.1:8787/ws`
- Mesh topology: `http://127.0.0.1:8787/api/mesh`

### 3. Dashboard
```bash
cd dashboard
python -m http.server 8080
```
Open `http://127.0.0.1:8080`

---

## API Reference

| Method | Path | Description |
|---|---|---|
| GET | `/api/swarm` | Full swarm state + events + mesh_health |
| GET | `/api/nodes` | Node list with health, vitals, trend, position, neighbors |
| POST | `/api/nodes` | Add node `{ node_id, role }` |
| DELETE | `/api/nodes/{id}` | Remove node |
| GET | `/api/stats` | Aggregate stats + vitals history + mesh stats |
| GET | `/api/incidents` | Incident timeline with relay paths |
| GET | `/api/mesh` | Full mesh topology (links, relay_paths, RSSI, latency) |
| GET | `/api/metrics` | Prometheus metrics |
| POST | `/api/swarm/trigger` | Inject event `{ node_id, event_type }` |
| DELETE | `/api/swarm/events` | Clear event log |
| GET | `/ws` | WebSocket live push (state + mesh) |

---

## Dashboard Tabs

| Tab | What it shows |
|---|---|
| Overview | Live swarm map (60fps, RSSI-colored links), activity sparkline, consensus ring, node roster |
| Nodes | Full node table with online status, battery, event count, neighbor count, last seen |
| Vitals | Per-wearable HR/SpO2/temp charts with trend history |
| Mesh | Live topology canvas with RSSI-colored links, relay path history, link quality details |
| Log | Filterable event log with CSV export |
| Manage Nodes | Add/remove nodes, quick-add buttons, node cards with neighbor count |
| Scenarios | 4 pre-built demo scenarios (mass casualty, network split, low battery, full recovery) |
| Incidents | Real-time incident timeline: detected → dispatched → en route → resolved |

---

## Mesh Topology (v5)

The bridge simulates a full IEEE 802.11-style mesh topology:

- **Link quality**: RSSI (dBm), packet loss (%), latency (ms), bandwidth (kbps) per node pair
- **Active links**: links with distance < 8m and packet loss < 80%
- **Node movement**: nodes drift slowly (drone fastest, wearables slowest), links update every 6s
- **Relay paths**: drone bridges packets between disconnected segments, recorded with from/via/to/timestamp
- **Mesh health**: weighted score of online nodes (60%) + active link ratio (40%) - critical penalty

---

## Hackathon Alignment

- **Innovation**: Predictive alerts + full mesh topology visualization with RSSI/latency/relay tracking
- **Decentralized**: No cloud broker — ESP-NOW mesh, Python bridge is local-only
- **Robustness**: Drone relays packets between disconnected segments; rovers negotiate tasks; watchdog timers on all firmware
- **Developer Clarity**: Separated firmware, bridge, dashboard; full API docs; 8-tab dashboard
