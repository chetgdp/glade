//! default.rs
//! Every tunable number, in one place, with where it came from.
//! No magic numbers in update.rs or draw.rs.

/// Fixed simulation rate. Same 64 Hz as raylib_3D_test and three_test (Source tick rate).
pub const TICK_HZ: f64 = 64.0;

/// Cube spin, rad/s about x and y. Same values as three_test/src/default.js.
pub const SPIN_RATE_X: f32 = 0.6;
pub const SPIN_RATE_Y: f32 = 1.0;

/// Cube edge, metres. Same as three_test.
pub const CUBE_SIZE: f32 = 1.4;
/// Cube colour 0xb03a2e and roughness 0.6, same as three_test.
pub const CUBE_RGB: [u8; 3] = [0xb0, 0x3a, 0x2e];
pub const CUBE_ROUGHNESS: f32 = 0.6;

/// Sky / clear colour 0xcfdbe3, same as three_test and web/app.css.
pub const CLEAR_RGB: [u8; 3] = [0xcf, 0xdb, 0xe3];

/// Camera at (0, 0.8, 4) looking at the origin, 60 degree vertical FOV. Same as three_test.
pub const CAMERA_POS: [f32; 3] = [0.0, 0.8, 4.0];
pub const FOV_DEG: f32 = 60.0;

/// Sun direction from (3, 4, 2) toward the origin, as three_test. Colour 0xfff1d6.
/// Illuminance is in lux (Bevy's physical units), not three.js's unitless 3.0:
/// 10_000 lx is Bevy's "overcast day" preset (light_consts::lux::OVERCAST_DAY).
pub const SUN_POS: [f32; 3] = [3.0, 4.0, 2.0];
pub const SUN_RGB: [u8; 3] = [0xff, 0xf1, 0xd6];
pub const SUN_LUX: f32 = 10_000.0;

/// Ambient fill colour 0xbfd2e0, as three_test. Brightness in cd/m^2 (Bevy default 80),
/// raised until the shaded faces read like three_test next to a 10_000 lx sun.
pub const AMBIENT_RGB: [u8; 3] = [0xbf, 0xd2, 0xe0];
pub const AMBIENT_BRIGHTNESS: f32 = 1500.0;

/// The canvas in web/app.html that Bevy draws into.
pub const CANVAS_SELECTOR: &str = "#c";
