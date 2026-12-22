#!/usr/bin/env python3
"""
Bake real downtown Toronto (Bathurst-Parliament x Bloor-Harbourfront) into 6ixshift/src/city.bin
and render a pure-CPU verification plot to 6ixshift/measurement/city_map.png.

Data sources:
- Toronto Open Data 3D Massing 2026 Shapefile (EPSG:3857)
- Toronto Open Data Merged GTFS (shapes.txt, routes.txt, trips.txt, stops.txt, stop_times.txt)
- OpenStreetMap Overpass export (Lake Ontario coastline, parks, major roads, rail corridor)
"""

import csv
import io
import json
import math
import os
import struct
import sys
import zipfile
from collections import defaultdict
import numpy as np
from PIL import Image, ImageDraw

# Downtown square footprint
LON_W, LON_E = -79.4035, -79.3625
LAT_S, LAT_N = 43.6340, 43.6740
LAT0, LON0 = 43.6525, -79.3830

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
        # a, b, c, d in CCW order when viewed from outside
        self.add_tri(a, b, c, mat_id)
        self.add_tri(a, c, d, mat_id)

    def add_box(self, cx, cy, cz, sx, sy, sz, mat_id):
        hx, hy, hz = sx*0.5, sy*0.5, sz*0.5
        x0, x1 = cx-hx, cx+hx
        y0, y1 = cy-hy, cy+hy
        z0, z1 = cz-hz, cz+hz
        # +Y top
        self.add_quad((x0,y1,z0),(x0,y1,z1),(x1,y1,z1),(x1,y1,z0), mat_id)
        # -Y bottom
        self.add_quad((x0,y0,z0),(x1,y0,z0),(x1,y0,z1),(x0,y0,z1), mat_id)
        # +Z front (south)
        self.add_quad((x0,y0,z1),(x1,y0,z1),(x1,y1,z1),(x0,y1,z1), mat_id)
        # -Z back (north)
        self.add_quad((x1,y0,z0),(x0,y0,z0),(x0,y1,z0),(x1,y1,z0), mat_id)
        # +X right (east)
        self.add_quad((x1,y0,z1),(x1,y0,z0),(x1,y1,z0),(x1,y1,z1), mat_id)
        # -X left (west)
        self.add_quad((x0,y0,z0),(x0,y0,z1),(x0,y1,z1),(x0,y1,z0), mat_id)

    def add_cylinder(self, cx, cz, y0, y1, r0, r1, segs, mat_id, cap_top=True):
        ring0 = []
        ring1 = []
        for i in range(segs):
            ang = 2.0 * math.pi * i / segs
            ca, sa = math.cos(ang), math.sin(ang)
            ring0.append((cx + r0*ca, y0, cz + r0*sa))
            ring1.append((cx + r1*ca, y1, cz + r1*sa))
        for i in range(segs):
            j = (i + 1) % segs
            # Outward normal: as ang increases in XZ, (cos, sin) goes CW from +Y, so ring0[i]->ring0[j] goes CW -> outward is (ring0[j]-ring0[i]) x (ring1[i]-ring0[i])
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
    # Positive => CCW in (x, z) standard math coords, which is CW when viewed from +Y
    # Negative => CW in (x, z), which is CCW when viewed from +Y (upward normal!)
    a = 0.0
    n = len(pts)
    for i in range(n):
        x0, z0 = pts[i]
        x1, z1 = pts[(i+1) % n]
        a += x0 * z1 - x1 * z0
    return 0.5 * a

