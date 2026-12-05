//! init.rs
//! One-time startup: spawn the entities described by default.rs.

use bevy::core_pipeline::tonemapping::Tonemapping;
use bevy::prelude::*;

use crate::default::*;
use crate::game::Spin;

fn rgb([r, g, b]: [u8; 3]) -> Color {
    Color::srgb_u8(r, g, b)
}

pub fn init(
    mut commands: Commands,
    mut meshes: ResMut<Assets<Mesh>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    commands.insert_resource(ClearColor(rgb(CLEAR_RGB)));
    commands.insert_resource(GlobalAmbientLight {
        color: rgb(AMBIENT_RGB),
        brightness: AMBIENT_BRIGHTNESS,
        ..default()
    });

    commands.spawn((
        Camera3d::default(),
        // The default tonemapper needs the LUT feature (ktx2 + zstd); this one is analytic.
        Tonemapping::AcesFitted,
        Projection::Perspective(PerspectiveProjection {
            fov: FOV_DEG.to_radians(),
            ..default()
        }),
        Transform::from_translation(Vec3::from_array(CAMERA_POS)).looking_at(Vec3::ZERO, Vec3::Y),
    ));

    commands.spawn((
        Mesh3d(meshes.add(Cuboid::from_length(CUBE_SIZE))),
        MeshMaterial3d(materials.add(StandardMaterial {
            base_color: rgb(CUBE_RGB),
            perceptual_roughness: CUBE_ROUGHNESS,
            ..default()
        })),
        Transform::IDENTITY,
        Spin::default(),
    ));

    commands.spawn((
        DirectionalLight {
            color: rgb(SUN_RGB),
            illuminance: SUN_LUX,
            ..default()
        },
        Transform::from_translation(Vec3::from_array(SUN_POS)).looking_at(Vec3::ZERO, Vec3::Y),
    ));
}
