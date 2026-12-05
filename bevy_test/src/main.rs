//! main.rs
//! Wiring only: plugins, the fixed clock, and which system runs in which schedule.
//!   Startup     init::init      spawn the data
//!   FixedUpdate update::tick    input -> sim, at default::TICK_HZ
//!   Update      draw::draw      sim -> Transform, interpolated; Bevy renders it

mod default;
mod draw;
mod game;
mod init;
mod update;

use std::sync::atomic::{AtomicU32, Ordering};

use bevy::prelude::*;
use wasm_bindgen::prelude::*;

use game::Counters;

fn main() {
    App::new()
        .add_plugins(DefaultPlugins.set(WindowPlugin {
            primary_window: Some(Window {
                title: "bevy_test".into(),
                canvas: Some(default::CANVAS_SELECTOR.into()),
                fit_canvas_to_parent: true,
                prevent_default_event_handling: true,
                ..default()
            }),
            ..default()
        }))
        .insert_resource(Time::<Fixed>::from_hz(default::TICK_HZ))
        .init_resource::<Counters>()
        .add_systems(Startup, init::init)
        .add_systems(FixedUpdate, update::tick)
        .add_systems(Update, draw::draw)
        .add_systems(Last, publish_counters)
        .run();
}

// Read-only window onto the state for headless checks, like three_test's window.__g.
static TICKS: AtomicU32 = AtomicU32::new(0);
static FRAMES: AtomicU32 = AtomicU32::new(0);

fn publish_counters(c: Res<Counters>) {
    TICKS.store(c.ticks, Ordering::Relaxed);
    FRAMES.store(c.frames, Ordering::Relaxed);
}

#[wasm_bindgen]
pub fn ticks() -> u32 {
    TICKS.load(Ordering::Relaxed)
}

#[wasm_bindgen]
pub fn frames() -> u32 {
    FRAMES.load(Ordering::Relaxed)
}
