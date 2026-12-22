#!/usr/bin/env python3
"""
Bake full City of Toronto (TTC extent: Etobicoke to Scarborough, Lake Ontario & Islands to Steeles/VMC)
into 6ixshift/src/city.bin and render a pure-CPU verification plot to 6ixshift/measurement/city_map_full.png.

Data sources:
- Toronto Open Data 3D Massing 2026 Shapefile (EPSG:3857)
- Toronto Open Data Merged GTFS (Lines 1, 2, 4, 5, 6 + all active streetcar routes)
- OpenStreetMap Overpass exports (Lake Ontario shoreline & Toronto Islands, parks, highways/arterials, rail corridors)
"""

import csv
import io
import json
import math
import os
import struct
import zipfile
from collections import defaultdict
import numpy as np
from PIL import Image, ImageDraw

# Full City of Toronto / TTC extent bounding box
LAT_S, LAT_N = 43.580, 43.805
LON_W, LON_E = -79.640, -79.115
LAT0, LON0 = 43.6525, -79.3830  # Origin at Queen & Bay

M_PER_DEG_LAT = 111132.92
M_PER_DEG_LON = 111319.49 * math.cos(math.radians(LAT0))
EARTH_R = 6378137.0

def ll_to_xz(lat, lon):
    x = (lon - LON0) * M_PER_DEG_LON
    z = -(lat - LAT0) * M_PER_DEG_LAT
    return x, z

def merc_to_ll(mx, my):
    lon = math.degrees(mx / EARTH_R)
    lat = math.degrees(2.0 * math.atan(math.exp(my / EARTH_R)) - math.pi * 0.5)
    return lat, lon

def ll_to_merc(lat, lon):
    mx = math.radians(lon) * EARTH_R
    my = math.log(math.tan(math.pi * 0.25 + math.radians(lat) * 0.5)) * EARTH_R
    return mx, my

X_MIN, Z_MAX = ll_to_xz(LAT_S, LON_W)
X_MAX, Z_MIN = ll_to_xz(LAT_N, LON_E)

# Material IDs
MAT_CONCRETE   = 0
MAT_GLASS      = 1
MAT_BRICK      = 2
MAT_LANDMARK   = 3
MAT_GROUND     = 4
MAT_PARK       = 5
MAT_WATER      = 6
MAT_ROAD       = 7
MAT_RAIL       = 8
MAT_LINE1      = 9
MAT_LINE2      = 10
MAT_STREETCAR  = 11
MAT_STATION    = 12
MAT_LINE4      = 13
MAT_LINE5      = 14
MAT_LINE6      = 15

# Physical layer heights (strictly non-coplanar -> zero z-fighting)
Y_PLINTH_BOT = -36.0
Y_WATER      = -2.0
Y_LAND       = 0.0
Y_PARK       = 0.5
Y_ROAD       = 1.0
Y_RAIL       = 1.3
Y_SURF_TRACK = 1.6

def pack_norm_mat(nx, ny, nz, mat_id):
    l = math.sqrt(nx*nx + ny*ny + nz*nz)
    if l > 1e-8:
        nx, ny, nz = nx/l, ny/l, nz/l
    else:
        nx, ny, nz = 0.0, 1.0, 0.0
    bx = max(0, min(255, int(round((nx * 0.5 + 0.5) * 255.0))))
    by = max(0, min(255, int(round((ny * 0.5 + 0.5) * 255.0))))
    bz = max(0, min(255, int(round((nz * 0.5 + 0.5) * 255.0))))
    return bx | (by << 8) | (bz << 16) | ((mat_id & 0xFF) << 24)

class MeshBuilder:
    def __init__(self):
        self.pos = []   # flat float32 triples
        self.nm = []    # uint32 per vertex

    def add_tri(self, a, b, c, mat_id, force_up=False):
        ux, uy, uz = b[0]-a[0], b[1]-a[1], b[2]-a[2]
        vx, vy, vz = c[0]-a[0], c[1]-a[1], c[2]-a[2]
        nx = uy*vz - uz*vy
        ny = uz*vx - ux*vz
        nz = ux*vy - uy*vx
        if nx*nx + ny*ny + nz*nz < 1e-10:
            return
        if force_up and ny < 0.0:
            b, c = c, b
            nx, ny, nz = -nx, -ny, -nz
        pnm = pack_norm_mat(nx, ny, nz, mat_id)
        self.pos.extend((a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], c[2]))
        self.nm.extend((pnm, pnm, pnm))

    def add_quad(self, a, b, c, d, mat_id):
        self.add_tri(a, b, c, mat_id)
        self.add_tri(a, c, d, mat_id)

    def add_box(self, cx, cy, cz, sx, sy, sz, mat_id):
        hx, hy, hz = sx*0.5, sy*0.5, sz*0.5
        x0, x1 = cx-hx, cx+hx
        y0, y1 = cy-hy, cy+hy
        z0, z1 = cz-hz, cz+hz
        self.add_quad((x0,y1,z0),(x0,y1,z1),(x1,y1,z1),(x1,y1,z0), mat_id)
        self.add_quad((x0,y0,z0),(x1,y0,z0),(x1,y0,z1),(x0,y0,z1), mat_id)
        self.add_quad((x0,y0,z1),(x1,y0,z1),(x1,y1,z1),(x0,y1,z1), mat_id)
        self.add_quad((x1,y0,z0),(x0,y0,z0),(x0,y1,z0),(x1,y1,z0), mat_id)
        self.add_quad((x1,y0,z1),(x1,y0,z0),(x1,y1,z0),(x1,y1,z1), mat_id)
        self.add_quad((x0,y0,z0),(x0,y0,z1),(x0,y1,z1),(x0,y1,z0), mat_id)

    def add_cylinder(self, cx, cz, y0, y1, r0, r1, segs, mat_id, cap_top=True):
        ring0, ring1 = [], []
        for i in range(segs):
            ang = 2.0 * math.pi * i / segs
            ca, sa = math.cos(ang), math.sin(ang)
            ring0.append((cx + r0*ca, y0, cz + r0*sa))
            ring1.append((cx + r1*ca, y1, cz + r1*sa))
        for i in range(segs):
            j = (i + 1) % segs
            self.add_quad(ring0[j], ring0[i], ring1[i], ring1[j], mat_id)
        if cap_top and r1 > 0.05:
            top_c = (cx, y1, cz)
            for i in range(segs):
                j = (i + 1) % segs
                self.add_tri(top_c, ring1[j], ring1[i], mat_id, force_up=True)

    def count(self):
        return len(self.nm)

    def to_bytes(self):
        n = len(self.nm)
        if n == 0:
            return b""
        arr = np.empty(n, dtype=np.dtype([("x","<f4"),("y","<f4"),("z","<f4"),("nm","<u4")]))
        p = np.asarray(self.pos, dtype="<f4").reshape(n, 3)
        arr["x"] = p[:, 0]
        arr["y"] = p[:, 1]
        arr["z"] = p[:, 2]
        arr["nm"] = np.asarray(self.nm, dtype="<u4")
        return arr.tobytes()