def rdp_ring(pts, eps):
    # Remove duplicate closing vertex
    if len(pts) > 1 and abs(pts[0][0]-pts[-1][0]) < 1e-4 and abs(pts[0][1]-pts[-1][1]) < 1e-4:
        pts = pts[:-1]
    if len(pts) <= 4:
        return pts
    # Split ring at two farthest points
    p0 = pts[0]
    far_i = max(range(1, len(pts)), key=lambda i: (pts[i][0]-p0[0])**2 + (pts[i][1]-p0[1])**2)
    def rdp(seg):
        if len(seg) <= 2:
            return seg
        ax, az = seg[0]
        bx, bz = seg[-1]
        dx, dz = bx - ax, bz - az
        l2 = dx*dx + dz*dz
        best_d2 = -1.0
        best_i = 0
        for i in range(1, len(seg)-1):
            px, pz = seg[i]
            if l2 < 1e-9:
                d2 = (px-ax)**2 + (pz-az)**2
            else:
                t = max(0.0, min(1.0, ((px-ax)*dx + (pz-az)*dz) / l2))
                qx, qz = ax + t*dx, az + t*dz
                d2 = (px-qx)**2 + (pz-qz)**2
            if d2 > best_d2:
                best_d2 = d2
                best_i = i
        if best_d2 > eps*eps:
            left = rdp(seg[:best_i+1])
            right = rdp(seg[best_i:])
            return left[:-1] + right
        return [seg[0], seg[-1]]
    a = rdp(pts[:far_i+1])
    b = rdp(pts[far_i:] + [pts[0]])
    out = a[:-1] + b[:-1]
    # Remove near-duplicate consecutive vertices
    clean = []
    for p in out:
        if not clean or (p[0]-clean[-1][0])**2 + (p[1]-clean[-1][1])**2 > 0.25:
            clean.append(p)
    if len(clean) > 1 and (clean[0][0]-clean[-1][0])**2 + (clean[0][1]-clean[-1][1])**2 <= 0.25:
        clean.pop()
    return clean

def point_in_tri_2d(p, a, b, c):
    # Works regardless of winding
    def sign(p1, p2, p3):
        return (p1[0]-p3[0])*(p2[1]-p3[1]) - (p2[0]-p3[0])*(p1[1]-p3[1])
    d1 = sign(p, a, b)
    d2 = sign(p, b, c)
    d3 = sign(p, c, a)
    has_neg = (d1 < -1e-9) or (d2 < -1e-9) or (d3 < -1e-9)
    has_pos = (d1 > 1e-9) or (d2 > 1e-9) or (d3 > 1e-9)
    return not (has_neg and has_pos)

def ear_clip_xz(pts):
    """Triangulate simple polygon in XZ. Assumes CCW when viewed from +Y (signed_area < 0)."""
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
            # For CCW viewed from +Y (signed_area < 0), convex ear has cross_y = (b.z-a.z)*(c.x-a.x) - (b.x-a.x)*(c.z-a.z) > 0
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
            # Fallback fan from remaining vertices
            for k in range(1, len(idx)-1):
                tris.append((idx[0], idx[k], idx[k+1]))
            return tris
    if len(idx) == 3:
        tris.append((idx[0], idx[1], idx[2]))
    return tris

def extrude_polygon(mb, pts, y0, y1, mat_id):
    if len(pts) < 3 or y1 <= y0 + 0.1:
        return False
    # Ensure CCW when viewed from +Y => signed_area < 0
    if poly_signed_area_xz(pts) > 0:
        pts = list(reversed(pts))
    # Roof
    tris = ear_clip_xz(pts)
    for i0, i1, i2 in tris:
        a = (pts[i0][0], y1, pts[i0][1])
        b = (pts[i1][0], y1, pts[i1][1])
        c = (pts[i2][0], y1, pts[i2][1])
        mb.add_tri(a, b, c, mat_id, force_up=True)
    # Walls: since pts is CCW from +Y, going i -> i+1 goes CCW around roof.
    # For outward wall normal, quad is (p_i, y0) -> (p_j, y0) -> (p_j, y1) -> (p_i, y1)
    # Check: let p_i=(0,0), p_j=(0,1) (going +Z, west wall of square [0..1]x[0..1] which is CCW from +Y: (0,0)->(0,1)->(1,1)->(1,0)).
    # u = (0,0,1), v = (0,1,0) => u x v = (-1, 0, 0) = -X (OUTWARD!). Exact!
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
        # Left normal in XZ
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
    # Base plinth
    mb.add_cylinder(cx, cz, 0.0, 22.0, 28.0, 22.0, 6, MAT_LANDMARK)
    # Main tapered concrete shaft with 3-fin feel (hexagonal taper)
    mb.add_cylinder(cx, cz, 22.0, 335.0, 17.0, 7.5, 6, MAT_LANDMARK)
    # Lower Skypod collar
    mb.add_cylinder(cx, cz, 335.0, 344.0, 7.5, 22.0, 12, MAT_LANDMARK)
    # Main observation deck (glass ring)
    mb.add_cylinder(cx, cz, 344.0, 358.0, 22.0, 22.0, 12, MAT_GLASS)
    # Upper Skypod cap
    mb.add_cylinder(cx, cz, 358.0, 372.0, 22.0, 7.0, 12, MAT_LANDMARK)
    # Upper shaft to Space Deck
    mb.add_cylinder(cx, cz, 372.0, 442.0, 6.2, 4.8, 8, MAT_LANDMARK)
    # Space Deck pod
    mb.add_cylinder(cx, cz, 442.0, 454.0, 8.5, 8.5, 10, MAT_GLASS)
    # Antenna spire to 553 m
    mb.add_cylinder(cx, cz, 454.0, 553.0, 3.2, 0.4, 6, MAT_LANDMARK)

