// 6ixshift WebGPU Renderer (Full City of Toronto, Reverse-Z) — Data-Oriented Engineering pipeline:
//   State -> update(state, dt) -> upload(state) -> render(state)
(function (root) {
  const M = root.SixShift.Math;
  const Shaders = root.SixShift.Shaders;
  const TTC = root.SixShift.TTC;

  const SHADOW_SIZE = 2048;
  const UNIFORM_FLOATS = 80; // 320 bytes (20 x vec4)

  const PAN_X_MIN = -20500, PAN_X_MAX = 21000;
  const PAN_Z_MIN = -16500, PAN_Z_MAX = 7500;
  const DIST_MIN = 250, DIST_MAX = 36000;

  const PRESETS = {
    downtown: { target: [-100, 35, 500],   yaw: -0.52, pitch: 0.58, distance: 2600 },
    islands:  { target: [200, 10, 2600],   yaw:  0.35, pitch: 0.48, distance: 4200 },
    midtown:  { target: [-900, 35, -6200], yaw: -0.40, pitch: 0.60, distance: 4800 },
    full:     { target: [-500, 0, -4200],  yaw: -0.18, pitch: 0.72, distance: 24500 },
  };

  function buildVehicleUnitMesh() {
    const verts = [];
    const pushQuad = (a, b, c, d, partId) => {
      const ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
      const vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
      let nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
      const l = Math.hypot(nx, ny, nz) || 1;
      nx /= l; ny /= l; nz /= l;
      for (const p of [a, b, c, a, c, d]) {
        verts.push(p[0], p[1], p[2], nx, ny, nz, partId);
      }
    };
    const addBox = (x0, x1, y0, y1, z0, z1, partId) => {
      pushQuad([x0,y1,z0],[x0,y1,z1],[x1,y1,z1],[x1,y1,z0], partId);
      pushQuad([x0,y0,z0],[x1,y0,z0],[x1,y0,z1],[x0,y0,z1], partId);
      pushQuad([x0,y0,z1],[x1,y0,z1],[x1,y1,z1],[x0,y1,z1], partId);
      pushQuad([x1,y0,z0],[x0,y0,z0],[x0,y1,z0],[x1,y1,z0], partId);
      pushQuad([x1,y0,z1],[x1,y0,z0],[x1,y1,z0],[x1,y1,z1], partId);
      pushQuad([x0,y0,z0],[x0,y0,z1],[x0,y1,z1],[x0,y1,z0], partId);
    };

    addBox(-0.48, 0.48, -0.48, 0.05, -0.49, 0.49, 0);
    addBox(-0.46, 0.46, 0.05, 0.34, -0.47, 0.47, 2);
    addBox(-0.44, 0.44, 0.34, 0.50, -0.48, 0.48, 1);
    addBox(-0.34, 0.34, -0.22, 0.02, 0.485, 0.515, 3);

    const vCount = verts.length / 7;
    const buf = new ArrayBuffer(vCount * 32);
    const f32 = new Float32Array(buf);
    const u32 = new Uint32Array(buf);
    for (let i = 0; i < vCount; i++) {
      f32[i * 8 + 0] = verts[i * 7 + 0];
      f32[i * 8 + 1] = verts[i * 7 + 1];
      f32[i * 8 + 2] = verts[i * 7 + 2];
      f32[i * 8 + 3] = verts[i * 7 + 3];
      f32[i * 8 + 4] = verts[i * 7 + 4];
      f32[i * 8 + 5] = verts[i * 7 + 5];
      u32[i * 8 + 6] = verts[i * 7 + 6];
      u32[i * 8 + 7] = 0;
    }
    return { bytes: new Uint8Array(buf), count: vCount };
  }

  function showFallback(msg) {
    const el = document.getElementById("fallback");
    const m = document.getElementById("fb-msg");
    if (m && msg) m.textContent = msg;
    if (el) el.classList.add("show");
  }

  function createInitialState(city) {
    const ttc = TTC.createMockTTC(city.tracks);
    TTC.updateMockTTC(ttc, 0);
    const d = PRESETS.downtown;
    return {
      cam: {
        target: [d.target[0], d.target[1], d.target[2]],
        yaw: d.yaw,
        pitch: d.pitch,
        distance: d.distance,
        fovDeg: 28,
      },
      tiltShift: {
        blur: 1.05,
        bandWidth: 280,
        tiltDeg: 22,
        shiftY: 0.12,
      },
      xrayTarget: 0.0,
      xray: 0.0,
      sunHour: 15.5,
      time: 0.0,
      keys: Object.create(null),
      drag: { active: false, button: 0, lastX: 0, lastY: 0 },
      uniformData: new Float32Array(UNIFORM_FLOATS),
      viewMat: new Float32Array(16),
      projMat: new Float32Array(16),
      viewProjMat: new Float32Array(16),
      invViewProjMat: new Float32Array(16),
      lightViewMat: new Float32Array(16),
      lightProjMat: new Float32Array(16),
      lightViewProjMat: new Float32Array(16),
      city,
      ttc,
      gpu: null,
      fpsAcc: 0,
      fpsFrames: 0,
      fpsDisplay: 60,
    };
  }

  function createBufferFromBytes(device, bytes, usage) {
    const aligned = Math.max(16, (bytes.byteLength + 3) & ~3);
    const buf = device.createBuffer({ size: aligned, usage: usage | GPUBufferUsage.COPY_DST });
    if (bytes.byteLength > 0) device.queue.writeBuffer(buf, 0, bytes);
    return buf;
  }

  async function initGPU(canvas, state) {
    if (!navigator.gpu) {
      showFallback("WebGPU is not available in this browser. Try Chrome 113+, Edge 113+, or Safari 18+.");
      return false;
    }
    const adapter = await navigator.gpu.requestAdapter({ powerPreference: "high-performance" });
    if (!adapter) {
      showFallback("No WebGPU adapter found on this device.");
      return false;
    }
    const device = await adapter.requestDevice();
    const context = canvas.getContext("webgpu");
    const swapFormat = navigator.gpu.getPreferredCanvasFormat();

    const city = state.city;
    const vehMesh = buildVehicleUnitMesh();

    const solidBuf = createBufferFromBytes(device, city.solidBytes, GPUBufferUsage.VERTEX);
    const groundBuf = createBufferFromBytes(device, city.groundBytes, GPUBufferUsage.VERTEX);
    const tunnelBuf = createBufferFromBytes(device, city.tunnelBytes, GPUBufferUsage.VERTEX);
    const surfaceTrackBuf = createBufferFromBytes(device, city.surfaceTrackBytes, GPUBufferUsage.VERTEX);
    const vehMeshBuf = createBufferFromBytes(device, vehMesh.bytes, GPUBufferUsage.VERTEX);

    const vehInstBuf = device.createBuffer({
      size: Math.max(32, state.ttc.data.byteLength),
      usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
    });
    const uniformBuf = device.createBuffer({
      size: UNIFORM_FLOATS * 4,
      usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
    });

    const shadowTex = device.createTexture({
      size: [SHADOW_SIZE, SHADOW_SIZE],
      format: "depth32float",
      usage: GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.TEXTURE_BINDING,
    });
    const shadowView = shadowTex.createView();
    const shadowSampler = device.createSampler({
      compare: "less",
      magFilter: "linear",
      minFilter: "linear",
    });
    const linearSampler = device.createSampler({
      magFilter: "linear",
      minFilter: "linear",
      addressModeU: "clamp-to-edge",
      addressModeV: "clamp-to-edge",
    });

    const shadowMod = device.createShaderModule({ code: Shaders.SHADOW_WGSL });
    const sceneMod = device.createShaderModule({ code: Shaders.SCENE_WGSL });
    const postMod = device.createShaderModule({ code: Shaders.POST_WGSL });

    const cityVBL = [{
      arrayStride: 16,
      stepMode: "vertex",
      attributes: [
        { shaderLocation: 0, offset: 0, format: "float32x3" },
        { shaderLocation: 1, offset: 12, format: "uint32" },
      ],
    }];
    const vehicleVBL = [
      {
        arrayStride: 32,
        stepMode: "vertex",
        attributes: [
          { shaderLocation: 0, offset: 0, format: "float32x3" },
          { shaderLocation: 1, offset: 12, format: "float32x3" },
          { shaderLocation: 2, offset: 24, format: "uint32" },
        ],
      },
      {
        arrayStride: 32,
        stepMode: "instance",
        attributes: [
          { shaderLocation: 3, offset: 0, format: "float32x4" },
          { shaderLocation: 4, offset: 16, format: "float32x4" },
        ],
      },
    ];

    // Shadow pipelines (standard ortho depthCompare: less)
    const shadowBGL = device.createBindGroupLayout({
      entries: [{ binding: 0, visibility: GPUShaderStage.VERTEX, buffer: { type: "uniform" } }],
    });
    const shadowPL = device.createPipelineLayout({ bindGroupLayouts: [shadowBGL] });
    const shadowDepthState = {
      format: "depth32float",
      depthWriteEnabled: true,
      depthCompare: "less",
      depthBias: 2,
      depthBiasSlopeScale: 2.0,
    };
    const shadowCityPipe = device.createRenderPipeline({
      layout: shadowPL,
      vertex: { module: shadowMod, entryPoint: "vs_city", buffers: cityVBL },
      primitive: { topology: "triangle-list", cullMode: "back" },
      depthStencil: shadowDepthState,
    });
    const shadowVehPipe = device.createRenderPipeline({
      layout: shadowPL,
      vertex: { module: shadowMod, entryPoint: "vs_vehicle", buffers: vehicleVBL },
      primitive: { topology: "triangle-list", cullMode: "back" },
      depthStencil: shadowDepthState,
    });
    const shadowBG = device.createBindGroup({
      layout: shadowBGL,
      entries: [{ binding: 0, resource: { buffer: uniformBuf } }],
    });

    // Main scene pipelines (HDR rgba16float + Reverse-Z depth32float, depthCompare: greater)
    const sceneBGL = device.createBindGroupLayout({
      entries: [
        { binding: 0, visibility: GPUShaderStage.VERTEX | GPUShaderStage.FRAGMENT, buffer: { type: "uniform" } },
        { binding: 1, visibility: GPUShaderStage.FRAGMENT, texture: { sampleType: "depth" } },
        { binding: 2, visibility: GPUShaderStage.FRAGMENT, sampler: { type: "comparison" } },
      ],
    });
    const scenePL = device.createPipelineLayout({ bindGroupLayouts: [sceneBGL] });
    const alphaBlend = {
      color: { srcFactor: "src-alpha", dstFactor: "one-minus-src-alpha", operation: "add" },
      alpha: { srcFactor: "one", dstFactor: "one-minus-src-alpha", operation: "add" },
    };

    const cityOpaquePipe = device.createRenderPipeline({
      layout: scenePL,
      vertex: { module: sceneMod, entryPoint: "vs_city", buffers: cityVBL },
      fragment: { module: sceneMod, entryPoint: "fs_opaque", targets: [{ format: "rgba16float" }] },
      primitive: { topology: "triangle-list", cullMode: "back" },
      depthStencil: { format: "depth32float", depthWriteEnabled: true, depthCompare: "greater" },
    });
    const ribbonOpaquePipe = device.createRenderPipeline({
      layout: scenePL,
      vertex: { module: sceneMod, entryPoint: "vs_city", buffers: cityVBL },
      fragment: { module: sceneMod, entryPoint: "fs_opaque", targets: [{ format: "rgba16float" }] },
      primitive: { topology: "triangle-list", cullMode: "none" },
      depthStencil: { format: "depth32float", depthWriteEnabled: true, depthCompare: "greater" },
    });
    const cityXrayPipe = device.createRenderPipeline({
      layout: scenePL,
      vertex: { module: sceneMod, entryPoint: "vs_city", buffers: cityVBL },
      fragment: { module: sceneMod, entryPoint: "fs_xray_city", targets: [{ format: "rgba16float", blend: alphaBlend }] },
      primitive: { topology: "triangle-list", cullMode: "back" },
      depthStencil: { format: "depth32float", depthWriteEnabled: false, depthCompare: "greater" },
    });
    const groundXrayPipe = device.createRenderPipeline({
      layout: scenePL,
      vertex: { module: sceneMod, entryPoint: "vs_city", buffers: cityVBL },
      fragment: { module: sceneMod, entryPoint: "fs_xray_ground", targets: [{ format: "rgba16float", blend: alphaBlend }] },
      primitive: { topology: "triangle-list", cullMode: "none" },
      depthStencil: { format: "depth32float", depthWriteEnabled: false, depthCompare: "greater" },
    });
    const vehiclePipe = device.createRenderPipeline({
      layout: scenePL,
      vertex: { module: sceneMod, entryPoint: "vs_vehicle", buffers: vehicleVBL },
      fragment: { module: sceneMod, entryPoint: "fs_opaque", targets: [{ format: "rgba16float" }] },
      primitive: { topology: "triangle-list", cullMode: "back" },
      depthStencil: { format: "depth32float", depthWriteEnabled: true, depthCompare: "greater" },
    });
    const sceneBG = device.createBindGroup({
      layout: sceneBGL,
      entries: [
        { binding: 0, resource: { buffer: uniformBuf } },
        { binding: 1, resource: shadowView },
        { binding: 2, resource: shadowSampler },
      ],
    });

    const postBGL = device.createBindGroupLayout({
      entries: [
        { binding: 0, visibility: GPUShaderStage.FRAGMENT, buffer: { type: "uniform" } },
        { binding: 1, visibility: GPUShaderStage.FRAGMENT, texture: { sampleType: "float" } },
        { binding: 2, visibility: GPUShaderStage.FRAGMENT, sampler: { type: "filtering" } },
        { binding: 3, visibility: GPUShaderStage.FRAGMENT, texture: { sampleType: "depth" } },
      ],
    });
    const postPipe = device.createRenderPipeline({
      layout: device.createPipelineLayout({ bindGroupLayouts: [postBGL] }),
      vertex: { module: postMod, entryPoint: "vs_fullscreen" },
      fragment: { module: postMod, entryPoint: "fs_post", targets: [{ format: swapFormat }] },
      primitive: { topology: "triangle-list" },
    });

    state.gpu = {
      canvas, device, context, swapFormat,
      width: 0, height: 0,
      solidBuf, groundBuf, tunnelBuf, surfaceTrackBuf,
      vehMeshBuf, vehMeshCount: vehMesh.count, vehInstBuf, uniformBuf,
      shadowView, linearSampler,
      shadowCityPipe, shadowVehPipe, shadowBG,
      cityOpaquePipe, ribbonOpaquePipe, cityXrayPipe, groundXrayPipe, vehiclePipe, sceneBG,
      postBGL, postPipe, postBG: null,
      sceneColorTex: null, sceneColorView: null,
      sceneDepthTex: null, sceneDepthView: null,
    };

    resizeTargets(state);
    return true;
  }

  function resizeTargets(state) {
    const g = state.gpu;
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const w = Math.max(2, Math.floor(g.canvas.clientWidth * dpr));
    const h = Math.max(2, Math.floor(g.canvas.clientHeight * dpr));
    if (w === g.width && h === g.height) return;

    g.width = w;
    g.height = h;
    g.canvas.width = w;
    g.canvas.height = h;
    g.context.configure({ device: g.device, format: g.swapFormat, alphaMode: "opaque" });

    if (g.sceneColorTex) g.sceneColorTex.destroy();
    if (g.sceneDepthTex) g.sceneDepthTex.destroy();

    g.sceneColorTex = g.device.createTexture({
      size: [w, h],
      format: "rgba16float",
      usage: GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.TEXTURE_BINDING,
    });
    g.sceneColorView = g.sceneColorTex.createView();

    g.sceneDepthTex = g.device.createTexture({
      size: [w, h],
      format: "depth32float",
      usage: GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.TEXTURE_BINDING,
    });
    g.sceneDepthView = g.sceneDepthTex.createView();

    g.postBG = g.device.createBindGroup({
      layout: g.postBGL,
      entries: [
        { binding: 0, resource: { buffer: g.uniformBuf } },
        { binding: 1, resource: g.sceneColorView },
        { binding: 2, resource: g.linearSampler },
        { binding: 3, resource: g.sceneDepthView },
      ],
    });
  }

  function update(state, dt) {
    state.time += dt;
    state.xray += (state.xrayTarget - state.xray) * Math.min(1, dt * 8.5);

    const panSpeed = state.cam.distance * 0.55 * dt;
    const fx = -Math.sin(state.cam.yaw), fz = -Math.cos(state.cam.yaw);
    const rx = Math.cos(state.cam.yaw), rz = -Math.sin(state.cam.yaw);
    let mx = 0, mz = 0;
    if (state.keys["KeyW"] || state.keys["ArrowUp"])    { mx += fx; mz += fz; }
    if (state.keys["KeyS"] || state.keys["ArrowDown"])  { mx -= fx; mz -= fz; }
    if (state.keys["KeyD"] || state.keys["ArrowRight"]) { mx += rx; mz += rz; }
    if (state.keys["KeyA"] || state.keys["ArrowLeft"])  { mx -= rx; mz -= rz; }
    if (mx !== 0 || mz !== 0) {
      const l = Math.hypot(mx, mz);
      state.cam.target[0] = Math.max(PAN_X_MIN, Math.min(PAN_X_MAX, state.cam.target[0] + (mx / l) * panSpeed));
      state.cam.target[2] = Math.max(PAN_Z_MIN, Math.min(PAN_Z_MAX, state.cam.target[2] + (mz / l) * panSpeed));
    }

    TTC.updateMockTTC(state.ttc, dt);

    state.fpsAcc += dt;
    state.fpsFrames++;
    if (state.fpsAcc >= 0.4) {
      state.fpsDisplay = Math.round(state.fpsFrames / state.fpsAcc);
      state.fpsAcc = 0;
      state.fpsFrames = 0;
      const el = document.getElementById("st-fps");
      if (el) el.textContent = String(state.fpsDisplay);
    }
  }

  function upload(state) {
    const g = state.gpu;
    resizeTargets(state);

    const c = state.cam;
    const cp = Math.cos(c.pitch), sp = Math.sin(c.pitch);
    const cy = Math.cos(c.yaw), sy = Math.sin(c.yaw);
    const eye = [
      c.target[0] + c.distance * cp * sy,
      c.target[1] + c.distance * sp,
      c.target[2] + c.distance * cp * cy,
    ];

    const aspect = g.width / g.height;
    M.mat4LookAt(state.viewMat, eye, c.target, [0, 1, 0]);
    M.mat4PerspectiveAsymmetricReverseZ(
      state.projMat,
      (c.fovDeg * Math.PI) / 180,
      aspect,
      25.0,
      90000.0,
      state.tiltShift.shiftY
    );
    M.mat4Mul(state.viewProjMat, state.projMat, state.viewMat);
    M.mat4Invert(state.invViewProjMat, state.viewProjMat);

    // Sun position & color from sunHour (7:00 .. 19:30)
    const tDay = (state.sunHour - 6.0) / 14.0;
    const sunElev = Math.max(0.14, Math.sin(Math.max(0.05, Math.min(0.95, tDay)) * Math.PI) * 1.12);
    const sunAz = (tDay - 0.5) * 2.55 + 0.35;
    const sdx = Math.sin(sunAz) * Math.cos(sunElev);
    const sdy = Math.sin(sunElev);
    const sdz = Math.cos(sunAz) * Math.cos(sunElev);
    const sl = Math.hypot(sdx, sdy, sdz) || 1;
    const sunDir = [sdx / sl, sdy / sl, sdz / sl];

    const lowSun = Math.max(0, 1.0 - sunElev / 0.55);
    const sunCol = [1.0, 0.96 - lowSun * 0.22, 0.90 - lowSun * 0.42];
    const sunInt = 2.85 - lowSun * 0.55;
    const skyCol = [0.46 - lowSun * 0.12, 0.66 - lowSun * 0.18, 0.92 - lowSun * 0.15];
    const horCol = [0.76 + lowSun * 0.14, 0.80 - lowSun * 0.08, 0.86 - lowSun * 0.22];

    // Dynamic directional shadow frustum following cam.target, scaled to cam.distance, snapped to shadow texel grid
    const halfExtent = Math.max(700, Math.min(26000, c.distance * 1.15));
    const texelWorld = (2.0 * halfExtent) / SHADOW_SIZE;
    const lightDist = 36000.0;
    const lightEye = [sunDir[0] * lightDist, sunDir[1] * lightDist, sunDir[2] * lightDist];
    M.mat4LookAt(state.lightViewMat, lightEye, [0, 0, 0], [0, 1, 0]);

    const lv = state.lightViewMat;
    const tx = lv[0] * c.target[0] + lv[4] * 0 + lv[8]  * c.target[2] + lv[12];
    const ty = lv[1] * c.target[0] + lv[5] * 0 + lv[9]  * c.target[2] + lv[13];
    const tz = lv[2] * c.target[0] + lv[6] * 0 + lv[10] * c.target[2] + lv[14];
    const sx = Math.floor(tx / texelWorld) * texelWorld;
    const sySnap = Math.floor(ty / texelWorld) * texelWorld;
    const zCenter = -tz;
    const zHalf = Math.max(2200, halfExtent * 1.65);

    M.mat4Ortho(
      state.lightProjMat,
      sx - halfExtent, sx + halfExtent,
      sySnap - halfExtent, sySnap + halfExtent,
      Math.max(100, zCenter - zHalf),
      zCenter + zHalf
    );
    M.mat4Mul(state.lightViewProjMat, state.lightProjMat, state.lightViewMat);
    const shadowBias = Math.max(1.4, Math.min(26.0, texelWorld * 1.35));

    // 3D Tilted Focal Plane passing through camera target
    let fx = c.target[0] - eye[0], fy = c.target[1] - eye[1], fz = c.target[2] - eye[2];
    const fl = Math.hypot(fx, fy, fz) || 1;
    fx /= fl; fy /= fl; fz /= fl;
    const rx = Math.cos(c.yaw), ry = 0, rz = -Math.sin(c.yaw);
    const ux = ry * fz - rz * fy, uy = rz * fx - rx * fz, uz = rx * fy - ry * fx;
    const ul = Math.hypot(ux, uy, uz) || 1;
    const tiltRad = (state.tiltShift.tiltDeg * Math.PI) / 180;
    const ct = Math.cos(tiltRad), st = Math.sin(tiltRad);
    let nx = fx * ct + (ux / ul) * st;
    let ny = fy * ct + (uy / ul) * st;
    let nz = fz * ct + (uz / ul) * st;
    const nl = Math.hypot(nx, ny, nz) || 1;
    nx /= nl; ny /= nl; nz /= nl;
    const planeW = -(nx * c.target[0] + ny * c.target[1] + nz * c.target[2]);

    const u = state.uniformData;
    u.set(state.viewProjMat, 0);
    u.set(state.invViewProjMat, 16);
    u.set(state.lightViewProjMat, 32);
    u[48] = eye[0]; u[49] = eye[1]; u[50] = eye[2]; u[51] = state.time;
    u[52] = sunDir[0]; u[53] = sunDir[1]; u[54] = sunDir[2]; u[55] = sunInt;
    u[56] = nx; u[57] = ny; u[58] = nz; u[59] = planeW;
    const zoomBand = state.tiltShift.bandWidth * Math.max(0.35, state.cam.distance / 2200.0);
    u[60] = state.tiltShift.blur; u[61] = zoomBand; u[62] = state.xray; u[63] = aspect;
    u[64] = g.width; u[65] = g.height; u[66] = 1 / g.width; u[67] = 1 / g.height;
    u[68] = sunCol[0]; u[69] = sunCol[1]; u[70] = sunCol[2]; u[71] = shadowBias;
    u[72] = skyCol[0]; u[73] = skyCol[1]; u[74] = skyCol[2]; u[75] = 0;
    u[76] = horCol[0]; u[77] = horCol[1]; u[78] = horCol[2]; u[79] = 0;

    g.device.queue.writeBuffer(g.uniformBuf, 0, u);
    g.device.queue.writeBuffer(g.vehInstBuf, 0, state.ttc.data);
  }

  function render(state) {
    const g = state.gpu;
    const city = state.city;
    const enc = g.device.createCommandEncoder();

    // Pass 1: Directional Shadow Map (standard depth: clear 1.0)
    const shPass = enc.beginRenderPass({
      colorAttachments: [],
      depthStencilAttachment: {
        view: g.shadowView,
        depthClearValue: 1.0,
        depthLoadOp: "clear",
        depthStoreOp: "store",
      },
    });
    shPass.setBindGroup(0, g.shadowBG);
    if (city.solidVertCount > 0) {
      shPass.setPipeline(g.shadowCityPipe);
      shPass.setVertexBuffer(0, g.solidBuf);
      shPass.draw(city.solidVertCount);
    }
    if (state.ttc.count > 0) {
      shPass.setPipeline(g.shadowVehPipe);
      shPass.setVertexBuffer(0, g.vehMeshBuf);
      shPass.setVertexBuffer(1, g.vehInstBuf);
      shPass.draw(g.vehMeshCount, state.ttc.count);
    }
    shPass.end();

    // Pass 2: Main Baseform PBR Scene (+ X-Ray mode, Reverse-Z: clear 0.0)
    const xr = state.xray;
    const clearCol = xr > 0.02
      ? { r: 0.06 * xr + state.uniformData[76] * (1 - xr), g: 0.09 * xr + state.uniformData[77] * (1 - xr), b: 0.14 * xr + state.uniformData[78] * (1 - xr), a: 1.0 }
      : { r: state.uniformData[76], g: state.uniformData[77], b: state.uniformData[78], a: 1.0 };

    const scPass = enc.beginRenderPass({
      colorAttachments: [{
        view: g.sceneColorView,
        clearValue: clearCol,
        loadOp: "clear",
        storeOp: "store",
      }],
      depthStencilAttachment: {
        view: g.sceneDepthView,
        depthClearValue: 0.0,
        depthLoadOp: "clear",
        depthStoreOp: "store",
      },
    });
    scPass.setBindGroup(0, g.sceneBG);

    if (xr < 0.02) {
      if (city.groundVertCount > 0) {
        scPass.setPipeline(g.ribbonOpaquePipe);
        scPass.setVertexBuffer(0, g.groundBuf);
        scPass.draw(city.groundVertCount);
      }
      if (city.surfaceTrackVertCount > 0) {
        scPass.setPipeline(g.ribbonOpaquePipe);
        scPass.setVertexBuffer(0, g.surfaceTrackBuf);
        scPass.draw(city.surfaceTrackVertCount);
      }
      if (city.solidVertCount > 0) {
        scPass.setPipeline(g.cityOpaquePipe);
        scPass.setVertexBuffer(0, g.solidBuf);
        scPass.draw(city.solidVertCount);
      }
      if (state.ttc.count > 0) {
        scPass.setPipeline(g.vehiclePipe);
        scPass.setVertexBuffer(0, g.vehMeshBuf);
        scPass.setVertexBuffer(1, g.vehInstBuf);
        scPass.draw(g.vehMeshCount, state.ttc.count);
      }
    } else {
      if (city.tunnelVertCount > 0) {
        scPass.setPipeline(g.ribbonOpaquePipe);
        scPass.setVertexBuffer(0, g.tunnelBuf);
        scPass.draw(city.tunnelVertCount);
      }
      if (city.surfaceTrackVertCount > 0) {
        scPass.setPipeline(g.ribbonOpaquePipe);
        scPass.setVertexBuffer(0, g.surfaceTrackBuf);
        scPass.draw(city.surfaceTrackVertCount);
      }
      if (state.ttc.count > 0) {
        scPass.setPipeline(g.vehiclePipe);
        scPass.setVertexBuffer(0, g.vehMeshBuf);
        scPass.setVertexBuffer(1, g.vehInstBuf);
        scPass.draw(g.vehMeshCount, state.ttc.count);
      }
      if (city.groundVertCount > 0) {
        scPass.setPipeline(g.groundXrayPipe);
        scPass.setVertexBuffer(0, g.groundBuf);
        scPass.draw(city.groundVertCount);
      }
      if (city.solidVertCount > 0) {
        scPass.setPipeline(g.cityXrayPipe);
        scPass.setVertexBuffer(0, g.solidBuf);
        scPass.draw(city.solidVertCount);
      }
    }
    scPass.end();

    // Pass 3: Reverse-Z Tilt-Shift DoF + ACES Tonemap
    const postPass = enc.beginRenderPass({
      colorAttachments: [{
        view: g.context.getCurrentTexture().createView(),
        clearValue: { r: 0, g: 0, b: 0, a: 1 },
        loadOp: "clear",
        storeOp: "store",
      }],
    });
    postPass.setPipeline(g.postPipe);
    postPass.setBindGroup(0, g.postBG);
    postPass.draw(3);
    postPass.end();

    g.device.queue.submit([enc.finish()]);
  }

  function wireControls(canvas, state) {
    const toggleXray = () => {
      state.xrayTarget = state.xrayTarget > 0.5 ? 0.0 : 1.0;
      const btn = document.getElementById("btn-xray");
      if (btn) btn.classList.toggle("active", state.xrayTarget > 0.5);
    };
    const applyPreset = (name) => {
      const p = PRESETS[name] || PRESETS.downtown;
      state.cam.target[0] = p.target[0];
      state.cam.target[1] = p.target[1];
      state.cam.target[2] = p.target[2];
      state.cam.yaw = p.yaw;
      state.cam.pitch = p.pitch;
      state.cam.distance = p.distance;
    };

    document.getElementById("btn-xray")?.addEventListener("click", toggleXray);
    document.getElementById("btn-reset")?.addEventListener("click", () => applyPreset("downtown"));
    document.getElementById("pre-downtown")?.addEventListener("click", () => applyPreset("downtown"));
    document.getElementById("pre-islands")?.addEventListener("click", () => applyPreset("islands"));
    document.getElementById("pre-midtown")?.addEventListener("click", () => applyPreset("midtown"));
    document.getElementById("pre-full")?.addEventListener("click", () => applyPreset("full"));

    const bindRange = (id, valId, fmt, setter) => {
      const el = document.getElementById(id);
      const vEl = document.getElementById(valId);
      if (!el) return;
      const apply = () => {
        const v = parseFloat(el.value);
        setter(v);
        if (vEl) vEl.textContent = fmt(v);
      };
      el.addEventListener("input", apply);
      apply();
    };

    bindRange("sl-blur",  "val-blur",  v => v.toFixed(2), v => { state.tiltShift.blur = v; });
    bindRange("sl-band",  "val-band",  v => Math.round(v) + " m", v => { state.tiltShift.bandWidth = v; });
    bindRange("sl-tilt",  "val-tilt",  v => Math.round(v) + "°", v => { state.tiltShift.tiltDeg = v; });
    bindRange("sl-shift", "val-shift", v => v.toFixed(2), v => { state.tiltShift.shiftY = v; });
    bindRange("sl-sun",   "val-sun",   v => {
      const h = Math.floor(v), m = Math.round((v - h) * 60);
      return String(h).padStart(2, "0") + ":" + String(m).padStart(2, "0");
    }, v => { state.sunHour = v; });

    const setTxt = (id, txt) => { const e = document.getElementById(id); if (e) e.textContent = txt; };
    setTxt("st-veh", String(state.ttc.count));
    setTxt("st-sub", String(state.ttc.subwayCount));
    setTxt("st-lrt", String(state.ttc.lrtCount));
    setTxt("st-sc",  String(state.ttc.streetcarCount));

    canvas.addEventListener("contextmenu", e => e.preventDefault());
    canvas.addEventListener("pointerdown", e => {
      state.drag.active = true;
      state.drag.button = e.button;
      state.drag.lastX = e.clientX;
      state.drag.lastY = e.clientY;
      canvas.setPointerCapture(e.pointerId);
    });
    canvas.addEventListener("pointermove", e => {
      if (!state.drag.active) return;
      const dx = e.clientX - state.drag.lastX;
      const dy = e.clientY - state.drag.lastY;
      state.drag.lastX = e.clientX;
      state.drag.lastY = e.clientY;

      if (state.drag.button === 0 && !e.shiftKey) {
        state.cam.yaw -= dx * 0.0055;
        state.cam.pitch = Math.max(0.16, Math.min(1.42, state.cam.pitch + dy * 0.0055));
      } else {
        const scale = state.cam.distance * 0.0011;
        const rx = Math.cos(state.cam.yaw), rz = -Math.sin(state.cam.yaw);
        const fx = -Math.sin(state.cam.yaw), fz = -Math.cos(state.cam.yaw);
        state.cam.target[0] = Math.max(PAN_X_MIN, Math.min(PAN_X_MAX, state.cam.target[0] + (-dx * rx + dy * fx) * scale));
        state.cam.target[2] = Math.max(PAN_Z_MIN, Math.min(PAN_Z_MAX, state.cam.target[2] + (-dx * rz + dy * fz) * scale));
      }
    });
    const endDrag = () => { state.drag.active = false; };
    canvas.addEventListener("pointerup", endDrag);
    canvas.addEventListener("pointercancel", endDrag);

    canvas.addEventListener("wheel", e => {
      e.preventDefault();
      const factor = Math.exp(e.deltaY * 0.001);
      state.cam.distance = Math.max(DIST_MIN, Math.min(DIST_MAX, state.cam.distance * factor));
    }, { passive: false });

    window.addEventListener("keydown", e => {
      state.keys[e.code] = true;
      if (e.code === "KeyX" && !e.repeat) toggleXray();
      if (e.code === "KeyR" && !e.repeat) applyPreset("downtown");
      if (e.code === "Digit1" && !e.repeat) applyPreset("downtown");
      if (e.code === "Digit2" && !e.repeat) applyPreset("islands");
      if (e.code === "Digit3" && !e.repeat) applyPreset("midtown");
      if (e.code === "Digit4" && !e.repeat) applyPreset("full");
    });
    window.addEventListener("keyup", e => { state.keys[e.code] = false; });
  }

  async function boot() {
    const canvas = document.getElementById("gpu-canvas");
    try {
      const city = await root.SixShift.loadCityBinary();
      const state = createInitialState(city);
      const ok = await initGPU(canvas, state);
      if (!ok) return;
      wireControls(canvas, state);

      let last = performance.now();
      const frame = (now) => {
        const dt = Math.min(0.05, Math.max(0.001, (now - last) * 0.001));
        last = now;
        update(state, dt);
        upload(state);
        render(state);
        requestAnimationFrame(frame);
      };
      requestAnimationFrame(frame);
    } catch (err) {
      console.error(err);
      showFallback("6ixshift failed to initialize: " + (err && err.message ? err.message : String(err)));
    }
  }

  boot();
})(window);