def poly_signed_area_xz(pts):
    a = 0.0
    n = len(pts)
    for i in range(n):
        x0, z0 = pts[i]
        x1, z1 = pts[(i+1) % n]
        a += x0 * z1 - x1 * z0
    return 0.5 * a

def rdp_polyline(pts, eps):
    if len(pts) <= 2:
        return list(pts)
    eps2 = eps * eps
    stack = [(0, len(pts) - 1)]
    keep = [False] * len(pts)
    keep[0] = True
    keep[-1] = True
    while stack:
        i0, i1 = stack.pop()
        ax, az = pts[i0]
        bx, bz = pts[i1]
        dx, dz = bx - ax, bz - az
        l2 = dx*dx + dz*dz
        best_d2 = -1.0
        best_i = -1
        for i in range(i0 + 1, i1):
            px, pz = pts[i]
            if l2 < 1e-9:
                d2 = (px - ax)**2 + (pz - az)**2
            else:
                t = max(0.0, min(1.0, ((px - ax)*dx + (pz - az)*dz) / l2))
                qx, qz = ax + t*dx, az + t*dz
                d2 = (px - qx)**2 + (pz - qz)**2
            if d2 > best_d2:
                best_d2 = d2
                best_i = i
        if best_d2 > eps2 and best_i != -1:
            keep[best_i] = True
            stack.append((i0, best_i))
            stack.append((best_i, i1))
    return [pts[i] for i in range(len(pts)) if keep[i]]

def rdp_ring(pts, eps):
    if len(pts) > 1 and abs(pts[0][0]-pts[-1][0]) < 1e-4 and abs(pts[0][1]-pts[-1][1]) < 1e-4:
        pts = pts[:-1]
    if len(pts) <= 4:
        return pts
    p0 = pts[0]
    far_i = max(range(1, len(pts)), key=lambda i: (pts[i][0]-p0[0])**2 + (pts[i][1]-p0[1])**2)
    a = rdp_polyline(pts[:far_i+1], eps)
    b = rdp_polyline(pts[far_i:] + [pts[0]], eps)
    out = a[:-1] + b[:-1]
    clean = []
    min_d2 = max(0.25, (eps * 0.25)**2)
    for p in out:
        if not clean or (p[0]-clean[-1][0])**2 + (p[1]-clean[-1][1])**2 > min_d2:
            clean.append(p)
    if len(clean) > 1 and (clean[0][0]-clean[-1][0])**2 + (clean[0][1]-clean[-1][1])**2 <= min_d2:
        clean.pop()
    return clean

def point_in_tri_2d(p, a, b, c):
    def sign(p1, p2, p3):
        return (p1[0]-p3[0])*(p2[1]-p3[1]) - (p2[0]-p3[0])*(p1[1]-p3[1])
    d1 = sign(p, a, b)
    d2 = sign(p, b, c)
    d3 = sign(p, c, a)
    has_neg = (d1 < -1e-9) or (d2 < -1e-9) or (d3 < -1e-9)
    has_pos = (d1 > 1e-9) or (d2 > 1e-9) or (d3 > 1e-9)
    return not (has_neg and has_pos)

def ear_clip_xz(pts):
    n = len(pts)
    if n < 3:
        return []
    if n == 3:
        return [(0, 1, 2)]
    idx = list(range(n))
    tris = []
    guard = n * n + 10
    while len(idx) > 3 and guard > 0:
        guard -= 1
        ear_found = False
        m = len(idx)
        for i in range(m):
            i0 = idx[(i - 1) % m]
            i1 = idx[i]
            i2 = idx[(i + 1) % m]
            a, b, c = pts[i0], pts[i1], pts[i2]
            cy = (b[1]-a[1])*(c[0]-a[0]) - (b[0]-a[0])*(c[1]-a[1])
            if cy <= 1e-6:
                continue
            inside = False
            for j in range(m):
                ij = idx[j]
                if ij == i0 or ij == i1 or ij == i2:
                    continue
                if point_in_tri_2d(pts[ij], a, b, c):
                    inside = True
                    break
            if not inside:
                tris.append((i0, i1, i2))
                idx.pop(i)
                ear_found = True
                break
        if not ear_found:
            for k in range(1, len(idx)-1):
                tris.append((idx[0], idx[k], idx[k+1]))
            return tris
    if len(idx) == 3:
        tris.append((idx[0], idx[1], idx[2]))
    return tris

def inset_ring_toward_centroid(pts, inset_m):
    if inset_m <= 0.0 or len(pts) < 3:
        return pts
    cx = sum(p[0] for p in pts) / len(pts)
    cz = sum(p[1] for p in pts) / len(pts)
    out = []
    for x, z in pts:
        dx, dz = cx - x, cz - z
        d = math.hypot(dx, dz)
        if d > inset_m * 3.0:
            s = inset_m / d
            out.append((x + dx * s, z + dz * s))
        else:
            out.append((x, z))
    return out

def extrude_polygon(mb, pts, y0, y1, mat_id):
    if len(pts) < 3 or y1 <= y0 + 0.1:
        return False
    if poly_signed_area_xz(pts) > 0:
        pts = list(reversed(pts))
    tris = ear_clip_xz(pts)
    for i0, i1, i2 in tris:
        a = (pts[i0][0], y1, pts[i0][1])
        b = (pts[i1][0], y1, pts[i1][1])
        c = (pts[i2][0], y1, pts[i2][1])
        mb.add_tri(a, b, c, mat_id, force_up=True)
    n = len(pts)
    for i in range(n):
        j = (i + 1) % n
        x0, z0 = pts[i]
        x1, z1 = pts[j]
        mb.add_quad((x0, y0, z0), (x1, y0, z1), (x1, y1, z1), (x0, y1, z0), mat_id)
    return True

def add_flat_polygon(mb, pts, y, mat_id):
    if len(pts) < 3:
        return
    if poly_signed_area_xz(pts) > 0:
        pts = list(reversed(pts))
    for i0, i1, i2 in ear_clip_xz(pts):
        mb.add_tri((pts[i0][0], y, pts[i0][1]), (pts[i1][0], y, pts[i1][1]), (pts[i2][0], y, pts[i2][1]), mat_id, force_up=True)