def build_rogers_dome(mb):
    cx, cz = ll_to_xz(43.64144, -79.38935)
    # Stadium drum + low-poly stepped dome
    mb.add_cylinder(cx, cz, 0.0, 42.0, 108.0, 108.0, 16, MAT_CONCRETE)
    mb.add_cylinder(cx, cz, 42.0, 68.0, 106.0, 78.0, 16, MAT_LANDMARK)
    mb.add_cylinder(cx, cz, 68.0, 86.0, 78.0, 28.0, 16, MAT_LANDMARK)

def load_buildings(shp_path, dbf_path):
    mx_min, my_min = ll_to_merc(LAT_S, LON_W)
    mx_max, my_max = ll_to_merc(LAT_N, LON_E)

    cn_x, cn_z = ll_to_xz(43.64257, -79.38706)
    rc_x, rc_z = ll_to_xz(43.64144, -79.38935)

    # Read DBF header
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

    # Pass 1: find the largest-area footprint record for each unique buildingid inside downtown
    best_by_bid = {} # bid -> (area, height, shp_body_offset, rbytes)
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

            dbf.seek(hlen + rec_idx * rlen)
            drec = dbf.read(rlen)
            try:
                height = float(drec[h_off:h_off+h_len].strip() or "0")
                area = float(drec[a_off:a_off+a_len].strip() or "0")
                bid = int(drec[id_off:id_off+id_len].strip() or "0")
            except ValueError:
                rec_idx += 1
                continue

            if height >= 4.0 and area >= 45.0:
                prev = best_by_bid.get(bid)
                if prev is None or area > prev[0]:
                    best_h = max(height, prev[1]) if prev is not None else height
                    best_by_bid[bid] = (area, best_h, body_pos, rbytes - 36)
                elif height > prev[1]:
                    best_by_bid[bid] = (prev[0], height, prev[2], prev[3])
            rec_idx += 1

    solid = MeshBuilder()
    bldg_preview = []
    count = 0
    skipped_small = 0

    # Pass 2: read only the winning footprint per buildingid and extrude
    with open(shp_path, "rb") as shp:
        for bid, (area, height, body_pos, blen) in best_by_bid.items():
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

            eps = 3.0 if area > 400.0 else 2.2
            simp = rdp_ring(ring, eps)
            if len(simp) > 12:
                simp = rdp_ring(simp, 4.5)
            if len(simp) < 3:
                continue

            if height >= 260.0:
                mat = MAT_LANDMARK if (bid % 3 == 0) else MAT_GLASS
            elif height >= 65.0:
                mat = MAT_GLASS if (bid % 5 != 0) else MAT_CONCRETE
            elif height >= 28.0:
                mat = MAT_CONCRETE if (bid % 3 != 0) else MAT_GLASS
            else:
                mat = MAT_BRICK if (bid % 2 == 0) else MAT_CONCRETE

            if extrude_polygon(solid, simp, 0.0, height, mat):
                count += 1
                bldg_preview.append((simp, height, mat))

    dbf.close()
    # Add iconic landmarks
    build_cn_tower(solid)
    build_rogers_dome(solid)
    print(f"Buildings baked: {count} (skipped small: {skipped_small}), solid verts: {solid.count()} ({solid.count()//3} tris)")
    return solid, bldg_preview

