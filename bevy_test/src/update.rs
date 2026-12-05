//! update.rs
//! input -> sim. Runs in FixedUpdate at TICK_HZ. Touches only sim data (Spin, Counters),
//! never Transform. There is no player input yet; the tick is the whole sim.

use bevy::prelude::*;

use crate::default::*;
use crate::game::{Counters, Spin};

pub fn tick(time: Res<Time<Fixed>>, mut spins: Query<&mut Spin>, mut counters: ResMut<Counters>) {
    let dt = time.delta_secs();
    let rate = Vec2::new(SPIN_RATE_X, SPIN_RATE_Y);
    for mut s in &mut spins {
        s.prev = s.rot;
        s.rot += rate * dt;
    }
    counters.ticks += 1;
}
