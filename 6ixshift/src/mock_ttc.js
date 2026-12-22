// Deterministic mock live TTC vehicle feed across full City of Toronto:
// Lines 1, 2, 4 (subways, mode=1), Lines 5, 6 (LRTs, mode=2), Streetcars 501-512 (mode=0).
// Writes directly into a flat Float32Array (8 floats / 32 bytes per vehicle):
//   [x, y, z, yaw, mode, routeId, occupancy, scale]
// Designed so real BusTime GTFS-RT + gtfsrt.ttc.ca/trips/subway can drop straight into the same buffer.
(function (root) {
  const VEHICLE_STRIDE = 8;

  function sampleTrack(track, dist, dir, laneOffset) {
    const pts = track.pts;
    const cum = track.cumDist;
    const n = track.pointCount;
    const d = Math.max(0, Math.min(track.totalLen, dist));

    let lo = 0, hi = n - 1;
    while (lo + 1 < hi) {
      const mid = (lo + hi) >> 1;
      if (cum[mid] <= d) lo = mid;
      else hi = mid;
    }

    const segLen = Math.max(1e-4, cum[hi] - cum[lo]);
    const t = (d - cum[lo]) / segLen;
    const ax = pts[lo * 3 + 0], ay = pts[lo * 3 + 1], az = pts[lo * 3 + 2];
    const bx = pts[hi * 3 + 0], by = pts[hi * 3 + 1], bz = pts[hi * 3 + 2];

    let dx = bx - ax, dz = bz - az;
    if (dir < 0) { dx = -dx; dz = -dz; }
    const l = Math.hypot(dx, dz) || 1;
    const nx = dx / l, nz = dz / l;
    const rx = -nz, rz = nx;

    return {
      x: ax + (bx - ax) * t + rx * laneOffset,
      y: ay + (by - ay) * t,
      z: az + (bz - az) * t + rz * laneOffset,
      yaw: Math.atan2(nx, nz),
    };
  }

  function createMockTTC(tracks) {
    const agents = [];
    let seed = 133742;
    const rand = () => {
      seed = (seed * 1664525 + 1013904223) >>> 0;
      return seed / 4294967296;
    };

    for (const tr of tracks) {
      if (tr.totalLen < 120) continue;
      const mode = tr.mode; // 0 = streetcar, 1 = subway, 2 = LRT
      let count = 8;
      if (tr.routeId === 1) count = 34;
      else if (tr.routeId === 2) count = 26;
      else if (tr.routeId === 4) count = 6;
      else if (tr.routeId === 5) count = 18;
      else if (tr.routeId === 6) count = 12;
      else count = Math.max(4, Math.min(18, Math.round(tr.totalLen / 1150)));

      for (let i = 0; i < count; i++) {
        const dir = (i & 1) === 0 ? 1 : -1;
        const frac = (i + 0.35 + rand() * 0.3) / count;
        const baseSpeed = mode === 1 ? (52 + rand() * 10)
                        : mode === 2 ? (40 + rand() * 8)
                        : (22 + rand() * 6);
        const laneOffset = (mode === 1 ? 4.2 : mode === 2 ? 3.2 : 2.3) * dir;
        agents.push({
          track: tr,
          routeId: tr.routeId,
          mode,
          dist: frac * tr.totalLen,
          dir,
          baseSpeed,
          laneOffset,
          dwellTimer: 0,
          lastStopIdx: -1,
          occupancy: Math.floor(rand() * 3),
        });
      }
    }

    const data = new Float32Array(agents.length * VEHICLE_STRIDE);
    return {
      agents,
      count: agents.length,
      subwayCount: agents.filter(a => a.mode === 1).length,
      lrtCount: agents.filter(a => a.mode === 2).length,
      streetcarCount: agents.filter(a => a.mode === 0).length,
      stride: VEHICLE_STRIDE,
      data,
    };
  }

  function updateMockTTC(mock, dt) {
    const out = mock.data;
    const stride = mock.stride;
    const stepDt = Math.min(dt, 0.1);

    for (let i = 0; i < mock.agents.length; i++) {
      const a = mock.agents[i];
      const tr = a.track;
      const stops = tr.stationDists;

      if (a.dwellTimer > 0) {
        a.dwellTimer = Math.max(0, a.dwellTimer - stepDt);
      } else {
        let speedScale = 1.0;
        for (let s = 0; s < stops.length; s++) {
          const dToStop = Math.abs(a.dist - stops[s]);
          if (dToStop < 70) {
            speedScale = Math.min(speedScale, 0.25 + 0.75 * (dToStop / 70));
          }
          if (dToStop < 10 && s !== a.lastStopIdx) {
            a.lastStopIdx = s;
            a.dwellTimer = a.mode === 1 ? 1.8 : a.mode === 2 ? 1.4 : 1.0;
            break;
          }
        }
        a.dist += a.dir * a.baseSpeed * speedScale * stepDt;
        if (a.dist >= tr.totalLen) {
          a.dist = tr.totalLen;
          a.dir = -1;
          a.lastStopIdx = -1;
          a.dwellTimer = 1.2;
        } else if (a.dist <= 0) {
          a.dist = 0;
          a.dir = 1;
          a.lastStopIdx = -1;
          a.dwellTimer = 1.2;
        }
      }

      const pose = sampleTrack(tr, a.dist, a.dir, a.laneOffset);
      const o = i * stride;
      const yOff = a.mode === 1 ? 3.2 : (a.mode === 2 ? 2.6 : 2.3);
      out[o + 0] = pose.x;
      out[o + 1] = pose.y + yOff;
      out[o + 2] = pose.z;
      out[o + 3] = pose.yaw;
      out[o + 4] = a.mode;
      out[o + 5] = a.routeId;
      out[o + 6] = a.occupancy;
      out[o + 7] = 1.0;
    }
    return mock;
  }

  root.SixShift = root.SixShift || {};
  root.SixShift.TTC = { VEHICLE_STRIDE, createMockTTC, updateMockTTC };
})(window);
