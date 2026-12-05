//! game.rs
//! THE data. Bevy stores it in ECS tables instead of one `g`:
//! components are rows on entities, resources are singletons.
//! Everything here is plain data. Systems in update.rs and draw.rs transform it.

use bevy::prelude::*;

/// Simulated cube orientation, radians about x and y.
/// `prev` is the value one tick ago, kept for render interpolation.
/// Written only by update.rs (FixedUpdate). Read by draw.rs.
#[derive(Component, Default, Clone, Copy)]
pub struct Spin {
    pub rot: Vec2,
    pub prev: Vec2,
}

/// Counters the headless check reads through the exported functions in main.rs.
#[derive(Resource, Default)]
pub struct Counters {
    pub ticks: u32,
    pub frames: u32,
}