def add_ribbon(mb, pts_xyz, half_w, mat_id, thickness=0.0):
    if len(pts_xyz) < 2:
        return
    for i in range(len(pts_xyz) - 1):
        ax, ay, az = pts_xyz[i]
        bx, by, bz = pts_xyz[i+1]
        dx, dz = bx - ax, bz - az
        l = math.hypot(dx, dz)
        if l < 0.2:
            continue
        px, pz = -dz / l * half_w, dx / l * half_w
        p0 = (ax - px, ay, az - pz)
        p1 = (ax + px, ay, az + pz)
        p2 = (bx + px, by, bz + pz)
        p3 = (bx - px, by, bz - pz)
        mb.add_tri(p0, p1, p2, mat_id, force_up=True)
        mb.add_tri(p0, p2, p3, mat_id, force_up=True)
        if thickness > 0.0:
            q0 = (p0[0], p0[1]-thickness, p0[2])
            q1 = (p1[0], p1[1]-thickness, p1[2])
            q2 = (p2[0], p2[1]-thickness, p2[2])
            q3 = (p3[0], p3[1]-thickness, p3[2])
            mb.add_quad(q0, p0, p3, q3, mat_id)
            mb.add_quad(p1, q1, q2, p2, mat_id)

def build_cn_tower(mb):
    cx, cz = ll_to_xz(43.64257, -79.38706)
    mb.add_cylinder(cx, cz, 0.0, 22.0, 28.0, 22.0, 6, MAT_LANDMARK)
    mb.add_cylinder(cx, cz, 22.0, 335.0, 17.0, 7.5, 6, MAT_LANDMARK)
    mb.add_cylinder(cx, cz, 335.0, 344.0, 7.5, 22.0, 12, MAT_LANDMARK)
    mb.add_cylinder(cx, cz, 344.0, 358.0, 22.0, 22.0, 12, MAT_GLASS)
    mb.add_cylinder(cx, cz, 358.0, 372.0, 22.0, 7.0, 12, MAT_LANDMARK)
    mb.add_cylinder(cx, cz, 372.0, 442.0, 6.2, 4.8, 8, MAT_LANDMARK)
    mb.add_cylinder(cx, cz, 442.0, 454.0, 8.5, 8.5, 10, MAT_GLASS)
    mb.add_cylinder(cx, cz, 454.0, 553.0, 3.2, 0.4, 6, MAT_LANDMARK)

def build_rogers_dome(mb):
    cx, cz = ll_to_xz(43.64144, -79.38935)
    mb.add_cylinder(cx, cz, 0.0, 42.0, 108.0, 108.0, 16, MAT_CONCRETE)
    mb.add_cylinder(cx, cz, 42.0, 68.0, 106.0, 78.0, 16, MAT_LANDMARK)
    mb.add_cylinder(cx, cz, 68.0, 86.0, 78.0, 28.0, 16, MAT_LANDMARK)

def clip_polyline(pts_xz, margin=50.0):
    segs = []
    cur = []
    for (x, z) in pts_xz:
        inside = (X_MIN - margin <= x <= X_MAX + margin) and (Z_MIN - margin <= z <= Z_MAX + margin)
        if inside:
            cur.append((x, z))
        else:
            if len(cur) >= 2:
                segs.append(cur)
            cur = []
    if len(cur) >= 2:
        segs.append(cur)
    return segs

def simplify_polyline(pts, min_step=18.0):
    if len(pts) <= 2:
        return pts
    out = [pts[0]]
    for p in pts[1:-1]:
        if (p[0]-out[-1][0])**2 + (p[1]-out[-1][1])**2 >= min_step*min_step:
            out.append(p)
    out.append(pts[-1])
    return out