def load_osm_ground(osm_path):
    with open(osm_path, "r") as f:
        data = json.load(f)
    nodes = {}
    ways = {}
    rels = []
    for el in data["elements"]:
        t = el["type"]
        if t == "node":
            nodes[el["id"]] = (el["lat"], el["lon"])
        elif t == "way":
            ways[el["id"]] = el
        elif t == "relation":
            rels.append(el)

    ground = MeshBuilder()

    # 1. Base urban ground slab + Lake Ontario water plane
    # Find real coastline ways to draw water cleanly south of harbourfront
    # Note: Toronto harbourfront runs roughly east-west around lat 43.638-43.641 with slips.
    # Base ground slab covers the whole square at y = 0.0, water sits at y = -0.35 in a cutout or y = +0.08 south of shoreline!
    # Even cleaner: render ground slab at y = 0.0 across the square, and render Lake Ontario water polygon south of the real coastline at y = +0.05 (with subtle quay edge)!
    coast_ways = [w for w in ways.values() if w.get("tags", {}).get("natural") == "coastline"]
    coast_pts = []
    for w in coast_ways:
        pts = []
        for nid in w.get("nodes", []):
            if nid in nodes:
                lat, lon = nodes[nid]
                if LON_W - 0.01 <= lon <= LON_E + 0.01 and LAT_S - 0.006 <= lat <= LAT_N:
                    pts.append(ll_to_xz(lat, lon))
        if len(pts) >= 2:
            coast_pts.append(pts)

    # Full base ground slab (with subtle thickness so X-ray and edges look like a physical maquette!)
    pad = 120.0
    gx0, gx1 = X_MIN - pad, X_MAX + pad
    gz0, gz1 = Z_MIN - pad, Z_MAX + pad
    # Top surface of ground
    ground.add_quad((gx0, 0.0, gz0), (gx0, 0.0, gz1), (gx1, 0.0, gz1), (gx1, 0.0, gz0), MAT_GROUND)
    # Maquette plinth skirt (down to y = -34 m so subway tunnels sit inside the diorama block!)
    skirt_y = -34.0
    ground.add_quad((gx0, skirt_y, gz1), (gx1, skirt_y, gz1), (gx1, 0.0, gz1), (gx0, 0.0, gz1), MAT_GROUND)
    ground.add_quad((gx1, skirt_y, gz0), (gx0, skirt_y, gz0), (gx0, 0.0, gz0), (gx1, 0.0, gz0), MAT_GROUND)
    ground.add_quad((gx1, skirt_y, gz1), (gx1, skirt_y, gz0), (gx1, 0.0, gz0), (gx1, 0.0, gz1), MAT_GROUND)
    ground.add_quad((gx0, skirt_y, gz0), (gx0, skirt_y, gz1), (gx0, 0.0, gz1), (gx0, 0.0, gz0), MAT_GROUND)

    # Accurate Toronto Inner Harbour quay shoreline (WGS84 lat/lon from Bathurst Quay to Parliament Slip)
    harbour_ll = [
        (43.6352, -79.4060), # West of Bathurst Quay
        (43.6355, -79.4005), # Bathurst Quay
        (43.6368, -79.3965), # Little Norway / Ireland Park
        (43.6373, -79.3925), # Spadina Quay
        (43.6380, -79.3878), # Rees St Slip
        (43.6386, -79.3822), # Harbourfront Centre
        (43.6396, -79.3788), # York Quay
        (43.6403, -79.3755), # Jack Layton Ferry Terminal
        (43.6416, -79.3728), # Yonge St Slip
        (43.6426, -79.3695), # Jarvis / Sugar Beach
        (43.6442, -79.3652), # Sherbourne Common
        (43.6458, -79.3605), # Parliament Slip
    ]
    shore_poly = [ll_to_xz(lat, lon) for lat, lon in harbour_ll]
    water_poly = [(gx0, gz1), (gx0, shore_poly[0][1])] + shore_poly + [(gx1, shore_poly[-1][1]), (gx1, gz1)]
    add_flat_polygon(ground, water_poly, 0.08, MAT_WATER)

    # 2. Parks
    park_count = 0
    park_polys = []
    for w in ways.values():
        if w.get("tags", {}).get("leisure") == "park":
            nds = w.get("nodes", [])
            if len(nds) >= 4 and nds[0] == nds[-1]:
                pts = [ll_to_xz(*nodes[nid]) for nid in nds[:-1] if nid in nodes]
                pts = rdp_ring(pts, 3.0)
                if len(pts) >= 3 and abs(poly_signed_area_xz(pts)) > 800.0:
                    add_flat_polygon(ground, pts, 0.14, MAT_PARK)
                    park_polys.append(pts)
                    park_count += 1

    # 3. Major roads & rail corridor
    road_segs = []
    rail_segs = []
    for w in ways.values():
        tags = w.get("tags", {})
        hw = tags.get("highway")
        rw = tags.get("railway")
        if not hw and rw != "rail":
            continue
        pts = []
        for nid in w.get("nodes", []):
            if nid in nodes:
                x, z = ll_to_xz(*nodes[nid])
                if X_MIN - 80 <= x <= X_MAX + 80 and Z_MIN - 80 <= z <= Z_MAX + 80:
                    pts.append((x, z))
        if len(pts) < 2:
            continue
        if hw:
            w_half = 9.0 if hw in ("motorway", "trunk") else (6.5 if hw == "primary" else 4.8)
            y_r = 0.22 if hw != "motorway" else 0.30
            add_ribbon(ground, [(x, y_r, z) for x, z in pts], w_half, MAT_ROAD)
            road_segs.append(pts)
        elif rw == "rail":
            add_ribbon(ground, [(x, 0.28, z) for x, z in pts], 3.2, MAT_RAIL)
            rail_segs.append(pts)

    print(f"Ground baked: parks={park_count}, road ways={len(road_segs)}, rail ways={len(rail_segs)}, ground verts={ground.count()} ({ground.count()//3} tris)")
    return ground, shore_poly, park_polys, road_segs

