use chrono::Utc;
use rand::Rng;
use serde::{Deserialize, Serialize};
use std::sync::Arc;
use tokio::sync::RwLock;

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SwarmEvent {
    pub node_id: String,
    pub role: String,
    pub event_type: String,
    pub x: f32,
    pub y: f32,
    pub battery: f32,
    pub ts: i64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct Consensus {
    pub votes_received: u32,
    pub votes_required: u32,
    pub accepted: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SwarmState {
    pub status: String,
    pub consensus: Consensus,
    pub events: Vec<SwarmEvent>,
}

pub type SharedState = Arc<RwLock<SwarmState>>;

pub fn initial_state() -> SwarmState {
    SwarmState {
        status: "cloud-independent".into(),
        consensus: Consensus {
            votes_received: 5,
            votes_required: 5,
            accepted: true,
        },
        events: vec![
            SwarmEvent {
                node_id: "wearable-01".into(),
                role: "wearable".into(),
                event_type: "CRITICAL_ALERT".into(),
                x: -1.2,
                y: 3.4,
                battery: 3.9,
                ts: Utc::now().timestamp_millis(),
            },
            SwarmEvent {
                node_id: "rover-01".into(),
                role: "rover".into(),
                event_type: "TASK_ACCEPTED".into(),
                x: -1.2,
                y: 3.4,
                battery: 3.8,
                ts: Utc::now().timestamp_millis(),
            },
            SwarmEvent {
                node_id: "rover-02".into(),
                role: "rover".into(),
                event_type: "PATH_BLOCKED".into(),
                x: 1.1,
                y: 0.4,
                battery: 3.8,
                ts: Utc::now().timestamp_millis(),
            },
            SwarmEvent {
                node_id: "drone-01".into(),
                role: "drone".into(),
                event_type: "DRONE_RELAY_ACTIVE".into(),
                x: -0.5,
                y: 2.0,
                battery: 3.7,
                ts: Utc::now().timestamp_millis(),
            },
        ],
    }
}

/// Simulate a tick: randomly update one node's event and battery.
pub fn tick(state: &mut SwarmState) {
    let mut rng = rand::thread_rng();
    let events = [
        ("wearable-01", "wearable", "VITALS_UPDATE"),
        ("wearable-01", "wearable", "CRITICAL_ALERT"),
        ("rover-01", "rover", "ROVER_EN_ROUTE"),
        ("rover-01", "rover", "TASK_ACCEPTED"),
        ("rover-02", "rover", "PATH_BLOCKED"),
        ("rover-03", "rover", "HEARTBEAT"),
        ("drone-01", "drone", "DRONE_RELAY_ACTIVE"),
    ];
    let (node_id, role, event_type) = events[rng.gen_range(0..events.len())];
    let new_event = SwarmEvent {
        node_id: node_id.into(),
        role: role.into(),
        event_type: event_type.into(),
        x: rng.gen_range(-5.0_f32..5.0),
        y: rng.gen_range(-5.0_f32..5.0),
        battery: rng.gen_range(3.5_f32..4.2),
        ts: Utc::now().timestamp_millis(),
    };

    // Keep last 20 events
    state.events.push(new_event);
    if state.events.len() > 20 {
        state.events.remove(0);
    }

    let critical = state
        .events
        .iter()
        .filter(|e| e.event_type == "CRITICAL_ALERT")
        .count() as u32;
    state.consensus.votes_received = (5 + critical).min(7);
    state.consensus.accepted = state.consensus.votes_received >= state.consensus.votes_required;
}