# ---------------------------------------------------------------------------
# 1. TTC GTFS TRACKS & STATIONS (Lines 1, 2, 4, 5, 6 + all active streetcars)
# ---------------------------------------------------------------------------
def load_gtfs_tracks(gtfs_zip):
    rapid_routes = {"1", "2", "4", "5", "6"}
    streetcar_routes = {"501", "503", "504", "505", "506", "507", "508", "509", "510", "511", "512"}
    target_routes = rapid_routes | streetcar_routes

    route_shapes = defaultdict(lambda: defaultdict(int))
    route_sample_trip = {}

    with zipfile.ZipFile(gtfs_zip) as z:
        with z.open("trips.txt") as f:
            reader = csv.DictReader(io.TextIOWrapper(f, encoding="utf-8-sig"))
            for row in reader:
                rid = row["route_id"].strip()
                if rid in target_routes:
                    sid = row["shape_id"].strip()
                    if sid:
                        route_shapes[rid][sid] += 1
                        if (rid, sid) not in route_sample_trip:
                            route_sample_trip[(rid, sid)] = row["trip_id"].strip()

        chosen_shapes = {}
        wanted_shape_ids = set()
        for rid in sorted(route_shapes.keys(), key=int):
            # Consider top 10 most frequent shapes to find full-length trunk
            top_sids = [sid for sid, _ in sorted(route_shapes[rid].items(), key=lambda kv: -kv[1])[:10]]
            chosen_shapes[rid] = top_sids
            wanted_shape_ids.update(top_sids)

        shape_pts = defaultdict(list)
        with z.open("shapes.txt") as f:
            reader = csv.DictReader(io.TextIOWrapper(f, encoding="utf-8-sig"))
            for row in reader:
                sid = row["shape_id"].strip()
                if sid in wanted_shape_ids:
                    lat = float(row["shape_pt_lat"])
                    lon = float(row["shape_pt_lon"])
                    seq = int(row["shape_pt_sequence"])
                    shape_pts[sid].append((seq, ll_to_xz(lat, lon), lat, lon))

        for sid in shape_pts:
            shape_pts[sid].sort(key=lambda t: t[0])

        stops_by_id = {}
        with z.open("stops.txt") as f:
            reader = csv.DictReader(io.TextIOWrapper(f, encoding="utf-8-sig"))
            for row in reader:
                sid = row["stop_id"].strip()
                if not row["stop_lat"].strip() or not row["stop_lon"].strip():
                    continue
                lat = float(row["stop_lat"])
                lon = float(row["stop_lon"])
                stops_by_id[sid] = (row["stop_name"].strip(), lat, lon, row.get("parent_station","").strip())

        best_shape_for_route = {}
        wanted_trips = set()
        for rid, sids in chosen_shapes.items():
            best_seg = []
            best_sid = None
            best_len = 0.0
            for sid in sids:
                pts_xz = [p for _, p, _, _ in shape_pts.get(sid, [])]
                segs = clip_polyline(pts_xz, margin=200.0)
                for seg in segs:
                    l = sum(math.hypot(seg[i+1][0]-seg[i][0], seg[i+1][1]-seg[i][1]) for i in range(len(seg)-1))
                    if l > best_len:
                        best_len = l
                        best_seg = seg
                        best_sid = sid
            if best_seg:
                step = 28.0 if rid in rapid_routes else 22.0
                best_shape_for_route[rid] = (best_sid, simplify_polyline(best_seg, step))
                wanted_trips.add(route_sample_trip[(rid, best_sid)])

        trip_stops = defaultdict(list)
        with z.open("stop_times.txt") as f:
            reader = csv.DictReader(io.TextIOWrapper(f, encoding="utf-8-sig"))
            for row in reader:
                tid = row["trip_id"].strip()
                if tid in wanted_trips:
                    trip_stops[tid].append((int(row["stop_sequence"]), row["stop_id"].strip()))

    tunnel_mb = MeshBuilder()
    surface_mb = MeshBuilder()
    tracks_out = []   # (route_id_int, mode, pts_xyz, station_dists)  mode: 0=streetcar, 1=subway, 2=LRT
    stations_out = [] # (x, y, z, line_id)
    seen_stations = set()

    # Line 5 Brentcliffe portal threshold (x coordinate of lon -79.358)
    l5_portal_x, _ = ll_to_xz(43.713, -79.358)

    for rid in sorted(best_shape_for_route.keys(), key=int):
        sid, seg_xz = best_shape_for_route[rid]
        rid_int = int(rid)
        if rid in ("1", "2", "4"):
            mode = 1
        elif rid in ("5", "6"):
            mode = 2
        else:
            mode = 0

        if rid == "1":
            mat = MAT_LINE1
            pts_xyz = [(x, -18.0, z) for (x, z) in seg_xz]
            add_ribbon(tunnel_mb, pts_xyz, 7.5, mat, thickness=2.6)
        elif rid == "2":
            mat = MAT_LINE2
            pts_xyz = [(x, -24.0, z) for (x, z) in seg_xz]
            add_ribbon(tunnel_mb, pts_xyz, 7.5, mat, thickness=2.6)
        elif rid == "4":
            mat = MAT_LINE4
            pts_xyz = [(x, -20.0, z) for (x, z) in seg_xz]
            add_ribbon(tunnel_mb, pts_xyz, 7.5, mat, thickness=2.6)
        elif rid == "5":
            mat = MAT_LINE5
            pts_xyz = []
            for (x, z) in seg_xz:
                # Smooth portal transition around Brentcliffe/Laird (-79.358)
                if x < l5_portal_x - 220.0:
                    y = -16.0
                elif x > l5_portal_x + 220.0:
                    y = Y_SURF_TRACK
                else:
                    t = (x - (l5_portal_x - 220.0)) / 440.0
                    y = -16.0 + t * (Y_SURF_TRACK - (-16.0))
                pts_xyz.append((x, y, z))
            # Split ribbon cleanly between underground tunnel mesh and surface track mesh
            for i in range(len(pts_xyz) - 1):
                seg2 = [pts_xyz[i], pts_xyz[i+1]]
                if 0.5 * (seg2[0][1] + seg2[1][1]) < -1.0:
                    add_ribbon(tunnel_mb, seg2, 6.5, mat, thickness=2.2)
                else:
                    add_ribbon(surface_mb, seg2, 3.6, mat, thickness=0.0)
        elif rid == "6":
            mat = MAT_LINE6
            pts_xyz = [(x, Y_SURF_TRACK, z) for (x, z) in seg_xz]
            add_ribbon(surface_mb, pts_xyz, 3.6, mat, thickness=0.0)
        else:
            mat = MAT_STREETCAR
            pts_xyz = [(x, Y_SURF_TRACK, z) for (x, z) in seg_xz]
            add_ribbon(surface_mb, pts_xyz, 2.8, mat, thickness=0.0)

        cum = [0.0]
        for i in range(len(seg_xz) - 1):
            cum.append(cum[-1] + math.hypot(seg_xz[i+1][0]-seg_xz[i][0], seg_xz[i+1][1]-seg_xz[i][1]))

        tid = route_sample_trip[(rid, sid)]
        st_list = sorted(trip_stops.get(tid, []), key=lambda t: t[0])
        st_dists = []
        for _, stop_id in st_list:
            if stop_id not in stops_by_id:
                continue
            sname, lat, lon, parent = stops_by_id[stop_id]
            sx, sz = ll_to_xz(lat, lon)
            if not (X_MIN - 200 <= sx <= X_MAX + 200 and Z_MIN - 200 <= sz <= Z_MAX + 200):
                continue
            best_i = min(range(len(seg_xz)), key=lambda i: (seg_xz[i][0]-sx)**2 + (seg_xz[i][1]-sz)**2)
            d2 = (seg_xz[best_i][0]-sx)**2 + (seg_xz[best_i][1]-sz)**2
            if d2 < 140.0**2:
                st_dists.append(cum[best_i])
                if rid in rapid_routes:
                    key = (rid_int, parent or sname.split(" - ")[0].split(" Station")[0])
                    if key not in seen_stations:
                        seen_stations.add(key)
                        px, py, pz = pts_xyz[best_i]
                        stations_out.append((px, py, pz, rid_int))
                        target_mb = tunnel_mb if py < -1.0 else surface_mb
                        target_mb.add_box(px, py + 2.8, pz, 34.0, 7.5, 34.0, MAT_STATION)

        st_dists = sorted(set(round(d, 1) for d in st_dists))
        tracks_out.append((rid_int, mode, pts_xyz, st_dists))
        mname = {0: "streetcar", 1: "subway", 2: "LRT"}[mode]
        print(f"Track route {rid:>3} ({mname:<9}): {len(pts_xyz):>4} pts, {cum[-1]/1000:5.2f} km, {len(st_dists):>3} stops")

    print(f"Rapid transit stations baked: {len(stations_out)}, tunnel verts: {tunnel_mb.count()}, surface track verts: {surface_mb.count()}")
    return tunnel_mb, surface_mb, tracks_out, stations_out

