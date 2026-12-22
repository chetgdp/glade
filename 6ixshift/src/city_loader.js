// Binary city.bin loader (supports Histos-inlined gzipped base64 OR local fetch)
(function (root) {
  const MAGIC = 0x36585348; // "6XSH"
  const VERT_STRIDE = 16;   // float32 x,y,z + uint32 packedNormMat

  async function gunzipBytes(u8) {
    const ds = new DecompressionStream("gzip");
    const stream = new Blob([u8]).stream().pipeThrough(ds);
    return new Uint8Array(await new Response(stream).arrayBuffer());
  }

  function decodeBase64ToU8(b64) {
    const bin = atob(b64);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
  }

  async function loadCityBinary() {
    let rawBytes;
    if (typeof root.__CITY_BIN_GZ_B64__ === "string" && root.__CITY_BIN_GZ_B64__.length > 0) {
      const gz = decodeBase64ToU8(root.__CITY_BIN_GZ_B64__);
      rawBytes = await gunzipBytes(gz);
    } else {
      const resp = await fetch("./city.bin");
      if (!resp.ok) throw new Error("Failed to fetch city.bin: " + resp.status);
      rawBytes = new Uint8Array(await resp.arrayBuffer());
    }

    const dv = new DataView(rawBytes.buffer, rawBytes.byteOffset, rawBytes.byteLength);
    const magic = dv.getUint32(0, true);
    if (magic !== MAGIC) throw new Error("Invalid city.bin magic: 0x" + magic.toString(16));
    const version = dv.getUint32(4, true);
    const solidVertCount = dv.getUint32(8, true);
    const groundVertCount = dv.getUint32(12, true);
    const tunnelVertCount = dv.getUint32(16, true);
    const surfaceTrackVertCount = dv.getUint32(20, true);
    const trackCount = dv.getUint32(24, true);
    const stationCount = dv.getUint32(28, true);

    let off = 32;
    const takeBuf = (vCount) => {
      const bytes = vCount * VERT_STRIDE;
      const view = rawBytes.subarray(off, off + bytes);
      off += bytes;
      return view;
    };

    const solidBytes = takeBuf(solidVertCount);
    const groundBytes = takeBuf(groundVertCount);
    const tunnelBytes = takeBuf(tunnelVertCount);
    const surfaceTrackBytes = takeBuf(surfaceTrackVertCount);

    const tracks = [];
    for (let i = 0; i < trackCount; i++) {
      const routeId = dv.getUint32(off, true); off += 4;
      const mode = dv.getUint32(off, true); off += 4;
      const pointCount = dv.getUint32(off, true); off += 4;
      const stationCountOnTrack = dv.getUint32(off, true); off += 4;

      const pts = new Float32Array(pointCount * 3);
      for (let p = 0; p < pointCount * 3; p++) {
        pts[p] = dv.getFloat32(off, true);
        off += 4;
      }
      const stationDists = new Float32Array(stationCountOnTrack);
      for (let s = 0; s < stationCountOnTrack; s++) {
        stationDists[s] = dv.getFloat32(off, true);
        off += 4;
      }

      // Precompute cumulative arc lengths along track
      const cumDist = new Float32Array(pointCount);
      for (let p = 1; p < pointCount; p++) {
        const dx = pts[p * 3] - pts[(p - 1) * 3];
        const dz = pts[p * 3 + 2] - pts[(p - 1) * 3 + 2];
        cumDist[p] = cumDist[p - 1] + Math.hypot(dx, dz);
      }

      tracks.push({
        routeId,
        mode, // 0 = streetcar, 1 = subway
        pointCount,
        pts,
        cumDist,
        totalLen: cumDist[pointCount - 1] || 1,
        stationDists,
      });
    }

    const stations = [];
    for (let i = 0; i < stationCount; i++) {
      const x = dv.getFloat32(off, true); off += 4;
      const y = dv.getFloat32(off, true); off += 4;
      const z = dv.getFloat32(off, true); off += 4;
      const lineId = dv.getUint32(off, true); off += 4;
      stations.push({ x, y, z, lineId });
    }

    return {
      version,
      solidVertCount, groundVertCount, tunnelVertCount, surfaceTrackVertCount,
      solidBytes, groundBytes, tunnelBytes, surfaceTrackBytes,
      tracks, stations,
    };
  }

  root.SixShift = root.SixShift || {};
  root.SixShift.loadCityBinary = loadCityBinary;
})(window);