def clip_polyline(pts_xz, margin=30.0):
    """Return list of contiguous clipped segments inside downtown square."""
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

def simplify_polyline(pts, min_step=12.0):
    if len(pts) <= 2:
        return pts
    out = [pts[0]]
    for p in pts[1:-1]:
        if (p[0]-out[-1][0])**2 + (p[1]-out[-1][1])**2 >= min_step*min_step:
            out.append(p)
    out.append(pts[-1])
    return out

def load_gtfs_tracks(gtfs_zip):
    target_routes = {"1", "2", "501", "504", "505", "506", "509", "510", "511"}
    route_shapes = defaultdict(lambda: defaultdict(int)) # route_id -> shape_id -> trip count
    route_sample_trip = {} # (route_id, shape_id) -> trip_id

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

        # Pick top 1-2 most frequent shapes per route (usually direction 0; for streetcars pick the main downtown trunk)
        chosen_shapes = {}
        wanted_shape_ids = set()
        for rid in sorted(target_routes, key=int):
            # Sort shapes by count descending, check top 4 later after loading shapes to pick longest inside downtown
            top_sids = [sid for sid, _ in sorted(route_shapes[rid].items(), key=lambda kv: -kv[1])[:6]]
            chosen_shapes[rid] = top_sids
            wanted_shape_ids.update(top_sids)

        # Load shapes.txt for wanted shapes
        shape_pts = defaultdict(list)
        with z.open("shapes.txt") as f:
            reader = csv.DictReader(io.TextIOWrapper(f, encoding="utf-8-sig"))
            for row in reader:
                sid = row["shape_id"].strip()
                if sid in wanted_shape_ids:
                    lat = float(row["shape_pt_lat"])
                    lon = float(row["shape_pt_lon"])
                    seq = int(row["shape_pt_sequence"])
                    shape_pts[sid].append((seq, ll_to_xz(lat, lon)))

        for sid in shape_pts:
            shape_pts[sid].sort(key=lambda t: t[0])
            shape_pts[sid] = [p for _, p in shape_pts[sid]]

        # Load stops.txt for subway stations (location_type == 1 or platform stops)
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

        # Pick best shape per route (longest clipped segment in downtown)
        best_shape_for_route = {}
        wanted_trips = set()
        for rid, sids in chosen_shapes.items():
            best_seg = []
            best_sid = None
            best_len = 0.0
            for sid in sids:
                segs = clip_polyline(shape_pts.get(sid, []))
                for seg in segs:
                    l = sum(math.hypot(seg[i+1][0]-seg[i][0], seg[i+1][1]-seg[i][1]) for i in range(len(seg)-1))
                    if l > best_len:
                        best_len = l
                        best_seg = seg
                        best_sid = sid
            if best_seg:
                best_shape_for_route[rid] = (best_sid, simplify_polyline(best_seg, 14.0))
                wanted_trips.add(route_sample_trip[(rid, best_sid)])

        # Get stops along the chosen trips from stop_times.txt
        trip_stops = defaultdict(list)
        with z.open("stop_times.txt") as f:
            reader = csv.DictReader(io.TextIOWrapper(f, encoding="utf-8-sig"))
            for row in reader:
                tid = row["trip_id"].strip()
                if tid in wanted_trips:
                    trip_stops[tid].append((int(row["stop_sequence"]), row["stop_id"].strip()))

    tunnel_mb = MeshBuilder()
    surface_mb = MeshBuilder()
    tracks_out = []   # (route_id_int, mode, pts_xyz, station_dists)
    stations_out = [] # (x, y, z, line_id)
    seen_stations = set()

    for rid in sorted(best_shape_for_route.keys(), key=int):
        sid, seg_xz = best_shape_for_route[rid]
        rid_int = int(rid)
        is_subway = rid in ("1", "2")
        y = -18.0 if rid == "1" else (-24.0 if rid == "2" else 0.55)
        mat = MAT_LINE1 if rid == "1" else (MAT_LINE2 if rid == "2" else MAT_STREETCAR)
        pts_xyz = [(x, y, z) for (x, z) in seg_xz]

        # Build track mesh
        if is_subway:
            add_ribbon(tunnel_mb, pts_xyz, 5.5, mat, thickness=2.2)
        else:
            add_ribbon(surface_mb, pts_xyz, 2.2, mat, thickness=0.0)

        # Compute cumulative distances along track
        cum = [0.0]
        for i in range(len(seg_xz) - 1):
            cum.append(cum[-1] + math.hypot(seg_xz[i+1][0]-seg_xz[i][0], seg_xz[i+1][1]-seg_xz[i][1]))

        # Project stops for this trip onto the track
        tid = route_sample_trip[(rid, sid)]
        st_list = sorted(trip_stops.get(tid, []), key=lambda t: t[0])
        st_dists = []
        for _, stop_id in st_list:
            if stop_id not in stops_by_id:
                continue
            sname, lat, lon, parent = stops_by_id[stop_id]
            sx, sz = ll_to_xz(lat, lon)
            if not (X_MIN <= sx <= X_MAX and Z_MIN <= sz <= Z_MAX):
                continue
            # Find nearest vertex on polyline
            best_i = min(range(len(seg_xz)), key=lambda i: (seg_xz[i][0]-sx)**2 + (seg_xz[i][1]-sz)**2)
            d2 = (seg_xz[best_i][0]-sx)**2 + (seg_xz[best_i][1]-sz)**2
            if d2 < 90.0**2:
                st_dists.append(cum[best_i])
                if is_subway:
                    key = (rid_int, parent or sname.split(" - ")[0])
                    if key not in seen_stations:
                        seen_stations.add(key)
                        px, pz = seg_xz[best_i]
                        stations_out.append((px, y, pz, rid_int))
                        # Underground station platform box
                        tunnel_mb.add_box(px, y + 2.5, pz, 28.0, 7.0, 28.0, MAT_STATION)

        st_dists = sorted(set(round(d, 1) for d in st_dists))
        tracks_out.append((rid_int, 1 if is_subway else 0, pts_xyz, st_dists))
        print(f"Track route {rid:>3} ({'subway' if is_subway else 'streetcar'}): {len(pts_xyz)} pts, {cum[-1]:.0f} m, {len(st_dists)} stops")

    print(f"Subway stations baked: {len(stations_out)}, tunnel verts: {tunnel_mb.count()}, surface track verts: {surface_mb.count()}")
    return tunnel_mb, surface_mb, tracks_out, stations_out