def build_transit_corridor_grid(tracks_out, cell_m=400.0, radius_cells=2):
    """Spatial hash grid of cells within ~750m of any TTC rapid transit or streetcar track."""
    cells = set()
    for _, _, pts_xyz, _ in tracks_out:
        for i in range(len(pts_xyz) - 1):
            ax, _, az = pts_xyz[i]
            bx, _, bz = pts_xyz[i+1]
            dist = math.hypot(bx - ax, bz - az)
            steps = max(1, int(dist / (cell_m * 0.5)))
            for s in range(steps + 1):
                t = s / steps
                x = ax + (bx - ax) * t
                z = az + (bz - az) * t
                gx = int(math.floor(x / cell_m))
                gz = int(math.floor(z / cell_m))
                for dx in range(-radius_cells, radius_cells + 1):
                    for dz in range(-radius_cells, radius_cells + 1):
                        if dx*dx + dz*dz <= radius_cells*radius_cells + 1:
                            cells.add((gx + dx, gz + dz))
    return cells, cell_m

# ---------------------------------------------------------------------------
# 2. CITY-WIDE 2026 3D MASSING WITH DETERMINISTIC SPATIAL-DENSITY LOD
# ---------------------------------------------------------------------------
def load_buildings(shp_path, dbf_path, transit_cells, cell_m):
    mx_min, my_min = ll_to_merc(LAT_S, LON_W)
    mx_max, my_max = ll_to_merc(LAT_N, LON_E)

    cn_x, cn_z = ll_to_xz(43.64257, -79.38706)
    rc_x, rc_z = ll_to_xz(43.64144, -79.38935)

    dbf = open(dbf_path, "rb")
    dhdr = dbf.read(32)
    _, _, _, _, nrec, hlen, rlen = struct.unpack("<BBBBIHH", dhdr[:12])
    fields = []
    off = 1
    while True:
        fd = dbf.read(32)
        if not fd or fd[0] == 0x0D:
            break
        name = fd[:11].split(b"\x00")[0].decode("ascii", "ignore")
        flen = fd[16]
        fields.append((name, off, flen))
        off += flen
    fmap = {name: (foff, flen) for name, foff, flen in fields}
    h_off, h_len = fmap["bldgheight"]
    a_off, a_len = fmap["st_area"]
    id_off, id_len = fmap["buildingid"]

    # Pass 1: fast bounding-box + LOD pre-filter, keep largest footprint per unique buildingid
    best_by_bid = {}  # bid -> (area, height, body_pos, blen, tier)
    with open(shp_path, "rb") as shp:
        shp.seek(100)
        rec_idx = 0
        while True:
            rh = shp.read(8)
            if len(rh) < 8:
                break
            rnum, rwords = struct.unpack(">ii", rh)
            rbytes = rwords * 2
            if rbytes < 36:
                shp.seek(rbytes, 1)
                rec_idx += 1
                continue
            head = shp.read(36)
            stype = struct.unpack("<i", head[:4])[0]
            if stype not in (5, 15, 25):
                shp.seek(rbytes - 36, 1)
                rec_idx += 1
                continue
            bxmin, bymin, bxmax, bymax = struct.unpack("<4d", head[4:36])
            body_pos = shp.tell()
            shp.seek(rbytes - 36, 1)
            if bxmax < mx_min or bxmin > mx_max or bymax < my_min or bymin > my_max:
                rec_idx += 1
                continue

            # Approximate centroid in local XZ from shapefile bbox
            clat, clon = merc_to_ll(0.5*(bxmin + bxmax), 0.5*(bymin + bymax))
            cx, cz = ll_to_xz(clat, clon)

            # Determine spatial LOD tier
            if -2800.0 <= cx <= 2800.0 and -2400.0 <= cz <= 2000.0:
                tier = 0  # Downtown core
            elif (int(math.floor(cx / cell_m)), int(math.floor(cz / cell_m))) in transit_cells:
                tier = 1  # TTC transit corridor (~750m)
            elif -7500.0 <= cx <= 7500.0 and -6500.0 <= cz <= 3500.0:
                tier = 1  # Inner Toronto
            else:
                tier = 2  # Outer Etobicoke / North York / Scarborough

            dbf.seek(hlen + rec_idx * rlen)
            drec = dbf.read(rlen)
            try:
                height = float(drec[h_off:h_off+h_len].strip() or "0")
                area = float(drec[a_off:a_off+a_len].strip() or "0")
                bid = int(drec[id_off:id_off+id_len].strip() or "0")
            except ValueError:
                rec_idx += 1
                continue

            keep = False
            if tier == 0:
                keep = (height >= 7.5 and area >= 70.0) or (height >= 6.0 and area >= 160.0)
            elif tier == 1:
                keep = (height >= 13.5 and area >= 110.0) or (height >= 10.5 and area >= 450.0)
            else:
                keep = (height >= 15.0 and area >= 140.0) or (height >= 11.0 and area >= 950.0)

            if keep:
                prev = best_by_bid.get(bid)
                if prev is None or area > prev[0]:
                    best_h = max(height, prev[1]) if prev is not None else height
                    best_by_bid[bid] = (area, best_h, body_pos, rbytes - 36, tier)
                elif height > prev[1]:
                    best_by_bid[bid] = (prev[0], height, prev[2], prev[3], min(prev[4], tier))
            rec_idx += 1

    print(f"Shapefile scanned ({rec_idx:,} records) -> {len(best_by_bid):,} unique buildings passed LOD filter")

    solid = MeshBuilder()
    bldg_preview = []
    count = 0
    tier_counts = [0, 0, 0]

    with open(shp_path, "rb") as shp:
        for bid, (area, height, body_pos, blen, tier) in best_by_bid.items():
            shp.seek(body_pos)
            body = shp.read(blen)
            nparts, npts = struct.unpack("<ii", body[:8])
            if nparts < 1 or npts < 3:
                continue
            parts = struct.unpack(f"<{nparts}i", body[8:8 + nparts*4])
            pts_off = 8 + nparts * 4
            p_end = parts[1] if nparts > 1 else npts
            raw = struct.unpack(f"<{p_end*2}d", body[pts_off:pts_off + p_end*16])
            ring = []
            cx_sum, cz_sum = 0.0, 0.0
            for k in range(p_end):
                lat, lon = merc_to_ll(raw[2*k], raw[2*k+1])
                x, z = ll_to_xz(lat, lon)
                ring.append((x, z))
                cx_sum += x
                cz_sum += z
            cx, cz = cx_sum / p_end, cz_sum / p_end

            if (cx - cn_x)**2 + (cz - cn_z)**2 < 48.0**2:
                continue
            if (cx - rc_x)**2 + (cz - rc_z)**2 < 118.0**2 and height > 15.0:
                continue

            # Tier-adaptive RDP simplification for crisp low-poly silhouettes
            if tier == 0:
                eps = 2.6 if area > 400.0 else 2.0
                max_v = 11
            elif tier == 1:
                eps = 3.5 if area > 500.0 else 2.8
                max_v = 9
            else:
                eps = 4.5 if area > 900.0 else 3.5
                max_v = 8

            simp = rdp_ring(ring, eps)
            if len(simp) > max_v:
                simp = rdp_ring(simp, eps * 1.8)
            if len(simp) > max_v + 2:
                simp = rdp_ring(simp, eps * 3.0)
            if len(simp) < 3:
                continue

            # Anti-z-fighting: slight deterministic height jitter (+-0.08m) & 0.08m footprint inset
            h_hash = ((bid * 2654435761) & 0xFFFF) / 65535.0
            h_jitter = (h_hash * 2.0 - 1.0) * 0.08
            h_final = max(3.0, height + h_jitter)
            simp = inset_ring_toward_centroid(simp, 0.08)

            if height >= 250.0:
                mat = MAT_LANDMARK if (bid % 3 == 0) else MAT_GLASS
            elif height >= 60.0:
                mat = MAT_GLASS if (bid % 5 != 0) else MAT_CONCRETE
            elif height >= 26.0:
                mat = MAT_CONCRETE if (bid % 3 != 0) else MAT_GLASS
            else:
                mat = MAT_BRICK if (bid % 2 == 0) else MAT_CONCRETE

            if extrude_polygon(solid, simp, Y_LAND, h_final, mat):
                count += 1
                tier_counts[tier] += 1
                bldg_preview.append((cx, cz, h_final))

    dbf.close()
    build_cn_tower(solid)
    build_rogers_dome(solid)
    print(f"Buildings baked: {count:,} (core={tier_counts[0]:,}, corridor/inner={tier_counts[1]:,}, outer={tier_counts[2]:,}), solid verts: {solid.count():,} ({solid.count()//3:,} tris)")
    return solid, bldg_preview

