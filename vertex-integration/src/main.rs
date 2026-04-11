use std::sync::Arc;
use tokio::sync::RwLock;
use tokio::time::{interval, Duration};
use warp::Filter;

use vitalswarm_vertex::{initial_state, tick, SharedState};

#[tokio::main]
async fn main() {
    let state: SharedState = Arc::new(RwLock::new(initial_state()));

    // Background tick every 2 seconds to simulate swarm activity
    let tick_state = Arc::clone(&state);
    tokio::spawn(async move {
        let mut timer = interval(Duration::from_secs(2));
        loop {
            timer.tick().await;
            let mut s = tick_state.write().await;
            tick(&mut s);
        }
    });

    let state_filter = {
        let s = Arc::clone(&state);
        warp::any().map(move || Arc::clone(&s))
    };

    // GET /api/swarm
    let swarm_route = warp::path!("api" / "swarm")
        .and(warp::get())
        .and(state_filter)
        .and_then(get_swarm);

    // CORS: allow the dashboard served on any origin
    let cors = warp::cors()
        .allow_any_origin()
        .allow_methods(vec!["GET"])
        .allow_headers(vec!["Content-Type"]);

    println!("vertex_bridge listening on http://127.0.0.1:8787");
    warp::serve(swarm_route.with(cors))
        .run(([127, 0, 0, 1], 8787))
        .await;
}

async fn get_swarm(
    state: SharedState,
) -> Result<impl warp::Reply, warp::Rejection> {
    let s = state.read().await;
    Ok(warp::reply::json(&*s))
}