def write_city_bin(path, solid, ground, tunnel, surface, tracks, stations):
    magic = 0x36585348 # "6XSH"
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
        arr = np.asarray(pts_xyz, dtype="<f4").reshape(-1)
        chunks.append(arr.tobytes())
        if st_dists:
            chunks.append(np.asarray(st_dists, dtype="<f4").tobytes())
    for x, y, z, line_id in stations:
        chunks.append(struct.pack("<3fI", x, y, z, line_id))

    blob = b"".join(chunks)
    with open(path, "wb") as f:
        f.write(blob)
    print(f"Wrote {path}: {len(blob):,} bytes ({len(blob)/1024/1024:.2f} MB)")

def render_verification_plot(out_path, bldg_preview, shore_poly, park_polys, road_segs, tracks, stations):
    W, H = 1600, 920
    img = Image.new("RGB", (W, H), (18, 22, 28))
    draw = ImageDraw.Draw(img)

    # Left panel: Top-down map (780 x 840)
    def to_top(x, z):
        u = (x - X_MIN) / (X_MAX - X_MIN)
        v = (z - Z_MIN) / (Z_MAX - Z_MIN)
        return (40 + u * 700, 40 + v * 840)

    # Water
    if shore_poly:
        wpoly = [to_top(X_MIN, Z_MAX), to_top(X_MIN, shore_poly[0][1])] + [to_top(x, z) for x, z in shore_poly] + [to_top(X_MAX, shore_poly[-1][1]), to_top(X_MAX, Z_MAX)]
        draw.polygon(wpoly, fill=(24, 52, 82))

    # Parks
    for pts in park_polys:
        draw.polygon([to_top(x, z) for x, z in pts], fill=(42, 74, 52))

    # Roads
    for seg in road_segs:
        draw.line([to_top(x, z) for x, z in seg], fill=(45, 50, 58), width=1)

    # Buildings colored by height
    for pts, h, mat in bldg_preview:
        t = min(1.0, h / 220.0)
        c = (int(90 + 150*t), int(100 + 130*t), int(115 + 135*t))
        draw.polygon([to_top(x, z) for x, z in pts], fill=c)

    # CN Tower & Rogers Centre markers
    cnx, cnz = to_top(*ll_to_xz(43.64257, -79.38706))
    draw.ellipse((cnx-6, cnz-6, cnx+6, cnz+6), fill=(255, 255, 255), outline=(255, 80, 80), width=2)

    # Tracks
    for rid, mode, pts_xyz, _ in tracks:
        col = (245, 210, 40) if rid == 1 else ((40, 200, 100) if rid == 2 else (235, 65, 70))
        w = 3 if mode == 1 else 2
        draw.line([to_top(x, z) for x, _, z in pts_xyz], fill=col, width=w)
    for x, _, z, lid in stations:
        px, py = to_top(x, z)
        draw.rectangle((px-4, py-4, px+4, py+4), fill=(255, 255, 255), outline=(20, 20, 20))

    # Right panel: Oblique 3D isometric preview from South-West looking North-East
    def to_iso(x, y, z):
        # Rotate 32 deg around Y, pitch 30 deg
        ang = math.radians(-32.0)
        ca, sa = math.cos(ang), math.sin(ang)
        rx = x * ca - z * sa
        rz = x * sa + z * ca
        sx = 1190 + rx * 0.165
        sy = 540 + rz * 0.088 - y * 0.34
        return (sx, sy)

    # Ground frame
    corners = [(X_MIN,0,Z_MIN),(X_MAX,0,Z_MIN),(X_MAX,0,Z_MAX),(X_MIN,0,Z_MAX)]
    draw.polygon([to_iso(*c) for c in corners], fill=(28, 33, 40), outline=(70, 80, 95))

    # Sort buildings back-to-front by rotated depth
    ang = math.radians(-32.0)
    ca, sa = math.cos(ang), math.sin(ang)
    def b_depth(item):
        pts, h, _ = item
        cx = sum(p[0] for p in pts)/len(pts)
        cz = sum(p[1] for p in pts)/len(pts)
        return cx * sa + cz * ca

    for pts, h, mat in sorted(bldg_preview, key=b_depth):
        t = min(1.0, h / 220.0)
        top_c = (int(110 + 135*t), int(125 + 120*t), int(145 + 105*t))
        side_c = (int(65 + 75*t), int(75 + 70*t), int(90 + 65*t))
        base_2d = [to_iso(x, 0.0, z) for x, z in pts]
        top_2d = [to_iso(x, h, z) for x, z in pts]
        # Draw simple vertical edges + roof
        for i in range(len(pts)):
            j = (i + 1) % len(pts)
            draw.polygon([base_2d[i], base_2d[j], top_2d[j], top_2d[i]], fill=side_c)
        draw.polygon(top_2d, fill=top_c)

    # CN Tower in iso
    cn_wx, cn_wz = ll_to_xz(43.64257, -79.38706)
    p_base = to_iso(cn_wx, 0, cn_wz)
    p_pod = to_iso(cn_wx, 350, cn_wz)
    p_top = to_iso(cn_wx, 553, cn_wz)
    draw.line([p_base, p_top], fill=(255, 255, 255), width=3)
    draw.ellipse((p_pod[0]-6, p_pod[1]-3, p_pod[0]+6, p_pod[1]+3), fill=(255, 255, 255))

    # Underground tracks in iso (drawn on top as x-ray overlay)
    for rid, mode, pts_xyz, _ in tracks:
        if mode == 1:
            col = (245, 210, 40) if rid == 1 else (40, 210, 110)
            draw.line([to_iso(x, y, z) for x, y, z in pts_xyz], fill=col, width=2)

    draw.text((40, 12), "6ixshift — Downtown Toronto Bake Verification (Left: Top-Down | Right: Oblique Skyline + X-Ray Tunnels)", fill=(230, 235, 240))
    draw.text((40, 892), "Yellow: Line 1 (-18m)   Green: Line 2 (-24m)   Red: Streetcars (501/504/505/506/509/510/511)   White dot: CN Tower (553m)", fill=(180, 190, 200))

    img.save(out_path)
    print(f"Saved verification plot: {out_path}")

def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    shp_path = "/tmp/6ixshift_data/3DMassingShapefile_2026_WGS84.shp"
    dbf_path = "/tmp/6ixshift_data/3DMassingShapefile_2026_WGS84.dbf"
    osm_path = "/tmp/6ixshift_data/osm.json"
    gtfs_zip = "/tmp/6ixshift_data/completegtfs.zip"

    solid, bldg_preview = load_buildings(shp_path, dbf_path)
    ground, shore_poly, park_polys, road_segs = load_osm_ground(osm_path)
    tunnel, surface, tracks, stations = load_gtfs_tracks(gtfs_zip)

    out_bin = os.path.join(root, "src", "city.bin")
    write_city_bin(out_bin, solid, ground, tunnel, surface, tracks, stations)

    out_png = os.path.join(root, "measurement", "city_map.png")
    os.makedirs(os.path.dirname(out_png), exist_ok=True)
    render_verification_plot(out_png, bldg_preview, shore_poly, park_polys, road_segs, tracks, stations)

if __name__ == "__main__":
    main()