# ---------------------------------------------------------------------------
# 3. REAL LAKE ONTARIO SHORELINE, TORONTO ISLANDS, PARKS, HIGHWAYS & RAIL
# ---------------------------------------------------------------------------
def stitch_ways(ways_dict, nodes_dict, way_ids):
    segs = []
    for wid in way_ids:
        w = ways_dict.get(wid)
        if not w:
            continue
        nds = [nid for nid in w.get("nodes", []) if nid in nodes_dict]
        if len(nds) >= 2:
            segs.append(nds)
    used = [False] * len(segs)
    end_map = defaultdict(list)
    for i, s in enumerate(segs):
        end_map[s[0]].append((i, 0))
        end_map[s[-1]].append((i, 1))
    chains = []
    for i in range(len(segs)):
        if used[i]:
            continue
        used[i] = True
        chain = list(segs[i])
        while True:
            tail = chain[-1]
            nxt = None
            for idx, side in end_map[tail]:
                if not used[idx]:
                    nxt = (idx, side)
                    break
            if nxt is None:
                break
            idx, side = nxt
            used[idx] = True
            s = segs[idx]
            chain.extend(s[1:] if side == 0 else list(reversed(s[:-1])))
        while True:
            head = chain[0]
            prv = None
            for idx, side in end_map[head]:
                if not used[idx]:
                    prv = (idx, side)
                    break
            if prv is None:
                break
            idx, side = prv
            used[idx] = True
            s = segs[idx]
            chain = (s[:-1] if side == 1 else list(reversed(s[1:]))) + chain
        chains.append(chain)
    return chains

