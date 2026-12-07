//! draw.rs
//! sim -> pixels. Runs in Update once per rendered frame. Reads Spin, writes only Transform;
//! Bevy's renderer turns Transform + mesh + material into the frame.

use bevy::prelude::*;

use crate::game::Spin;

pub fn draw(time: Res<Time<Fixed>>, mut q: Query<(&Spin, &mut Transform)>) {
    // Fraction of a tick the frame clock is ahead of the sim, 0..1.
    let alpha = time.overstep_fraction();
    for (s, mut t) in &mut q {
        let r = s.prev.lerp(s.rot, alpha);
        t.rotation = Quat::from_euler(EulerRot::XYZ, r.x, r.y, 0.0);
    }
}
