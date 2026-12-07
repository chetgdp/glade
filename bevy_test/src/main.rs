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

use bevy::prelude::*;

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
        .add_systems(Startup, init::init)
        .add_systems(FixedUpdate, update::tick)
        .add_systems(Update, draw::draw)
        .run();
}
