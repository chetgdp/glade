// WGSL shaders for 6ixshift (Full City of Toronto, Reverse-Z):
// 1. Directional Shadow Map (city + above-ground TTC vehicles)
// 2. Main Baseform PBR Pass (GGX + Hemisphere + 3x3 PCF Shadows + X-Ray Maquette Ghosting)
// 3. Reverse-Z Depth-Based 3D Tilted Focal Plane Tilt-Shift DoF + ACES Tonemapping
(function (root) {

  const UNIFORMS_WGSL = /* wgsl */`
struct FrameUniforms {
  viewProj      : mat4x4<f32>,
  invViewProj   : mat4x4<f32>,
  lightViewProj : mat4x4<f32>,
  camPos        : vec4<f32>,   // xyz = eye, w = timeSec
  sunDir        : vec4<f32>,   // xyz = normalized dir TO sun, w = intensity
  focalPlane    : vec4<f32>,   // xyz = unit normal of tilted 3D focal plane, w = -dot(n, focusPt)
  dofParams     : vec4<f32>,   // x = blurStrength, y = focusBandWidth, z = xray (0..1), w = aspect
  screenSize    : vec4<f32>,   // x = w, y = h, z = 1/w, w = 1/h
  sunColor      : vec4<f32>,   // rgb = sunColor, w = dynamic shadow normal bias
  skyColor      : vec4<f32>,   // rgb
  horizonColor  : vec4<f32>,   // rgb
};
`;

  // ---------------------------------------------------------------------------
  // 1. SHADOW MAP SHADERS (standard ortho depth32float, depthCompare: less)
  // ---------------------------------------------------------------------------
  const SHADOW_WGSL = UNIFORMS_WGSL + /* wgsl */`
@group(0) @binding(0) var<uniform> u : FrameUniforms;

@vertex
fn vs_city(
  @location(0) pos : vec3<f32>,
  @location(1) packedNM : u32
) -> @builtin(position) vec4<f32> {
  let _unused = packedNM;
  return u.lightViewProj * vec4<f32>(pos, 1.0);
}

@vertex
fn vs_vehicle(
  @location(0) localPos   : vec3<f32>,
  @location(1) localNorm  : vec3<f32>,
  @location(2) partId     : u32,
  @location(3) instPosYaw : vec4<f32>,
  @location(4) instMeta   : vec4<f32>
) -> @builtin(position) vec4<f32> {
  let _u1 = localNorm;
  let _u2 = partId;
  // Underground vehicles do not cast surface shadows
  if (instPosYaw.y < -0.5) {
    return vec4<f32>(2.0, 2.0, 2.0, 1.0);
  }
  let mode = u32(instMeta.x + 0.5);
  var dims = vec3<f32>(4.2, 4.6, 28.0);
  if (mode == 1u) { dims = vec3<f32>(4.8, 5.2, 72.0); }
  else if (mode == 2u) { dims = vec3<f32>(4.4, 4.8, 46.0); }

  let yaw = instPosYaw.w;
  let cy = cos(yaw);
  let sy = sin(yaw);
  let p = localPos * dims;
  let wp = vec3<f32>(
    instPosYaw.x + p.x * cy + p.z * sy,
    instPosYaw.y + p.y,
    instPosYaw.z - p.x * sy + p.z * cy
  );
  return u.lightViewProj * vec4<f32>(wp, 1.0);
}
`;

  // ---------------------------------------------------------------------------
  // 2. MAIN BASEFORM PBR + X-RAY SHADER (Reverse-Z)
  // ---------------------------------------------------------------------------
  const SCENE_WGSL = UNIFORMS_WGSL + /* wgsl */`
@group(0) @binding(0) var<uniform> u : FrameUniforms;
@group(0) @binding(1) var shadowMap : texture_depth_2d;
@group(0) @binding(2) var shadowSampler : sampler_comparison;

struct VSOut {
  @builtin(position) clipPos : vec4<f32>,
  @location(0) worldPos      : vec3<f32>,
  @location(1) worldNorm     : vec3<f32>,
  @location(2) @interpolate(flat) matId : u32,
  @location(3) @interpolate(flat) extra : f32, // routeId
};

fn unpackNormal(packed : u32) -> vec3<f32> {
  let nx = (f32(packed & 255u) / 255.0) * 2.0 - 1.0;
  let ny = (f32((packed >> 8u) & 255u) / 255.0) * 2.0 - 1.0;
  let nz = (f32((packed >> 16u) & 255u) / 255.0) * 2.0 - 1.0;
  return normalize(vec3<f32>(nx, ny, nz));
}

@vertex
fn vs_city(
  @location(0) pos      : vec3<f32>,
  @location(1) packedNM : u32
) -> VSOut {
  var o : VSOut;
  o.clipPos = u.viewProj * vec4<f32>(pos, 1.0);
  o.worldPos = pos;
  o.worldNorm = unpackNormal(packedNM);
  o.matId = (packedNM >> 24u) & 255u;
  o.extra = 0.0;
  return o;
}

@vertex
fn vs_vehicle(
  @location(0) localPos   : vec3<f32>,
  @location(1) localNorm  : vec3<f32>,
  @location(2) partId     : u32,
  @location(3) instPosYaw : vec4<f32>,
  @location(4) instMeta   : vec4<f32>
) -> VSOut {
  let mode = u32(instMeta.x + 0.5); // 0=streetcar, 1=subway, 2=LRT
  let yaw = instPosYaw.w;
  let cy = cos(yaw);
  let sy = sin(yaw);

  var dims = vec3<f32>(4.2, 4.6, 28.0);
  var matBase = 20u;
  if (mode == 1u) {
    dims = vec3<f32>(4.8, 5.2, 72.0);
    matBase = 30u;
  } else if (mode == 2u) {
    dims = vec3<f32>(4.4, 4.8, 46.0);
    matBase = 40u;
  }

  let p = localPos * dims;
  let wp = vec3<f32>(
    instPosYaw.x + p.x * cy + p.z * sy,
    instPosYaw.y + p.y,
    instPosYaw.z - p.x * sy + p.z * cy
  );
  let wn = normalize(vec3<f32>(
    localNorm.x * cy + localNorm.z * sy,
    localNorm.y,
    -localNorm.x * sy + localNorm.z * cy
  ));

  var o : VSOut;
  o.clipPos = u.viewProj * vec4<f32>(wp, 1.0);
  o.worldPos = wp;
  o.worldNorm = wn;
  o.matId = matBase + partId;
  o.extra = instMeta.y;
  return o;
}

struct MatProps {
  albedo    : vec3<f32>,
  roughness : f32,
  metallic  : f32,
  emissive  : vec3<f32>,
};

fn getMaterial(matId : u32, worldPos : vec3<f32>, extra : f32) -> MatProps {
  var m : MatProps;
  m.albedo = vec3<f32>(0.80, 0.78, 0.74);
  m.roughness = 0.85;
  m.metallic = 0.0;
  m.emissive = vec3<f32>(0.0);

  switch (matId) {
    case 0u: { // Limestone / pale concrete
      let hTint = clamp(worldPos.y / 140.0, 0.0, 1.0) * 0.07;
      m.albedo = vec3<f32>(0.82 + hTint, 0.80 + hTint, 0.76 + hTint);
      m.roughness = 0.84;
    }
    case 1u: { // Dark satin glass skyscraper
      let hGrad = clamp(worldPos.y / 240.0, 0.0, 1.0) * 0.10;
      m.albedo = vec3<f32>(0.18 + hGrad * 0.5, 0.25 + hGrad * 0.7, 0.33 + hGrad);
      m.roughness = 0.24;
      m.metallic = 0.38;
    }
    case 2u: { // Warm Toronto brick midrise
      m.albedo = vec3<f32>(0.68, 0.44, 0.34);
      m.roughness = 0.86;
    }
    case 3u: { // White / silver landmark (CN Tower, FCP, Rogers dome)
      m.albedo = vec3<f32>(0.93, 0.94, 0.96);
      m.roughness = 0.40;
      m.metallic = 0.14;
    }
    case 4u: { // Urban ground matte slate
      m.albedo = vec3<f32>(0.30, 0.32, 0.35);
      m.roughness = 0.92;
    }
    case 5u: { // Park soft sage
      m.albedo = vec3<f32>(0.33, 0.52, 0.33);
      m.roughness = 0.90;
    }
    case 6u: { // Lake Ontario deep satin water
      m.albedo = vec3<f32>(0.09, 0.23, 0.37);
      m.roughness = 0.16;
      m.metallic = 0.14;
    }
    case 7u: { // Major road / highway asphalt
      m.albedo = vec3<f32>(0.20, 0.22, 0.25);
      m.roughness = 0.88;
    }
    case 8u: { // GO / heavy rail corridor
      m.albedo = vec3<f32>(0.28, 0.25, 0.23);
      m.roughness = 0.80;
      m.metallic = 0.22;
    }
    case 9u: { // Line 1 Yellow subway track (#f8c300)
      m.albedo = vec3<f32>(0.97, 0.76, 0.08);
      m.roughness = 0.35;
      m.emissive = vec3<f32>(1.15, 0.90, 0.10);
    }
    case 10u: { // Line 2 Green subway track (#00923f)
      m.albedo = vec3<f32>(0.08, 0.76, 0.36);
      m.roughness = 0.35;
      m.emissive = vec3<f32>(0.10, 1.02, 0.42);
    }
    case 11u: { // Surface streetcar track (TTC red #d92b2b)
      m.albedo = vec3<f32>(0.78, 0.18, 0.20);
      m.roughness = 0.45;
      m.metallic = 0.30;
      m.emissive = vec3<f32>(0.18, 0.03, 0.03);
    }
    case 12u: { // Rapid transit station box
      m.albedo = vec3<f32>(0.88, 0.94, 1.0);
      m.roughness = 0.30;
      m.emissive = vec3<f32>(0.75, 0.88, 1.15);
    }
    case 13u: { // Line 4 Sheppard Purple (#a21a68)
      m.albedo = vec3<f32>(0.72, 0.14, 0.46);
      m.roughness = 0.35;
      m.emissive = vec3<f32>(0.95, 0.18, 0.62);
    }
    case 14u: { // Line 5 Eglinton Crosstown Orange (#ff6b00)
      m.albedo = vec3<f32>(0.98, 0.44, 0.06);
      m.roughness = 0.35;
      m.emissive = vec3<f32>(1.05, 0.45, 0.05);
    }
    case 15u: { // Line 6 Finch West Silver-Grey (#7a8490)
      m.albedo = vec3<f32>(0.56, 0.62, 0.68);
      m.roughness = 0.35;
      m.metallic = 0.35;
      m.emissive = vec3<f32>(0.22, 0.26, 0.32);
    }
    // Streetcar parts (20=TTC red body, 21=white roof/stripe, 22=dark glass, 23=headlight)
    case 20u: {
      m.albedo = vec3<f32>(0.88, 0.11, 0.14);
      m.roughness = 0.35;
      m.metallic = 0.10;
      m.emissive = vec3<f32>(0.16, 0.02, 0.02);
    }
    case 21u: {
      m.albedo = vec3<f32>(0.96, 0.96, 0.97);
      m.roughness = 0.42;
      m.emissive = vec3<f32>(0.08, 0.08, 0.08);
    }
    case 22u: {
      m.albedo = vec3<f32>(0.08, 0.11, 0.15);
      m.roughness = 0.15;
      m.metallic = 0.50;
    }
    case 23u: {
      m.albedo = vec3<f32>(1.0, 0.95, 0.78);
      m.emissive = vec3<f32>(1.8, 1.5, 0.9);
    }
    // Subway parts (30=brushed silver stainless, 31=line accent roof, 32=dark glass, 33=headlight)
    case 30u: {
      m.albedo = vec3<f32>(0.84, 0.87, 0.91);
      m.roughness = 0.28;
      m.metallic = 0.65;
      m.emissive = vec3<f32>(0.42, 0.46, 0.52);
    }
    case 31u: {
      var accent = vec3<f32>(0.98, 0.80, 0.12); // Line 1 Yellow
      if (abs(extra - 2.0) < 0.5) { accent = vec3<f32>(0.10, 0.84, 0.42); } // Line 2 Green
      else if (abs(extra - 4.0) < 0.5) { accent = vec3<f32>(0.86, 0.20, 0.58); } // Line 4 Purple
      m.albedo = accent;
      m.roughness = 0.30;
      m.emissive = accent * 1.15;
    }
    case 32u: {
      m.albedo = vec3<f32>(0.10, 0.14, 0.20);
      m.roughness = 0.15;
      m.metallic = 0.45;
    }
    case 33u: {
      m.albedo = vec3<f32>(1.0, 0.96, 0.82);
      m.emissive = vec3<f32>(2.4, 2.0, 1.2);
    }
    // LRT parts (40=modern charcoal-silver body, 41=Line 5 Orange / Line 6 Silver roof, 42=glass, 43=headlight)
    case 40u: {
      m.albedo = vec3<f32>(0.76, 0.80, 0.84);
      m.roughness = 0.30;
      m.metallic = 0.45;
      m.emissive = vec3<f32>(0.24, 0.26, 0.30);
    }
    case 41u: {
      let isL5 = abs(extra - 5.0) < 0.5;
      let accent = select(vec3<f32>(0.68, 0.74, 0.82), vec3<f32>(1.0, 0.46, 0.06), isL5);
      m.albedo = accent;
      m.roughness = 0.30;
      m.emissive = accent * select(0.55, 1.05, isL5);
    }
    case 42u: {
      m.albedo = vec3<f32>(0.09, 0.12, 0.18);
      m.roughness = 0.15;
      m.metallic = 0.50;
    }
    case 43u: {
      m.albedo = vec3<f32>(1.0, 0.96, 0.84);
      m.emissive = vec3<f32>(2.1, 1.8, 1.1);
    }
    default: {}
  }
  return m;
}

fn calcShadowPCF(worldPos : vec3<f32>, N : vec3<f32>) -> f32 {
  let biasPos = worldPos + N * u.sunColor.w;
  let lp = u.lightViewProj * vec4<f32>(biasPos, 1.0);
  let ndc = lp.xyz / lp.w;
  let uv = vec2<f32>(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
  let z = ndc.z;
  let inBounds = uv.x > 0.002 && uv.x < 0.998 && uv.y > 0.002 && uv.y < 0.998 && z > 0.0 && z < 1.0;
  let clampedUv = clamp(uv, vec2<f32>(0.001), vec2<f32>(0.999));
  let clampedZ = clamp(z, 0.0, 1.0);
  let texel = 1.0 / 2048.0;

  var sum = 0.0;
  for (var dy = -1; dy <= 1; dy++) {
    for (var dx = -1; dx <= 1; dx++) {
      let off = vec2<f32>(f32(dx), f32(dy)) * texel * 1.35;
      sum += textureSampleCompare(shadowMap, shadowSampler, clampedUv + off, clampedZ);
    }
  }
  let pcf = sum / 9.0;
  return select(1.0, pcf, inBounds);
}

fn shadePBR(worldPos : vec3<f32>, rawN : vec3<f32>, matId : u32, extra : f32) -> vec3<f32> {
  var N = normalize(rawN);
  if (matId == 6u) {
    let t = u.camPos.w;
    let wx = sin(worldPos.x * 0.025 + t * 1.2) * cos(worldPos.z * 0.030 - t * 0.85);
    let wz = cos(worldPos.x * 0.022 - t * 1.0) * sin(worldPos.z * 0.026 + t * 1.1);
    N = normalize(vec3<f32>(wx * 0.035, 1.0, wz * 0.035));
  }

  let mat = getMaterial(matId, worldPos, extra);
  let V = normalize(u.camPos.xyz - worldPos);
  let L = normalize(u.sunDir.xyz);
  let H = normalize(V + L);

  let NdotL = max(dot(N, L), 0.0);
  let NdotV = max(dot(N, V), 0.001);
  let NdotH = max(dot(N, H), 0.0);
  let HdotV = max(dot(H, V), 0.0);

  let shadow = calcShadowPCF(worldPos, N);

  let a = max(0.08, mat.roughness * mat.roughness);
  let a2 = a * a;
  let denomD = (NdotH * NdotH * (a2 - 1.0) + 1.0);
  let D = a2 / (3.14159265 * denomD * denomD + 1e-5);

  let F0 = mix(vec3<f32>(0.04), mat.albedo, mat.metallic);
  let F = F0 + (1.0 - F0) * pow(1.0 - HdotV, 5.0);

  let k = ((mat.roughness + 1.0) * (mat.roughness + 1.0)) * 0.125;
  let Gv = NdotV / (NdotV * (1.0 - k) + k);
  let Gl = NdotL / (NdotL * (1.0 - k) + k);
  let G = Gv * Gl;

  let spec = (D * G * F) / (4.0 * NdotV * NdotL + 0.001);
  let kD = (1.0 - F) * (1.0 - mat.metallic);
  let diff = kD * mat.albedo / 3.14159265;

  let direct = (diff + spec) * u.sunColor.rgb * u.sunDir.w * NdotL * shadow;

  let skyBlend = N.y * 0.5 + 0.5;
  let groundBounce = vec3<f32>(0.22, 0.21, 0.20);
  let hemi = mix(groundBounce, u.skyColor.rgb * 0.85, skyBlend);
  let streetAO = mix(0.76, 1.0, clamp(worldPos.y / 38.0, 0.0, 1.0));
  let ambient = mat.albedo * hemi * 0.62 * streetAO;

  let R = reflect(-V, N);
  let reflSky = mix(u.horizonColor.rgb, u.skyColor.rgb, clamp(R.y * 0.8 + 0.2, 0.0, 1.0));
  let envSpec = F * reflSky * (1.0 - mat.roughness) * 0.45;

  return direct + ambient + envSpec + mat.emissive;
}

@fragment
fn fs_opaque(in : VSOut) -> @location(0) vec4<f32> {
  let col = shadePBR(in.worldPos, in.worldNorm, in.matId, in.extra);
  return vec4<f32>(col, 1.0);
}

@fragment
fn fs_xray_city(in : VSOut) -> @location(0) vec4<f32> {
  let xr = u.dofParams.z;
  let solidCol = shadePBR(in.worldPos, in.worldNorm, in.matId, in.extra);
  let N = normalize(in.worldNorm);
  let V = normalize(u.camPos.xyz - in.worldPos);
  let fresnel = pow(1.0 - abs(dot(N, V)), 2.2);

  let ghostTint = mix(vec3<f32>(0.24, 0.34, 0.46), vec3<f32>(0.68, 0.84, 0.98), fresnel);
  let col = mix(solidCol, ghostTint, xr * 0.88);
  let alpha = mix(1.0, 0.14 + 0.38 * fresnel, xr);
  return vec4<f32>(col, alpha);
}

@fragment
fn fs_xray_ground(in : VSOut) -> @location(0) vec4<f32> {
  let xr = u.dofParams.z;
  let solidCol = shadePBR(in.worldPos, in.worldNorm, in.matId, in.extra);
  let darkSlate = vec3<f32>(0.07, 0.10, 0.14);
  let col = mix(solidCol, darkSlate, xr * 0.78);
  let alpha = mix(1.0, 0.22, xr);
  return vec4<f32>(col, alpha);
}
`;

  // ---------------------------------------------------------------------------
  // 3. REVERSE-Z DEPTH-BASED 3D TILTED FOCAL PLANE TILT-SHIFT DoF + ACES
  // ---------------------------------------------------------------------------
  const POST_WGSL = UNIFORMS_WGSL + /* wgsl */`
@group(0) @binding(0) var<uniform> u : FrameUniforms;
@group(0) @binding(1) var sceneColorTex : texture_2d<f32>;
@group(0) @binding(2) var colorSampler : sampler;
@group(0) @binding(3) var sceneDepthTex : texture_depth_2d;

struct PostVSOut {
  @builtin(position) pos : vec4<f32>,
  @location(0) uv        : vec2<f32>,
};

@vertex
fn vs_fullscreen(@builtin(vertex_index) vid : u32) -> PostVSOut {
  var o : PostVSOut;
  let x = f32((vid & 1u) << 2u) - 1.0;
  let y = f32((vid & 2u) << 1u) - 1.0;
  o.pos = vec4<f32>(x, y, 0.0, 1.0);
  o.uv = vec2<f32>(x * 0.5 + 0.5, 0.5 - y * 0.5);
  return o;
}

fn worldPosFromUvDepth(uv : vec2<f32>, depth : f32) -> vec3<f32> {
  let ndc = vec4<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
  let wp = u.invViewProj * ndc;
  return wp.xyz / max(abs(wp.w), 1e-6) * sign(wp.w);
}

fn computeCoC(uv : vec2<f32>) -> f32 {
  let maxCoord = vec2<i32>(i32(u.screenSize.x) - 1, i32(u.screenSize.y) - 1);
  let coord = clamp(vec2<i32>(uv * u.screenSize.xy), vec2<i32>(0), maxCoord);
  let d = textureLoad(sceneDepthTex, coord, 0);
  // Reverse-Z: cleared sky depth is 0.0
  if (d <= 0.000001) {
    return 0.85 * u.dofParams.x;
  }
  let wp = worldPosFromUvDepth(uv, d);
  let planeDist = abs(dot(wp, u.focalPlane.xyz) + u.focalPlane.w);
  let band = max(u.dofParams.y, 20.0);
  let raw = clamp((planeDist - band * 0.45) / (band * 2.2), 0.0, 1.0);
  return smoothstep(0.0, 1.0, raw) * u.dofParams.x;
}

fn acesTonemap(x : vec3<f32>) -> vec3<f32> {
  let a = 2.51;
  let b = 0.03;
  let c = 2.43;
  let d = 0.59;
  let e = 0.14;
  return clamp((x * (a * x + b)) / (x * (c * x + d) + e), vec3<f32>(0.0), vec3<f32>(1.0));
}

@fragment
fn fs_post(in : PostVSOut) -> @location(0) vec4<f32> {
  let centerCol = textureSampleLevel(sceneColorTex, colorSampler, in.uv, 0.0).rgb;
  let centerCoc = computeCoC(in.uv);

  var acc = centerCol;
  var wSum = 1.0;

  let maxRadiusPx = 11.5 * centerCoc;
  if (maxRadiusPx > 0.35) {
    let goldenAngle = 2.39996323;
    for (var i = 1; i <= 16; i++) {
      let fi = f32(i);
      let r = sqrt(fi / 16.0) * maxRadiusPx;
      let ang = fi * goldenAngle;
      let offUv = vec2<f32>(cos(ang), sin(ang)) * r * u.screenSize.zw;
      let sUv = clamp(in.uv + offUv, vec2<f32>(0.001), vec2<f32>(0.999));
      let sCol = textureSampleLevel(sceneColorTex, colorSampler, sUv, 0.0).rgb;
      let sCoc = computeCoC(sUv);
      let w = clamp(sCoc / max(centerCoc, 0.05), 0.12, 1.0);
      acc += sCol * w;
      wSum += w;
    }
  }

  var color = acc / wSum;

  let luma = dot(color, vec3<f32>(0.2126, 0.7152, 0.0722));
  color = mix(vec3<f32>(luma), color, 1.14);
  color = acesTonemap(color * 1.06);

  let vigD = length((in.uv - vec2<f32>(0.5)) * vec2<f32>(1.15, 1.0));
  let vig = 1.0 - smoothstep(0.55, 1.05, vigD) * 0.22;
  color *= vig;

  color = pow(max(color, vec3<f32>(0.0)), vec3<f32>(1.0 / 2.2));
  return vec4<f32>(color, 1.0);
}
`;

  root.SixShift = root.SixShift || {};
  root.SixShift.Shaders = { SHADOW_WGSL, SCENE_WGSL, POST_WGSL };
})(window);