def load_osm_ground(coast_path, roads_path, parks_path):
    ground = MeshBuilder()
    pad = 400.0
    gx0, gx1 = X_MIN - pad, X_MAX + pad
    gz0, gz1 = Z_MIN - pad, Z_MAX + pad

    # --- A. Lake Ontario Shoreline + Toronto Islands ---
    with open(coast_path, "r") as f:
        cd = json.load(f)
    cnodes = {e["id"]: (e["lat"], e["lon"]) for e in cd["elements"] if e["type"] == "node"}
    cways = {e["id"]: e for e in cd["elements"] if e["type"] == "way"}
    crel = [e for e in cd["elements"] if e["type"] == "relation"][0]

    outer_ids = [m["ref"] for m in crel["members"] if m["type"] == "way" and m.get("role") == "outer" and m["ref"] in cways]
    inner_ids = [m["ref"] for m in crel["members"] if m["type"] == "way" and m.get("role") == "inner" and m["ref"] in cways]

    outer_chains = stitch_ways(cways, cnodes, outer_ids)
    inner_chains = stitch_ways(cways, cnodes, inner_ids)

    # Extract the continuous shoreline arc passing through our Toronto bbox [gx0..gx1, gz0..gz1]
    lake_ring = [ll_to_xz(*cnodes[nid]) for nid in max(outer_chains, key=len)]
    # Find contiguous runs inside [gx0..gx1, gz0..gz1] (unwrap cyclic ring starting outside bbox)
    out_idx = next((i for i, (x, z) in enumerate(lake_ring) if not (gx0 <= x <= gx1 and gz0 <= z <= gz1)), 0)
    unwrapped = lake_ring[out_idx:] + lake_ring[:out_idx]
    runs = []
    cur = []
    for p in unwrapped:
        if gx0 <= p[0] <= gx1 and gz0 <= p[1] <= gz1:
            cur.append(p)
        else:
            if len(cur) >= 10:
                runs.append(cur)
            cur = []
    if len(cur) >= 10:
        runs.append(cur)

    # Pick the main Toronto shoreline run (longest) and orient West -> East (x increasing)
    shore_raw = max(runs, key=len)
    if shore_raw[0][0] > shore_raw[-1][0]:
        shore_raw = list(reversed(shore_raw))
    # Simplify shoreline to ~28m tolerance (keeps Humber Bay, Harbourfront slips, Leslie Street Spit, Bluffs!)
    shore_pts = rdp_polyline(shore_raw, 28.0)

    # Clamp first and last shoreline endpoints cleanly to the West/East/South edges of our maquette box
    sx0, sz0 = shore_pts[0]
    sx1, sz1 = shore_pts[-1]
    west_anchor = (gx0, sz0) if abs(sx0 - gx0) < abs(sz0 - gz1) else (sx0, gz1)
    east_anchor = (gx1, sz1) if abs(sx1 - gx1) < abs(sz1 - gz1) else (sx1, gz1)
    shore_line = [west_anchor] + shore_pts + [east_anchor]

    # Build NON-OVERLAPPING Mainland polygon (y = 0.0) and Water polygon (y = -2.0)!
    # Mainland goes: west_anchor -> shore_pts -> east_anchor -> (gx1, gz0) -> (gx0, gz0)
    # Wait: if west_anchor is on South edge (sx0, gz1), add (gx0, gz1) before (gx0, gz0)
    land_poly = list(shore_line)
    if east_anchor[1] == gz1 and east_anchor[0] < gx1:
        land_poly.append((gx1, gz1))
    land_poly.append((gx1, gz0))
    land_poly.append((gx0, gz0))
    if west_anchor[1] == gz1 and west_anchor[0] > gx0:
        land_poly.append((gx0, gz1))

    # Water goes: west_anchor -> shore_pts -> east_anchor -> south-east corner -> south-west corner
    water_poly = list(shore_line)
    if east_anchor[0] == gx1:
        water_poly.append((gx1, gz1))
    if west_anchor[0] == gx0:
        water_poly.append((gx0, gz1))

    add_flat_polygon(ground, land_poly, Y_LAND, MAT_GROUND)
    add_flat_polygon(ground, water_poly, Y_WATER, MAT_WATER)

    # Vertical 2.0m quay wall along the entire mainland shoreline (drops cleanly from y=0.0 to y=-2.0)
    for i in range(len(shore_line) - 1):
        ax, az = shore_line[i]
        bx, bz = shore_line[i+1]
        ground.add_quad((ax, Y_WATER, az), (bx, Y_WATER, bz), (bx, Y_LAND, bz), (ax, Y_LAND, az), MAT_GROUND)

    # Toronto Islands & inner Lake Ontario islands inside our bbox (extruded from Y_WATER=-2.0 to Y_LAND=0.0)
    island_polys = []
    for chain in inner_chains:
        if len(chain) < 4 or chain[0] != chain[-1]:
            continue
        pts = [ll_to_xz(*cnodes[nid]) for nid in chain[:-1]]
        # Check if inside bbox
        xs = [p[0] for p in pts]
        zs = [p[1] for p in pts]
        if max(xs) < gx0 or min(xs) > gx1 or max(zs) < gz0 or min(zs) > gz1:
            continue
        simp = rdp_ring(pts, 12.0)
        if len(simp) >= 3 and abs(poly_signed_area_xz(simp)) > 1500.0:
            extrude_polygon(ground, simp, Y_WATER, Y_LAND, MAT_GROUND)
            island_polys.append(simp)

    # Maquette plinth outer skirt down to Y_PLINTH_BOT (-36.0m)
    ground.add_quad((gx0, Y_PLINTH_BOT, gz1), (gx1, Y_PLINTH_BOT, gz1), (gx1, Y_WATER, gz1), (gx0, Y_WATER, gz1), MAT_GROUND)
    ground.add_quad((gx1, Y_PLINTH_BOT, gz0), (gx0, Y_PLINTH_BOT, gz0), (gx0, Y_LAND, gz0), (gx1, Y_LAND, gz0), MAT_GROUND)
    ground.add_quad((gx1, Y_PLINTH_BOT, gz1), (gx1, Y_PLINTH_BOT, gz0), (gx1, Y_LAND, gz0), (gx1, Y_LAND, gz1), MAT_GROUND)
    ground.add_quad((gx0, Y_PLINTH_BOT, gz0), (gx0, Y_PLINTH_BOT, gz1), (gx0, Y_LAND, gz1), (gx0, Y_LAND, gz0), MAT_GROUND)

    # --- B. Parks (y = +0.5 m) ---
    with open(parks_path, "r") as f:
        pd = json.load(f)
    pnodes = {e["id"]: (e["lat"], e["lon"]) for e in pd["elements"] if e["type"] == "node"}
    park_polys = []
    for el in pd["elements"]:
        if el["type"] != "way" or el.get("tags", {}).get("leisure") != "park":
            continue
        nds = el.get("nodes", [])
        if len(nds) < 4 or nds[0] != nds[-1]:
            continue
        pts = [ll_to_xz(*pnodes[nid]) for nid in nds[:-1] if nid in pnodes]
        if len(pts) < 3:
            continue
        area = abs(poly_signed_area_xz(pts))
        cx = sum(p[0] for p in pts) / len(pts)
        cz = sum(p[1] for p in pts) / len(pts)
        in_core = (-3500 <= cx <= 3500 and -3000 <= cz <= 2800)
        min_area = 1500.0 if in_core else 12000.0
        if area < min_area:
            continue
        simp = rdp_ring(pts, 6.0 if in_core else 14.0)
        if len(simp) >= 3:
            add_flat_polygon(ground, simp, Y_PARK, MAT_PARK)
            park_polys.append(simp)

    # --- C. Major Highways, Arterials & GO/Heavy Rail (y = +1.0 m / +1.3 m) ---
    with open(roads_path, "r") as f:
        rd = json.load(f)
    rnodes = {e["id"]: (e["lat"], e["lon"]) for e in rd["elements"] if e["type"] == "node"}
    road_segs = []
    rail_segs = []
    for el in rd["elements"]:
        if el["type"] != "way":
            continue
        tags = el.get("tags", {})
        hw = tags.get("highway")
        rw = tags.get("railway")
        if not hw and rw != "rail":
            continue
        pts = []
        for nid in el.get("nodes", []):
            if nid in rnodes:
                x, z = ll_to_xz(*rnodes[nid])
                if gx0 <= x <= gx1 and gz0 <= z <= gz1:
                    pts.append((x, z))
        if len(pts) < 2:
            continue
        pts = rdp_polyline(pts, 12.0 if hw in ("motorway", "trunk") else 18.0)
        if len(pts) < 2:
            continue
        if hw:
            w_half = 11.5 if hw in ("motorway", "trunk") else 6.5
            add_ribbon(ground, [(x, Y_ROAD, z) for x, z in pts], w_half, MAT_ROAD)
            road_segs.append(pts)
        elif rw == "rail":
            add_ribbon(ground, [(x, Y_RAIL, z) for x, z in pts], 3.8, MAT_RAIL)
            rail_segs.append(pts)

    print(f"Ground baked: shoreline={len(shore_line)} pts, islands={len(island_polys)}, parks={len(park_polys)}, roads={len(road_segs)}, rails={len(rail_segs)}, ground verts={ground.count():,} ({ground.count()//3:,} tris)")
    return ground, shore_line, island_polys, park_polys, road_segs, rail_segs

