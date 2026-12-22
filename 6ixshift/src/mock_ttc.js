// Clean mock live TTC boundary.
// Produces a flat Float32Array of vehicles matching what a live BusTime + gtfsrt.ttc.ca poller will write:
// Stride = 8 floats per vehicle: [x, y, z, yaw, mode, routeId, occupancy, lengthScale]
//   mode: 0 = surface streetcar, 1 = underground subway
(function (root) {
  const VEHICLE_STRIDE = 8;

  function sampleTrack(track, dist, dir, laneOffset) {
    const clamped = Math.max(0, Math.min(track.totalLen, dist));
    const cum = track.cumDist;
    // Binary search segment
    let lo = 0, hi = track.pointCount - 1;
    while (lo + 1 < hi) {
      const mid = (lo + hi) >> 1;
      if (cum[mid] <= clamped) lo = mid; else hi = mid;
    }
    const segLen = Math.max(1e-4, cum[hi] - cum[lo]);
    const t = (clamped - cum[lo]) / segLen;
    const ax = track.pts[lo * 3], ay = track.pts[lo * 3 + 1], az = track.pts[lo * 3 + 2];
    const bx = track.pts[hi * 3], by = track.pts[hi * 3 + 1], bz = track.pts[hi * 3 + 2];
    let dx = bx - ax, dz = bz - az;
    const dl = Math.hypot(dx, dz) || 1;
    dx /= dl; dz /= dl;
    if (dir < 0) { dx = -dx; dz = -dz; }
    // Perpendicular right offset so opposing directions pass cleanly
    const rx = -dz * laneOffset;
    const rz = dx * laneOffset;
    return {
      x: ax + (bx - ax) * t + rx,
      y: ay + (by - ay) * t,
      z: az + (bz - az) * t + rz,
      yaw: Math.atan2(dx, dz),
    };
  }

  function createMockTTC(tracks) {
    const agents = [];
    // Deterministic pseudo-random helper
    let seed = 619416;
    const rand = () => {
      seed = (seed * 1664525 + 1013904223) >>> 0;
      return seed / 4294967296;
    };

    for (const tr of tracks) {
      if (tr.totalLen < 200) continue;
      const isSubway = tr.mode === 1;
      const countPerDir = isSubway
        ? (tr.routeId === 1 ? 7 : 4)
        : Math.max(3, Math.round(tr.totalLen / 750));

      for (const dir of [1, -1]) {
        for (let i = 0; i < countPerDir; i++) {
          const baseDist = ((i + 0.15 + rand() * 0.25) / countPerDir) * tr.totalLen;
          agents.push({
            track: tr,
            routeId: tr.routeId,
            mode: tr.mode,
            dir,
            dist: baseDist,
            baseSpeed: isSubway ? (32 + rand() * 6) : (16 + rand() * 5), // miniature timelapse feel
            dwellTimer: 0,
            lastStopIdx: -1,
            occupancy: Math.floor(rand() * 3), // 0=empty, 1=seats, 2=full
            laneOffset: isSubway ? (dir > 0 ? 3.2 : -3.2) : (dir > 0 ? 2.1 : -2.1),
          });
        }
      }
    }

    const data = new Float32Array(agents.length * VEHICLE_STRIDE);
    return {
      agents,
      count: agents.length,
      subwayCount: agents.filter(a => a.mode === 1).length,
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
        // Smooth ease-in/out near stations
        let speedScale = 1.0;
        for (let s = 0; s < stops.length; s++) {
          const dToStop = Math.abs(a.dist - stops[s]);
          if (dToStop < 55) {
            speedScale = Math.min(speedScale, 0.25 + 0.75 * (dToStop / 55));
          }
          if (dToStop < 8 && s !== a.lastStopIdx) {
            a.lastStopIdx = s;
            a.dwellTimer = a.mode === 1 ? 1.8 : 1.1;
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
      out[o + 0] = pose.x;
      out[o + 1] = pose.y + (a.mode === 1 ? 3.2 : 2.3);
      out[o + 2] = pose.z;
      out[o + 3] = pose.yaw;
      out[o + 4] = a.mode;
      out[o + 5] = a.routeId;
      out[o + 6] = a.occupancy;
      out[o + 7] = a.mode === 1 ? 1.0 : 1.0;
    }
    return mock;
  }

  root.SixShift = root.SixShift || {};
  root.SixShift.TTC = { VEHICLE_STRIDE, createMockTTC, updateMockTTC };
})(window);