# ---------------------------------------------------------------------------
# 4. BINARY WRITER & PURE-CPU VERIFICATION PLOT
# ---------------------------------------------------------------------------
def write_city_bin(path, solid, ground, tunnel, surface, tracks, stations):
    magic = 0x36585348  # "6XSH"
    version = 1
    hdr = struct.pack(
        "<8I",
        magic, version,
        solid.count(), ground.count(), tunnel.count(), surface.count(),
        len(tracks), len(stations)
    )
    chunks = [hdr, solid.to_bytes(), ground.to_bytes(), tunnel.to_bytes(), surface.to_bytes()]
    for rid, mode, pts_xyz, st_dists in tracks:
        chunks.append(struct.pack("<4I", rid, mode, len(pts_xyz), len(st_dists)))
        chunks.append(np.asarray(pts_xyz, dtype="<f4").reshape(-1).tobytes())
        if st_dists:
            chunks.append(np.asarray(st_dists, dtype="<f4").tobytes())
    for x, y, z, line_id in stations:
        chunks.append(struct.pack("<3fI", x, y, z, line_id))

    blob = b"".join(chunks)
    with open(path, "wb") as f:
        f.write(blob)
    print(f"Wrote {path}: {len(blob):,} bytes ({len(blob)/1024/1024:.2f} MB)")

def render_verification_plot(out_path, bldg_preview, shore_line, island_polys, park_polys, road_segs, rail_segs, tracks, stations):
    W, H = 1800, 1120
    img = Image.new("RGB", (W, H), (22, 26, 33))
    draw = ImageDraw.Draw(img)

    pad_l, pad_r, pad_t, pad_b = 40, 40, 56, 64
    plot_w = W - pad_l - pad_r
    plot_h = H - pad_t - pad_b
    span_x = X_MAX - X_MIN
    span_z = Z_MAX - Z_MIN
    scale = min(plot_w / span_x, plot_h / span_z)
    ox = pad_l + (plot_w - span_x * scale) * 0.5
    oy = pad_t + (plot_h - span_z * scale) * 0.5

    def to_px(x, z):
        return (ox + (x - X_MIN) * scale, oy + (z - Z_MIN) * scale)

    # Land background
    draw.rectangle([to_px(X_MIN, Z_MIN), to_px(X_MAX, Z_MAX)], fill=(38, 42, 48))

    # Lake Ontario water polygon
    wpoly = [to_px(x, z) for x, z in shore_line]
    if shore_line[-1][0] >= X_MAX:
        wpoly.append(to_px(X_MAX, Z_MAX))
    if shore_line[0][0] <= X_MIN:
        wpoly.append(to_px(X_MIN, Z_MAX))
    draw.polygon(wpoly, fill=(18, 48, 78))

    # Islands
    for pts in island_polys:
        draw.polygon([to_px(x, z) for x, z in pts], fill=(48, 54, 60), outline=(95, 110, 125))

    # Parks
    for pts in park_polys:
        draw.polygon([to_px(x, z) for x, z in pts], fill=(38, 72, 48))

    # Roads & Rail
    for seg in road_segs:
        draw.line([to_px(x, z) for x, z in seg], fill=(64, 68, 76), width=1)
    for seg in rail_segs:
        draw.line([to_px(x, z) for x, z in seg], fill=(92, 82, 74), width=1)

    # Buildings as density/height dots
    for cx, cz, h in bldg_preview:
        px, py = to_px(cx, cz)
        t = min(1.0, h / 180.0)
        c = (int(110 + 135*t), int(120 + 125*t), int(135 + 115*t))
        r = 2 if h >= 80 else 1
        draw.rectangle((px - r, py - r, px + r, py + r), fill=c)

    # TTC Tracks
    line_colors = {
        1: (248, 195, 0),
        2: (0, 170, 75),
        4: (185, 45, 125),
        5: (255, 115, 15),
        6: (170, 182, 196),
    }
    for rid, mode, pts_xyz, _ in tracks:
        col = line_colors.get(rid, (225, 48, 52))
        w = 4 if mode in (1, 2) else 2
        draw.line([to_px(x, z) for x, _, z in pts_xyz], fill=col, width=w)

    # Rapid transit stations
    for x, _, z, lid in stations:
        px, py = to_px(x, z)
        draw.ellipse((px-3, py-3, px+3, py+3), fill=(255, 255, 255), outline=(15, 20, 28))

    # CN Tower marker
    cnx, cny = to_px(*ll_to_xz(43.64257, -79.38706))
    draw.ellipse((cnx-6, cny-6, cnx+6, cny+6), fill=(255, 255, 255), outline=(255, 70, 70), width=2)

    draw.text((40, 16), f"6ixshift Full Toronto Bake Verification  |  {len(bldg_preview):,} buildings  |  {len(tracks)} TTC routes  |  {len(stations)} rapid transit stations", fill=(235, 240, 245))
    draw.text((40, H - 36), "L1 Yellow (-18m)  |  L2 Green (-24m)  |  L4 Purple (-20m)  |  L5 Orange (-16m / +1.6m)  |  L6 Silver (+1.6m)  |  Streetcars 501-512 Red (+1.6m)  |  Lake Ontario (-2m) & Toronto Islands (0m)", fill=(185, 195, 208))

    img.save(out_path)
    print(f"Saved verification plot: {out_path}")

def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    shp_path = "/tmp/6ixshift_data/3DMassingShapefile_2026_WGS84.shp"
    dbf_path = "/tmp/6ixshift_data/3DMassingShapefile_2026_WGS84.dbf"
    coast_path = "/tmp/6ixshift_data/osm_coast.json"
    roads_path = "/tmp/6ixshift_data/osm_roads_rail.json"
    parks_path = "/tmp/6ixshift_data/osm_parks.json"
    gtfs_zip = "/tmp/6ixshift_data/completegtfs.zip"

    # 1. Load GTFS first so building LOD knows all TTC corridors
    tunnel, surface, tracks, stations = load_gtfs_tracks(gtfs_zip)
    transit_cells, cell_m = build_transit_corridor_grid(tracks, cell_m=400.0, radius_cells=2)

    # 2. Load city-wide 3D massing with LOD
    solid, bldg_preview = load_buildings(shp_path, dbf_path, transit_cells, cell_m)

    # 3. Load Lake Ontario shoreline, Toronto Islands, parks, highways & rail
    ground, shore_line, island_polys, park_polys, road_segs, rail_segs = load_osm_ground(coast_path, roads_path, parks_path)

    # 4. Write binary & verification plot
    out_bin = os.path.join(root, "src", "city.bin")
    write_city_bin(out_bin, solid, ground, tunnel, surface, tracks, stations)

    out_png = os.path.join(root, "measurement", "city_map_full.png")
    os.makedirs(os.path.dirname(out_png), exist_ok=True)
    render_verification_plot(out_png, bldg_preview, shore_line, island_polys, park_polys, road_segs, rail_segs, tracks, stations)

if __name__ == "__main__":
    main()
