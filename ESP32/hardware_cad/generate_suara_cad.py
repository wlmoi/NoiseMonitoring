#!/usr/bin/env python3
"""
SUARA ESP32-S3 WROOM N16R8 CAM — 3D CAD (.OBJ + .MTL) Generator
Generates watertight, manifold, millimeter-scale (1 unit = 1 mm) 3D-print-ready
casing parts + accurate nominal hardware models + full color-coded assembly.

Dimensions sourced from:
  - Hardware/Dimensi Komponen.xlsx (ESP32-S3: 63.5x28.0x14.0 mm, INMP441: Ø14.1 mm)
  - ESP32/docs/ACOUSTIC_MECHANICAL_DESIGN.md (low-diffraction isolated mic wand,
    unobstructed acoustic port, OV5640 front bezel, 1/4"-20 tripod boss)
"""

import math
import os
from collections import Counter
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFont


# =============================================================================
# 1. Exact Watertight Mesh Builder Primitives (Right-Handed, Outward Normals)
# =============================================================================

class Mesh:
    """Watertight indexed triangle mesh in millimeters."""

    def __init__(self, name: str, material: str = "casing_body"):
        self.name = name
        self.material = material
        self.verts = []   # list of (x, y, z)
        self.faces = []   # list of (i0, i1, i2) 0-based

    def add_vert(self, x, y, z):
        idx = len(self.verts)
        self.verts.append((float(x), float(y), float(z)))
        return idx

    def add_tri(self, i0, i1, i2):
        if i0 != i1 and i1 != i2 and i2 != i0:
            self.faces.append((i0, i1, i2))

    def add_quad(self, i0, i1, i2, i3):
        self.add_tri(i0, i1, i2)
        self.add_tri(i0, i2, i3)

    def merge(self, other: "Mesh", offset=(0.0, 0.0, 0.0)):
        base = len(self.verts)
        ox, oy, oz = offset
        for x, y, z in other.verts:
            self.verts.append((x + ox, y + oy, z + oz))
        for i0, i1, i2 in other.faces:
            self.faces.append((base + i0, base + i1, base + i2))

    def translate(self, dx, dy, dz):
        self.verts = [(x + dx, y + dy, z + dz) for x, y, z in self.verts]
        return self

    def rotate_x_deg(self, deg):
        rad = math.radians(deg)
        c, s = math.cos(rad), math.sin(rad)
        self.verts = [(x, y * c - z * s, y * s + z * c) for x, y, z in self.verts]
        return self

    def rotate_y_deg(self, deg):
        rad = math.radians(deg)
        c, s = math.cos(rad), math.sin(rad)
        self.verts = [(x * c + z * s, y, -x * s + z * c) for x, y, z in self.verts]
        return self

    def rotate_z_deg(self, deg):
        rad = math.radians(deg)
        c, s = math.cos(rad), math.sin(rad)
        self.verts = [(x * c - y * s, x * s + y * c, z) for x, y, z in self.verts]
        return self

    def bbox(self):
        arr = np.array(self.verts, dtype=np.float64)
        return arr.min(axis=0), arr.max(axis=0)

    def signed_volume_mm3(self):
        v = np.array(self.verts, dtype=np.float64)
        f = np.array(self.faces, dtype=np.int64)
        v0, v1, v2 = v[f[:, 0]], v[f[:, 1]], v[f[:, 2]]
        return float(np.sum(np.einsum("ij,ij->i", v0, np.cross(v1, v2))) / 6.0)

    def check_manifold(self, tol=1e-5):
        """Quantize vertex positions and verify every directed edge has exact twin."""
        qmap = {}
        remap = []
        for x, y, z in self.verts:
            key = (round(x / tol), round(y / tol), round(z / tol))
            if key not in qmap:
                qmap[key] = len(qmap)
            remap.append(qmap[key])

        dir_edges = Counter()
        undir_edges = Counter()
        degen = 0
        for a, b, c in self.faces:
            ra, rb, rc = remap[a], remap[b], remap[c]
            if ra == rb or rb == rc or rc == ra:
                degen += 1
                continue
            for u, w in ((ra, rb), (rb, rc), (rc, ra)):
                dir_edges[(u, w)] += 1
                undir_edges[(min(u, w), max(u, w))] += 1

        non_manifold = sum(1 for cnt in undir_edges.values() if cnt != 2)
        unmatched_dir = sum(1 for (u, w), cnt in dir_edges.items() if dir_edges[(w, u)] != cnt)
        vol = self.signed_volume_mm3()
        return {
            "verts": len(self.verts),
            "tris": len(self.faces),
            "degen": degen,
            "non_manifold_edges": non_manifold,
            "unmatched_directed": unmatched_dir,
            "volume_mm3": round(vol, 2),
            "watertight": (degen == 0 and non_manifold == 0 and unmatched_dir == 0 and vol > 0),
        }


def make_box(x0, y0, z0, x1, y1, z1, name="box", mat="casing_body") -> Mesh:
    m = Mesh(name, mat)
    v = [
        (x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0),
        (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1),
    ]
    for p in v:
        m.add_vert(*p)
    # Outward-facing quads
    m.add_quad(0, 3, 2, 1)  # -Z bottom
    m.add_quad(4, 5, 6, 7)  # +Z top
    m.add_quad(0, 1, 5, 4)  # -Y front
    m.add_quad(2, 3, 7, 6)  # +Y back
    m.add_quad(0, 4, 7, 3)  # -X left
    m.add_quad(1, 2, 6, 5)  # +X right
    return m


def make_cylinder(cx, cy, z0, z1, r, segs=48, name="cyl", mat="casing_body") -> Mesh:
    m = Mesh(name, mat)
    bot_c = m.add_vert(cx, cy, z0)
    top_c = m.add_vert(cx, cy, z1)
    bot_ring = []
    top_ring = []
    for i in range(segs):
        ang = 2.0 * math.pi * i / segs
        x = cx + r * math.cos(ang)
        y = cy + r * math.sin(ang)
        bot_ring.append(m.add_vert(x, y, z0))
        top_ring.append(m.add_vert(x, y, z1))
    for i in range(segs):
        j = (i + 1) % segs
        m.add_tri(bot_c, bot_ring[j], bot_ring[i])
        m.add_tri(top_c, top_ring[i], top_ring[j])
        m.add_quad(bot_ring[i], bot_ring[j], top_ring[j], top_ring[i])
    return m


def make_tube(cx, cy, z0, z1, r_in, r_out, segs=48, name="tube", mat="casing_body") -> Mesh:
    """Watertight hollow cylindrical tube (annular extrusion)."""
    m = Mesh(name, mat)
    bi, bo, ti, to = [], [], [], []
    for i in range(segs):
        ang = 2.0 * math.pi * i / segs
        ca, sa = math.cos(ang), math.sin(ang)
        bi.append(m.add_vert(cx + r_in * ca, cy + r_in * sa, z0))
        bo.append(m.add_vert(cx + r_out * ca, cy + r_out * sa, z0))
        ti.append(m.add_vert(cx + r_in * ca, cy + r_in * sa, z1))
        to.append(m.add_vert(cx + r_out * ca, cy + r_out * sa, z1))
    for i in range(segs):
        j = (i + 1) % segs
        # Outer wall (+radial)
        m.add_quad(bo[i], bo[j], to[j], to[i])
        # Inner wall (-radial)
        m.add_quad(bi[j], bi[i], ti[i], ti[j])
        # Bottom ring (-Z)
        m.add_quad(bo[j], bo[i], bi[i], bi[j])
        # Top ring (+Z)
        m.add_quad(to[i], to[j], ti[j], ti[i])
    return m


def make_rect_ring(ox0, oy0, ox1, oy1, ix0, iy0, ix1, iy1, z0, z1, name="ring", mat="casing_body") -> Mesh:
    """
    Watertight rectangular frame (hollow rectangular wall between outer and inner rect).
    Built cleanly from 4 non-overlapping wall slabs with shared boundary vertices
    so it is 100% 2-manifold as a single closed solid!
    """
    m = Mesh(name, mat)
    # 8 outer + 8 inner vertices at z0 and z1
    # Outer CCW: (ox0,oy0), (ox1,oy0), (ox1,oy1), (ox0,oy1)
    # Inner CCW: (ix0,iy0), (ix1,iy0), (ix1,iy1), (ix0,iy1)
    ob = [m.add_vert(ox0, oy0, z0), m.add_vert(ox1, oy0, z0), m.add_vert(ox1, oy1, z0), m.add_vert(ox0, oy1, z0)]
    ot = [m.add_vert(ox0, oy0, z1), m.add_vert(ox1, oy0, z1), m.add_vert(ox1, oy1, z1), m.add_vert(ox0, oy1, z1)]
    ib = [m.add_vert(ix0, iy0, z0), m.add_vert(ix1, iy0, z0), m.add_vert(ix1, iy1, z0), m.add_vert(ix0, iy1, z0)]
    it = [m.add_vert(ix0, iy0, z1), m.add_vert(ix1, iy0, z1), m.add_vert(ix1, iy1, z1), m.add_vert(ix0, iy1, z1)]

    for i in range(4):
        j = (i + 1) % 4
        # Outer wall
        m.add_quad(ob[i], ob[j], ot[j], ot[i])
        # Inner wall (facing inward)
        m.add_quad(ib[j], ib[i], it[i], it[j])
        # Bottom annulus (-Z)
        m.add_quad(ob[j], ob[i], ib[i], ib[j])
        # Top annulus (+Z)
        m.add_quad(ot[i], ot[j], it[j], it[i])
    return m


def make_grid_plate_with_cutouts(xs, ys, z0, z1, holes_fn, name="plate", mat="casing_body") -> Mesh:
    """
    Exact watertight rectilinear solid built on a 2D Cartesian grid (xs x ys).
    Any cell (ix, iy) where holes_fn(cx, cy) is True is omitted (cutout!).
    All internal faces between adjacent solid cells are skipped, producing a
    100% single-shell watertight 2-manifold mesh with arbitrary rectangular cutouts!
    """
    nx = len(xs) - 1
    ny = len(ys) - 1
    solid = [[False] * ny for _ in range(nx)]
    for ix in range(nx):
        cx = 0.5 * (xs[ix] + xs[ix + 1])
        for iy in range(ny):
            cy = 0.5 * (ys[iy] + ys[iy + 1])
            solid[ix][iy] = not holes_fn(cx, cy)

    m = Mesh(name, mat)
    # Vertex lookup grid: (ix, iy, iz) -> index (created lazily)
    vidx = {}

    def gv(ix, iy, iz):
        k = (ix, iy, iz)
        if k not in vidx:
            vidx[k] = m.add_vert(xs[ix], ys[iy], z0 if iz == 0 else z1)
        return vidx[k]

    for ix in range(nx):
        for iy in range(ny):
            if not solid[ix][iy]:
                continue
            # Bottom (-Z)
            m.add_quad(gv(ix, iy, 0), gv(ix, iy + 1, 0), gv(ix + 1, iy + 1, 0), gv(ix + 1, iy, 0))
            # Top (+Z)
            m.add_quad(gv(ix, iy, 1), gv(ix + 1, iy, 1), gv(ix + 1, iy + 1, 1), gv(ix, iy + 1, 1))
            # -X face
            if ix == 0 or not solid[ix - 1][iy]:
                m.add_quad(gv(ix, iy, 0), gv(ix, iy, 1), gv(ix, iy + 1, 1), gv(ix, iy + 1, 0))
            # +X face
            if ix == nx - 1 or not solid[ix + 1][iy]:
                m.add_quad(gv(ix + 1, iy, 0), gv(ix + 1, iy + 1, 0), gv(ix + 1, iy + 1, 1), gv(ix + 1, iy, 1))
            # -Y face
            if iy == 0 or not solid[ix][iy - 1]:
                m.add_quad(gv(ix, iy, 0), gv(ix + 1, iy, 0), gv(ix + 1, iy, 1), gv(ix, iy, 1))
            # +Y face
            if iy == ny - 1 or not solid[ix][iy + 1]:
                m.add_quad(gv(ix, iy + 1, 0), gv(ix, iy + 1, 1), gv(ix + 1, iy + 1, 1), gv(ix + 1, iy + 1, 0))
    return m


def make_voxel_3d_solid(xs, ys, zs, solid_fn, name="solid", mat="casing_body") -> Mesh:
    """
    Exact watertight 3D rectilinear CAD solid on non-uniform Cartesian grid (xs, ys, zs).
    Produces ONE single 100% 2-manifold watertight shell with zero internal faces,
    true side-wall ports (USB-C, MicroSD, Mic Cable Gland), true screw holes,
    internal standoffs, alignment lips, and vents!
    """
    nx, ny, nz = len(xs) - 1, len(ys) - 1, len(zs) - 1
    occ = np.zeros((nx, ny, nz), dtype=bool)
    for ix in range(nx):
        cx = 0.5 * (xs[ix] + xs[ix + 1])
        for iy in range(ny):
            cy = 0.5 * (ys[iy] + ys[iy + 1])
            for iz in range(nz):
                cz = 0.5 * (zs[iz] + zs[iz + 1])
                occ[ix, iy, iz] = bool(solid_fn(cx, cy, cz))

    m = Mesh(name, mat)
    vidx = {}

    def gv(ix, iy, iz):
        k = (ix, iy, iz)
        if k not in vidx:
            vidx[k] = m.add_vert(xs[ix], ys[iy], zs[iz])
        return vidx[k]

    for ix in range(nx):
        for iy in range(ny):
            for iz in range(nz):
                if not occ[ix, iy, iz]:
                    continue
                # -Z
                if iz == 0 or not occ[ix, iy, iz - 1]:
                    m.add_quad(gv(ix, iy, iz), gv(ix, iy + 1, iz), gv(ix + 1, iy + 1, iz), gv(ix + 1, iy, iz))
                # +Z
                if iz == nz - 1 or not occ[ix, iy, iz + 1]:
                    m.add_quad(gv(ix, iy, iz + 1), gv(ix + 1, iy, iz + 1), gv(ix + 1, iy + 1, iz + 1), gv(ix, iy + 1, iz + 1))
                # -X
                if ix == 0 or not occ[ix - 1, iy, iz]:
                    m.add_quad(gv(ix, iy, iz), gv(ix, iy, iz + 1), gv(ix, iy + 1, iz + 1), gv(ix, iy + 1, iz))
                # +X
                if ix == nx - 1 or not occ[ix + 1, iy, iz]:
                    m.add_quad(gv(ix + 1, iy, iz), gv(ix + 1, iy + 1, iz), gv(ix + 1, iy + 1, iz + 1), gv(ix + 1, iy, iz + 1))
                # -Y
                if iy == 0 or not occ[ix, iy - 1, iz]:
                    m.add_quad(gv(ix, iy, iz), gv(ix + 1, iy, iz), gv(ix + 1, iy, iz + 1), gv(ix, iy, iz + 1))
                # +Y
                if iy == ny - 1 or not occ[ix, iy + 1, iz]:
                    m.add_quad(gv(ix, iy + 1, iz), gv(ix, iy + 1, iz + 1), gv(ix + 1, iy + 1, iz + 1), gv(ix + 1, iy + 1, iz))
    return m


def make_revolved_shell(profile_rz, segs=64, name="revolved", mat="casing_mic") -> Mesh:
    """
    Watertight solid of revolution around Z axis.
    profile_rz: closed CCW list of (r, z) points in the (r >= 0, z) half-plane.
    """
    m = Mesh(name, mat)
    n = len(profile_rz)
    rings = []
    for r, z in profile_rz:
        if r <= 1e-6:
            idx = m.add_vert(0.0, 0.0, z)
            rings.append([idx] * segs)
        else:
            ring = []
            for k in range(segs):
                ang = 2.0 * math.pi * k / segs
                ring.append(m.add_vert(r * math.cos(ang), r * math.sin(ang), z))
            rings.append(ring)

    for i in range(n):
        j = (i + 1) % n
        r0, z0 = profile_rz[i]
        r1, z1 = profile_rz[j]
        if abs(r0 - r1) < 1e-6 and abs(z0 - z1) < 1e-6:
            continue
        for k in range(segs):
            kn = (k + 1) % segs
            a, b = rings[i][k], rings[i][kn]
            c, d = rings[j][kn], rings[j][k]
            if r0 <= 1e-6 and r1 > 1e-6:
                m.add_tri(a, c, d)
            elif r1 <= 1e-6 and r0 > 1e-6:
                m.add_tri(a, b, c)
            elif r0 > 1e-6 and r1 > 1e-6:
                m.add_quad(a, b, c, d)
    # Ensure outward orientation (positive volume)
    if m.signed_volume_mm3() < 0:
        m.faces = [(a, c, b) for (a, b, c) in m.faces]
    return m


def unique_sorted(vals, tol=1e-4):
    vals = sorted(float(v) for v in vals)
    out = [vals[0]]
    for v in vals[1:]:
        if v - out[-1] > tol:
            out.append(v)
    return out


# =============================================================================
# 2. SUARA Parametric Dimensions (All in Millimeters)
# =============================================================================
# Coordinate convention for Assembly:
#   X: Width  (centered at 0, Left = -X, Right = +X)
#   Y: Length (centered at 0, USB-C bottom = -Y, Mic Wand / Wi-Fi end = +Y)
#   Z: Height (Base bottom = Z=0, Top Lid top = Z=36.0 mm)

CASE_W = 54.0          # X: -27.0 .. +27.0 mm
CASE_L = 88.0          # Y: -44.0 .. +44.0 mm
WALL   = 2.6           # Outer wall thickness (6 perimeters @ 0.4mm nozzle)
FLOOR  = 2.6           # Base floor thickness
BASE_H = 24.0          # Base shell height (Z = 0 .. 24.0)
LIP_H  = 2.4           # Alignment step lip on base top
LID_H  = 12.0          # Top lid height (Z = 24.0 .. 36.0 in assembly)

# ESP32-S3 WROOM N16R8 CAM (from Dimensi Komponen.xlsx: 63.5 x 28.0 x 14.0 mm)
PCB_W  = 28.0          # X: -14.0 .. +14.0
PCB_L  = 63.5          # Y: -37.5 .. +26.0 (USB-C flush near -Y wall at -41.4)
PCB_T  = 1.6
PCB_Z0 = 7.6           # Rests on 5.0 mm tall standoffs above 2.6 mm floor (clear for bottom header pins!)
PCB_Y0 = -38.5         # USB-C end near -Y wall (-41.4 internal wall -> 2.9 mm space for USB-C overhang)
PCB_Y1 = PCB_Y0 + PCB_L  # +25.0

# 4 Corner M3 Fastener Boss Positions
BOSS_X = 21.5          # ±21.5 mm (well clear of PCB ±14.0 mm!)
BOSS_Y = 38.5          # ±38.5 mm (well clear of PCB Y)

# OV5640 Front Camera Aperture on Top Lid (centered X=0, Y=-10.0 mm over FPC zone)
CAM_CX = 0.0
CAM_CY = -10.0
CAM_APERTURE = 14.4    # Square optical bezel cutout (fits OV5640 8x8mm/12mm barrel cleanly)

# External Acoustic Mic Wand (mounted on +Y end wall at X=0, Y=+44.0, Z=13.5)
WAND_Z = 13.5          # Center height of mic wand axis on +Y wall
WAND_LEN = 76.0        # Extends 76 mm outward along +Y (reduces box diffraction; I2S wire <= 13 cm total!)
WAND_OD = 18.0         # Narrow cylindrical profile (<= 18 mm per ACOUSTIC_MECHANICAL_DESIGN.md)
MIC_DIA = 14.1         # Exact INMP441 circular breakout diameter from Dimensi Komponen.xlsx


# =============================================================================
# 3. Build 3D-Print-Ready Casing Part 1: Base Shell (Watertight 2-Manifold)
# =============================================================================

def build_casing_base() -> Mesh:
    hw, hl = CASE_W / 2.0, CASE_L / 2.0
    iw, il = hw - WALL, hl - WALL

    xs = unique_sorted([
        -hw, -iw, -(iw - 1.2), -BOSS_X - 3.6, -BOSS_X - 1.9, -BOSS_X + 1.9, -BOSS_X + 3.6,
        -15.2, -14.2, -13.0, -11.5, -6.5, -4.0, 0.0, 4.0, 6.5, 11.5, 13.0, 14.2, 15.2,
        BOSS_X - 3.6, BOSS_X - 1.9, BOSS_X + 1.9, BOSS_X + 3.6, (iw - 1.2), iw, hw
    ])
    ys = unique_sorted([
        -hl, -il, -BOSS_Y - 3.6, -BOSS_Y - 1.9, -BOSS_Y + 1.9, -BOSS_Y + 3.6,
        PCB_Y0 - 1.2, PCB_Y0, PCB_Y0 + 6.0,
        -14.0, -8.0, -4.0, 4.0, 8.0, 14.0,
        PCB_Y1 - 6.0, PCB_Y1, PCB_Y1 + 1.2,
        BOSS_Y - 3.6, BOSS_Y - 1.9, BOSS_Y + 1.9, BOSS_Y + 3.6, il, hl
    ])
    zs = unique_sorted([
        0.0, FLOOR, 6.0, PCB_Z0, PCB_Z0 + 2.0, 10.5, 11.5, 13.5, 16.5, 17.5,
        BASE_H - 7.0, BASE_H - LIP_H, BASE_H
    ])

    def is_solid(x, y, z):
        # 1. Outer perimeter walls (with tongue step at top Z >= BASE_H - LIP_H)
        in_outer = (abs(x) <= hw and abs(y) <= hl)
        if not in_outer:
            return False

        # Top alignment lip: outer half of wall removed at top LIP_H so lid drops cleanly over it
        in_lip_step = (z >= BASE_H - LIP_H) and (abs(x) > hw - WALL * 0.5 or abs(y) > hl - WALL * 0.5)
        if in_lip_step:
            return False

        on_wall = (abs(x) >= iw or abs(y) >= il)
        on_floor = (z <= FLOOR)

        # Cutouts on walls & floor:
        # (a) Dual USB-C cutout on -Y wall (X in [-13.0, +13.0], Z in [7.6, 16.5])
        if y <= -il and abs(x) <= 13.0 and (PCB_Z0 <= z <= 16.5):
            return False
        # (b) MicroSD slot on +X wall (Y in [-8.0, +8.0], Z in [10.5, 13.5])
        if x >= iw and (-8.0 <= y <= 8.0) and (10.5 <= z <= 13.5):
            return False
        # (c) Mic Wand I2S cable pass-through bore on +Y wall (X in [-4.0, +4.0], Z in [9.5..17.5] -> [10.5, 16.5])
        if y >= il and abs(x) <= 4.0 and (10.5 <= z <= 16.5):
            return False
        # (d) Mic Wand M3 mounting bolt holes on +Y wall (X in [-11.5,-6.5] or [6.5,11.5]? Wait -> 2 holes at X=±11.5..13.0? Use ±11.5..15.2)
        if y >= il and (11.5 <= abs(x) <= 14.2) and (11.5 <= z <= 16.5):
            return False
        # (e) Bottom 1/4"-20 UNC tripod heat-set insert pocket (X in [-4.0, 4.0], Y in [-4.0, 4.0], Z in [0, 6.0])
        if abs(x) <= 4.0 and abs(y) <= 4.0 and z <= 6.0:
            return False

        if on_wall or on_floor:
            return True

        # 2. Internal Tripod Reinforced Boss (X in [-6.5, 6.5], Y in [-6.5, 6.5], Z in [FLOOR, 7.6])
        if abs(x) <= 6.5 and abs(y) <= 6.5 and z <= PCB_Z0:
            if abs(x) <= 4.0 and abs(y) <= 4.0 and z <= 6.0:
                return False
            return True

        # 3. Four Internal PCB Standoffs + Side Retaining Rails for ESP32-S3 (63.5 x 28.0 mm)
        # Standoffs sit right under the 4 corners of the ESP32-S3 PCB (X=±11.5..14.2, Y at ends)
        near_pcb_x = (11.5 <= abs(x) <= 15.2)
        near_pcb_ends = (PCB_Y0 <= y <= PCB_Y0 + 6.0) or (PCB_Y1 - 6.0 <= y <= PCB_Y1)
        if near_pcb_x and near_pcb_ends:
            # Support shelf up to PCB_Z0; outer locator lip (14.2..15.2) rises +2 mm to stop X slip
            if z <= PCB_Z0:
                return True
            if abs(x) >= 14.2 and z <= PCB_Z0 + 2.0:
                return True

        # End-stop locator tabs at Y = PCB_Y0 - 1.2..PCB_Y0 and PCB_Y1..PCB_Y1 + 1.2
        if abs(x) <= 6.5 and ((PCB_Y0 - 1.2 <= y <= PCB_Y0) or (PCB_Y1 <= y <= PCB_Y1 + 1.2)):
            if z <= PCB_Z0 + 2.0:
                return True

        # 4. Four Corner M3 Screw Bosses (with Ø3.8mm heat-set insert pocket at top 7 mm)
        for bx in (-BOSS_X, BOSS_X):
            for by in (-BOSS_Y, BOSS_Y):
                if abs(x - bx) <= 3.6 and abs(y - by) <= 3.6 and z <= BASE_H - LIP_H:
                    if abs(x - bx) <= 1.9 and abs(y - by) <= 1.9 and z >= BASE_H - 7.0:
                        return False  # M3 brass heat-set insert bore (3.8 mm sq/dia equivalent)
                    return True

        return False

    return make_voxel_3d_solid(xs, ys, zs, is_solid, name="Casing_Base_Shell", mat="casing_base")


# =============================================================================
# 4. Build 3D-Print-Ready Casing Part 2: Top Lid (Watertight 2-Manifold)
# =============================================================================

def build_casing_lid_assembly() -> Mesh:
    """Built in assembly coordinates (Z = BASE_H - LIP_H .. BASE_H + LID_H)."""
    hw, hl = CASE_W / 2.0, CASE_L / 2.0
    iw, il = hw - WALL, hl - WALL
    z_bot = BASE_H - LIP_H         # 21.6 mm (overlaps base lip cleanly!)
    z_split = BASE_H               # 24.0 mm
    z_top = BASE_H + LID_H         # 36.0 mm
    z_roof_in = z_top - WALL       # 33.4 mm
    z_csink = z_top - 3.2          # 32.8 mm (M3 countersink)

    xs = unique_sorted([
        -hw, -(hw - WALL * 0.5) - 0.15, -iw,
        -BOSS_X - 3.6, -BOSS_X - 3.2, -BOSS_X - 1.7, -BOSS_X + 1.7, -BOSS_X + 3.2, -BOSS_X + 3.6,
        -12.0, -9.2, -7.2, -2.5, 2.5, 7.2, 9.2, 12.0,
        BOSS_X - 3.6, BOSS_X - 3.2, BOSS_X - 1.7, BOSS_X + 1.7, BOSS_X + 3.2, BOSS_X + 3.6,
        iw, (hw - WALL * 0.5) + 0.15, hw
    ])
    ys = unique_sorted([
        -hl, -(hl - WALL * 0.5) - 0.15, -il,
        -BOSS_Y - 3.6, -BOSS_Y - 3.2, -BOSS_Y - 1.7, -BOSS_Y + 1.7, -BOSS_Y + 3.2, -BOSS_Y + 3.6,
        -30.0, -27.5, -24.0, -21.5,
        CAM_CY - 9.2, CAM_CY - 7.2, CAM_CY + 7.2, CAM_CY + 9.2,
        6.0, 8.2, 11.2, 13.4, 16.4, 18.6, 21.6, 23.8,
        BOSS_Y - 3.6, BOSS_Y - 3.2, BOSS_Y - 1.7, BOSS_Y + 1.7, BOSS_Y + 3.2, BOSS_Y + 3.6,
        il, (hl - WALL * 0.5) + 0.15, hl
    ])
    zs = unique_sorted([z_bot, z_split, z_roof_in - 3.5, z_roof_in, z_csink, z_top])

    lip_x = hw - WALL * 0.5 + 0.15   # 0.15 mm print clearance over base tongue
    lip_y = hl - WALL * 0.5 + 0.15

    def is_solid(x, y, z):
        # 1. Top Roof Plate (Z in [z_roof_in, z_top])
        in_roof = (z >= z_roof_in)
        # 2. Side Skirt Walls
        if z < z_split:
            # Outer lip skirt descending over base step (Z in [z_bot, z_split])
            on_skirt = (abs(x) >= lip_x or abs(y) >= lip_y)
        else:
            on_skirt = (abs(x) >= iw or abs(y) >= il)

        # Cutouts in Top Roof:
        # (a) OV5640 Optical Window Aperture (14.4 x 14.4 mm centered at CAM_CX, CAM_CY)
        if abs(x - CAM_CX) <= 7.2 and abs(y - CAM_CY) <= 7.2:
            return False

        # (b) Thermal ventilation louvers above WROOM-1 (Y in [6.0..23.8], 4 clean slots)
        if in_roof and (abs(x) <= 12.0):
            for vy0, vy1 in ((6.0, 8.2), (11.2, 13.4), (16.4, 18.6), (21.6, 23.8)):
                if vy0 <= y <= vy1:
                    return False

        # (c) BOOT & RST pinhole access (Y in [-30.0..-27.5] and [-24.0..-21.5], X in [-9.2..-7.2] and [7.2..9.2])
        if in_roof and (-30.0 <= y <= -27.5) and (7.2 <= abs(x) <= 9.2):
            return False

        # (d) 4 Corner M3 Clearance Holes + Countersink Recesses
        for bx in (-BOSS_X, BOSS_X):
            for by in (-BOSS_Y, BOSS_Y):
                if abs(x - bx) <= 1.7 and abs(y - by) <= 1.7:
                    return False  # M3 through-hole (3.4 mm)
                if z >= z_csink and abs(x - bx) <= 3.2 and abs(y - by) <= 3.2:
                    return False  # M3 socket-head countersink (6.4 mm)

        if in_roof or on_skirt:
            return True

        # 3. Internal OV5640 Camera Lens Centering Collar (extends 3.5 mm down inside lid)
        if (z_roof_in - 3.5 <= z <= z_roof_in):
            if abs(x - CAM_CX) <= 9.2 and abs(y - CAM_CY) <= 9.2:
                return True

        # 4. Internal M3 Boss Stand-offs meeting the Base bosses cleanly at z_split
        for bx in (-BOSS_X, BOSS_X):
            for by in (-BOSS_Y, BOSS_Y):
                if z >= z_split and abs(x - bx) <= 3.6 and abs(y - by) <= 3.6:
                    return True

        return False

    return make_voxel_3d_solid(xs, ys, zs, is_solid, name="Casing_Top_Lid", mat="casing_lid")


# =============================================================================
# 5. Build 3D-Print-Ready Part 3: Acoustic Mic Wand + Acoustic Port Cap
# =============================================================================

def build_mic_wand_vertical() -> Mesh:
    """
    Slender cylindrical acoustic wand (Z = 0 .. WAND_LEN = 76 mm, upright for support-free printing!).
    - Z = 0..4.0 mm: Rectangular mounting flange (34 x 16 mm) with two M3 holes matching Base +Y wall
      plus hollow Ø8 mm central I2S wire conduit.
    - Z = 4.0..66.0 mm: Low-diffraction cylindrical boom (OD 18.0 mm, ID 8.0 mm wire conduit).
    - Z = 66.0..76.0 mm: Precision INMP441 circular PCB cup (OD 18.0 mm, ID 14.5 mm for Ø14.1 mm mic,
      sealing step at Z=66.0 mm + snap rim at top for Acoustic Cap).
    """
    # Built as a single watertight revolved shell for the circular boom + integrated flange collar
    # (Using a circular mounting flange OD 32 mm so the entire wand is ONE seamless 100% manifold solid!)
    r_flange = 15.5    # Fits cleanly on 24 mm tall +Y base wall (13.5 ± 11 mm -> clamp to 11.5 mm radius!)
    r_flange = 11.5    # Ø23.0 mm flange fits squarely inside the 24 mm wall height!
    r_boom   = WAND_OD / 2.0  # 9.0 mm (Ø18.0 mm low-diffraction boom)
    r_bore   = 4.0     # Ø8.0 mm internal I2S wire channel
    r_mic    = 7.25    # Ø14.5 mm internal pocket (0.2 mm radial clearance for Ø14.1 mm INMP441 PCB!)
    r_lip    = 8.1     # Stepped mating lip for acoustic cap

    profile = [
        (r_bore,   0.0),
        (r_flange, 0.0),
        (r_flange, 3.6),
        (r_boom,   6.0),     # 45-deg self-supporting chamfer (zero supports!)
        (r_boom,   72.0),
        (r_lip,    72.0),    # Step for acoustic front cap
        (r_lip,    76.0),
        (r_mic,    76.0),
        (r_mic,    66.0),    # INMP441 PCB rear seating shelf
        (r_bore,   63.0),    # 45-deg internal chamfer (zero supports!)
    ]
    return make_revolved_shell(profile, segs=64, name="Casing_Mic_Wand", mat="casing_mic")


def build_mic_cap_vertical() -> Mesh:
    """
    Front acoustic cap for INMP441 tip (Z = 0 .. 9.0 mm, flat front-face down on build plate!).
    - Unobstructed Ø6.0 mm chamfered front acoustic port aligned directly with INMP441 MEMS port.
    - Outer diameter Ø18.0 mm flush with mic wand so standard 60-90 mm foam windscreen slides right on.
    - Inner slip-fit recess Ø16.5 mm (0.15 mm clearance over wand's Ø16.2 mm mating lip).
    """
    r_port = 3.0      # Ø6.0 mm unobstructed acoustic port
    r_cham = 4.2      # Front acoustic chamfer (reduces edge diffraction)
    r_od   = WAND_OD / 2.0  # 9.0 mm (Ø18.0 mm)
    r_fit  = 8.25     # Ø16.5 mm slip-fit over wand's 16.2 mm lip

    profile = [
        (r_cham, 0.0),
        (r_od,   0.0),
        (r_od,   9.0),
        (r_fit,  9.0),
        (r_fit,  3.2),
        (r_port, 2.0),
        (r_port, 1.2),
    ]
    return make_revolved_shell(profile, segs=64, name="Casing_Mic_Cap", mat="casing_mic")


# =============================================================================
# 6. Build Nominal Hardware Models (in Assembly Coordinates, mm)
# =============================================================================

def build_hardware_meshes():
    parts = []

    # 1. ESP32-S3 WROOM N16R8 CAM PCB (63.5 x 28.0 x 1.6 mm)
    parts.append(make_box(
        -PCB_W / 2, PCB_Y0, PCB_Z0,
        PCB_W / 2, PCB_Y1, PCB_Z0 + PCB_T,
        name="HW_ESP32S3_PCB", mat="pcb_green"
    ))

    # 2. ESP32-S3-WROOM-1-N16R8 Metallic RF Shield (18.0 x 25.5 x 3.2 mm near +Y antenna end)
    parts.append(make_box(
        -9.0, PCB_Y1 - 26.0, PCB_Z0 + PCB_T,
        9.0, PCB_Y1 - 6.5, PCB_Z0 + PCB_T + 3.2,
        name="HW_WROOM1_N16R8_Shield", mat="metal_shield"
    ))
    # Wi-Fi PCB antenna keepout zone (18.0 x 6.5 x 0.8 mm at +Y end)
    parts.append(make_box(
        -9.0, PCB_Y1 - 6.5, PCB_Z0 + PCB_T,
        9.0, PCB_Y1, PCB_Z0 + PCB_T + 0.8,
        name="HW_WiFi_Antenna_Area", mat="pcb_black"
    ))

    # 3. Dual USB-C Receptacles (UART & OTG) at -Y end of PCB
    for ux in (-6.5, 6.5):
        parts.append(make_box(
            ux - 4.5, PCB_Y0 - 1.5, PCB_Z0 + PCB_T,
            ux + 4.5, PCB_Y0 + 6.0, PCB_Z0 + PCB_T + 3.4,
            name=f"HW_USBC_{'UART' if ux < 0 else 'OTG'}", mat="metal_shield"
        ))

    # 4. Dual 22-Pin Male Header Strips (2.54 mm pitch, left & right edges, pins downwards)
    for hx in (-12.7, 12.7):
        parts.append(make_box(
            hx - 1.25, PCB_Y0 + 4.0, PCB_Z0 - 4.8,
            hx + 1.25, PCB_Y1 - 3.0, PCB_Z0,
            name=f"HW_Header_{'L' if hx < 0 else 'R'}", mat="pcb_black"
        ))

    # 5. MicroSD Slot on PCB side
    parts.append(make_box(
        PCB_W / 2 - 12.0, -7.5, PCB_Z0 + PCB_T,
        PCB_W / 2 + 0.5, 7.5, PCB_Z0 + PCB_T + 2.0,
        name="HW_MicroSD_Slot", mat="metal_shield"
    ))

    # 6. OV5640 Camera Module (8.5x8.5 mm base + Ø11.5 mm lens barrel looking +Z through lid)
    cam_z0 = PCB_Z0 + PCB_T + 5.0
    parts.append(make_box(
        CAM_CX - 6.0, CAM_CY - 6.0, cam_z0,
        CAM_CX + 6.0, CAM_CY + 6.0, cam_z0 + 4.0,
        name="HW_OV5640_Sensor_Base", mat="pcb_black"
    ))
    parts.append(make_cylinder(
        CAM_CX, CAM_CY, cam_z0 + 4.0, cam_z0 + 16.5, 5.6, segs=36,
        name="HW_OV5640_Lens_Barrel", mat="lens_dark"
    ))
    parts.append(make_cylinder(
        CAM_CX, CAM_CY, cam_z0 + 16.5, cam_z0 + 17.5, 4.2, segs=36,
        name="HW_OV5640_Glass", mat="lens_glass"
    ))

    # 7. INMP441 Circular MEMS Microphone (Ø14.1 mm x 1.6 mm PCB + MEMS can) seated inside Mic Wand tip!
    # In assembly, Wand starts at Y = +CASE_L/2 (+44.0) pointing along +Y, centered at (X=0, Z=WAND_Z)
    # Mic sits at wand local Z = 66.0 .. 67.6 -> assembly Y = 44.0 + 66.0 = 110.0 mm!
    mic_pcb = make_cylinder(0.0, 0.0, 0.0, 1.6, MIC_DIA / 2.0, segs=40, name="HW_INMP441_PCB", mat="mic_purple")
    mic_pcb.rotate_x_deg(-90.0).translate(0.0, CASE_L / 2.0 + 66.2, WAND_Z)
    parts.append(mic_pcb)

    mic_can = make_box(-2.4, -1.9, 1.6, 2.4, 1.9, 2.8, name="HW_INMP441_MEMS_Can", mat="gold_mems")
    mic_can.rotate_x_deg(-90.0).translate(0.0, CASE_L / 2.0 + 66.2, WAND_Z)
    parts.append(mic_can)

    return parts


# =============================================================================
# 7. OBJ & MTL Export Helpers
# =============================================================================

MTL_CONTENT = """# SUARA ESP32-S3 Hardware & 3D-Print Casing Materials
newmtl casing_base
Kd 0.16 0.21 0.28
Ka 0.04 0.05 0.07
Ks 0.25 0.25 0.25
Ns 40.0

newmtl casing_lid
Kd 0.24 0.31 0.40
Ka 0.05 0.06 0.08
Ks 0.30 0.30 0.30
Ns 50.0

newmtl casing_mic
Kd 0.20 0.62 0.86
Ka 0.04 0.12 0.18
Ks 0.35 0.35 0.35
Ns 60.0

newmtl pcb_green
Kd 0.08 0.42 0.22
Ka 0.02 0.08 0.04
Ks 0.30 0.30 0.30
Ns 50.0

newmtl pcb_black
Kd 0.10 0.11 0.13
Ka 0.02 0.02 0.03
Ks 0.20 0.20 0.20
Ns 30.0

newmtl metal_shield
Kd 0.72 0.75 0.78
Ka 0.15 0.16 0.17
Ks 0.75 0.75 0.75
Ns 90.0

newmtl lens_dark
Kd 0.14 0.14 0.16
Ka 0.03 0.03 0.04
Ks 0.45 0.45 0.45
Ns 70.0

newmtl lens_glass
Kd 0.10 0.35 0.65
Ka 0.05 0.12 0.25
Ks 0.90 0.90 0.90
Ns 120.0

newmtl mic_purple
Kd 0.45 0.18 0.65
Ka 0.08 0.04 0.12
Ks 0.30 0.30 0.30
Ns 45.0

newmtl gold_mems
Kd 0.85 0.68 0.22
Ka 0.18 0.14 0.05
Ks 0.80 0.80 0.80
Ns 100.0
"""


def write_obj(path: Path, meshes, mtl_filename=None, header_note=""):
    with open(path, "w", encoding="utf-8") as f:
        f.write("# SUARA ESP32-S3 WROOM N16R8 CAM — 3D CAD Wavefront OBJ (Units: millimeters)\n")
        if header_note:
            f.write(f"# {header_note}\n")
        if mtl_filename:
            f.write(f"mtllib {mtl_filename}\n")
        v_offset = 1
        for m in meshes:
            f.write(f"\no {m.name}\n")
            f.write(f"g {m.name}\n")
            if mtl_filename:
                f.write(f"usemtl {m.material}\n")
            for x, y, z in m.verts:
                f.write(f"v {x:.4f} {y:.4f} {z:.4f}\n")
            for i0, i1, i2 in m.faces:
                f.write(f"f {v_offset + i0} {v_offset + i1} {v_offset + i2}\n")
            v_offset += len(m.verts)


# =============================================================================
# 8. Fast Software 3D CAD Preview Renderer (Pure NumPy + Pillow, ~0.5 s!)
# =============================================================================

MAT_RGB = {
    "casing_base":  np.array([62, 78, 102], dtype=np.float32),
    "casing_lid":   np.array([96, 120, 152], dtype=np.float32),
    "casing_mic":   np.array([56, 189, 248], dtype=np.float32),
    "pcb_green":    np.array([34, 158, 86], dtype=np.float32),
    "pcb_black":    np.array([45, 50, 60], dtype=np.float32),
    "metal_shield": np.array([196, 206, 218], dtype=np.float32),
    "lens_dark":    np.array([52, 56, 68], dtype=np.float32),
    "lens_glass":   np.array([58, 130, 246], dtype=np.float32),
    "mic_purple":   np.array([156, 76, 224], dtype=np.float32),
    "gold_mems":    np.array([235, 190, 62], dtype=np.float32),
}


def render_meshes_panel(meshes, width, height, azim_deg=38, elev_deg=26, bg=(17, 26, 38)):
    """Painter's-algorithm flat-shaded orthographic 3D CAD render (fast & razor-sharp)."""
    az = math.radians(azim_deg)
    el = math.radians(elev_deg)
    # Camera basis
    cz, sz = math.cos(az), math.sin(az)
    ce, se = math.cos(el), math.sin(el)
    # Rotate Z by az, then X by (90 - elev)
    Rz = np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]], dtype=np.float64)
    Rx = np.array([[1, 0, 0], [0, se, ce], [0, -ce, se]], dtype=np.float64)
    R = Rx @ Rz

    # Collect transformed triangles
    all_v0, all_v1, all_v2, all_col, all_depth = [], [], [], [], []
    light_dir = np.array([0.45, -0.55, 0.70], dtype=np.float64)
    light_dir /= np.linalg.norm(light_dir)

    all_pts = []
    for m in meshes:
        V = np.array(m.verts, dtype=np.float64)
        Vt = V @ R.T
        all_pts.append(Vt)
        F = np.array(m.faces, dtype=np.int64)
        p0, p1, p2 = Vt[F[:, 0]], Vt[F[:, 1]], Vt[F[:, 2]]
        n = np.cross(p1 - p0, p2 - p0)
        nlen = np.linalg.norm(n, axis=1, keepdims=True)
        valid = (nlen[:, 0] > 1e-9)
        p0, p1, p2, n = p0[valid], p1[valid], p2[valid], n[valid] / nlen[valid]
        # Back-face culling (view is along +Z -> keep triangles with n_z > 0)
        front = n[:, 2] > -0.02
        p0, p1, p2, n = p0[front], p1[front], p2[front], n[front]
        if len(p0) == 0:
            continue
        ndotl = np.clip(n @ light_dir, 0.0, 1.0)
        rim = np.clip(n[:, 2], 0.0, 1.0)
        shade = 0.28 + 0.54 * ndotl + 0.22 * rim
        base_rgb = MAT_RGB.get(m.material, np.array([150, 160, 170], dtype=np.float32))
        cols = np.clip(shade[:, None] * base_rgb[None, :], 0, 255).astype(np.uint8)
        depth = (p0[:, 2] + p1[:, 2] + p2[:, 2]) / 3.0
        all_v0.append(p0)
        all_v1.append(p1)
        all_v2.append(p2)
        all_col.append(cols)
        all_depth.append(depth)

    pts = np.vstack(all_pts)
    xmin, ymin = pts[:, 0].min(), pts[:, 1].min()
    xmax, ymax = pts[:, 0].max(), pts[:, 1].max()
    dx = max(xmax - xmin, 1.0)
    dy = max(ymax - ymin, 1.0)
    scale = min(0.84 * width / dx, 0.84 * height / dy)
    cx, cy = 0.5 * (xmin + xmax), 0.5 * (ymin + ymax)

    v0 = np.vstack(all_v0)
    v1 = np.vstack(all_v1)
    v2 = np.vstack(all_v2)
    cols = np.vstack(all_col)
    depth = np.concatenate(all_depth)

    order = np.argsort(depth)  # back-to-front
    im = Image.new("RGB", (width, height), bg)
    draw = ImageDraw.Draw(im)

    for idx in order:
        x0 = width * 0.5 + (v0[idx, 0] - cx) * scale
        y0 = height * 0.52 - (v0[idx, 1] - cy) * scale
        x1 = width * 0.5 + (v1[idx, 0] - cx) * scale
        y1 = height * 0.52 - (v1[idx, 1] - cy) * scale
        x2 = width * 0.5 + (v2[idx, 0] - cx) * scale
        y2 = height * 0.52 - (v2[idx, 1] - cy) * scale
        c = tuple(int(v) for v in cols[idx])
        draw.polygon([(x0, y0), (x1, y1), (x2, y2)], fill=c)
    return im


def load_font(size, bold=False):
    for p in (
        r"C:\Windows\Fonts\segoeuib.ttf" if bold else r"C:\Windows\Fonts\segoeui.ttf",
        r"C:\Windows\Fonts\arialbd.ttf" if bold else r"C:\Windows\Fonts\arial.ttf",
    ):
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


def main():
    out_dir = Path(r"d:\NoiseMonitoring\NoiseMonitoring\ESP32\hardware_cad")
    out_dir.mkdir(parents=True, exist_ok=True)
    art_dir = Path(r"C:\Users\William Anthony\.gemini\antigravity\brain\9c1ce130-89e9-4f84-81d1-e616f54deb4e")

    # 1. Build 3D-Print-Ready Casing Parts
    base_print = build_casing_base()

    lid_asm = build_casing_lid_assembly()
    # Print-ready lid: flipped 180 deg around X so flat top face sits on Z=0 (ZERO supports!)
    lid_print = build_casing_lid_assembly()
    lid_print.rotate_x_deg(180.0)
    bmin, _ = lid_print.bbox()
    lid_print.translate(0.0, 0.0, -bmin[2])

    wand_print = build_mic_wand_vertical()
    cap_print = build_mic_cap_vertical()
    # Position cap neatly beside wand on build plate (28 mm X offset, both Z_min = 0)
    cap_plate = build_mic_cap_vertical().translate(26.0, 0.0, 0.0)

    # Assembly-positioned Wand & Cap (pointing +Y from Base +Y wall at Z = WAND_Z)
    wand_asm = build_mic_wand_vertical().rotate_x_deg(-90.0).translate(0.0, CASE_L / 2.0, WAND_Z)
    cap_asm  = build_mic_cap_vertical().rotate_x_deg(90.0).translate(0.0, CASE_L / 2.0 + WAND_LEN + 3.2, WAND_Z)

    # 2. Build Nominal Hardware Models
    hw_parts = build_hardware_meshes()

    # 3. Validate Watertight 2-Manifold Topology on EVERY Printable Part
    print("=== MESH TOPOLOGY & WATERTIGHT VALIDATION ===")
    checks = {}
    for label, mesh in [
        ("01_Base_PrintReady", base_print),
        ("02_TopLid_PrintReady", lid_print),
        ("03a_MicWand_PrintReady", wand_print),
        ("03b_MicCap_PrintReady", cap_print),
    ]:
        info = mesh.check_manifold()
        bmin, bmax = mesh.bbox()
        dims = bmax - bmin
        checks[label] = (info, bmin, bmax)
        print(
            f"  {label:24s} | dims={dims[0]:.1f}x{dims[1]:.1f}x{dims[2]:.1f} mm | "
            f"Zmin={bmin[2]:.3f} | tris={info['tris']:5d} | vol={info['volume_mm3']:9.1f} mm3 | "
            f"non_man={info['non_manifold_edges']} | WATERTIGHT={info['watertight']}"
        )
        assert info["watertight"], f"{label} failed watertight check: {info}"
        assert abs(bmin[2]) < 1e-4, f"{label} not flat on Z=0: {bmin[2]}"

    # 4. Write MTL + All 5 OBJ Deliverables
    mtl_name = "SUARA_ESP32S3.mtl"
    (out_dir / mtl_name).write_text(MTL_CONTENT, encoding="utf-8")

    write_obj(
        out_dir / "SUARA_ESP32S3_Complete_Assembly.obj",
        [base_print, lid_asm, wand_asm, cap_asm] + hw_parts,
        mtl_filename=mtl_name,
        header_note="Complete SUARA ESP32-S3-N16R8-CAM + OV5640 + INMP441 Hardware & 3D-Print Casing Assembly"
    )
    write_obj(
        out_dir / "SUARA_Hardware_Only.obj",
        hw_parts,
        mtl_filename=mtl_name,
        header_note="Nominal Hardware Reference (ESP32-S3 63.5x28x14mm, OV5640, INMP441 Dia 14.1mm)"
    )
    write_obj(
        out_dir / "SUARA_Casing_01_Base_PrintReady.obj",
        [base_print],
        mtl_filename=mtl_name,
        header_note="3D-Print Ready Part 1: Base Shell (Z=0 flat, zero supports, 1/4-20 tripod boss, M3 inserts)"
    )
    write_obj(
        out_dir / "SUARA_Casing_02_TopLid_PrintReady.obj",
        [lid_print],
        mtl_filename=mtl_name,
        header_note="3D-Print Ready Part 2: Top Lid flipped face-down (Z=0 flat, zero supports, OV5640 bezel)"
    )
    write_obj(
        out_dir / "SUARA_Casing_03_MicWand_And_Cap_PrintReady.obj",
        [wand_print, cap_plate],
        mtl_filename=mtl_name,
        header_note="3D-Print Ready Part 3: Low-Diffraction INMP441 Acoustic Wand + Front Cap (Z=0 flat, zero supports)"
    )

    # 5. Render High-Resolution 4-Panel 3D CAD Preview Sheet
    W, H = 1920, 1220
    canvas = Image.new("RGB", (W, H), "#0B111A")
    d = ImageDraw.Draw(canvas)
    f_title = load_font(28, True)
    f_sub   = load_font(16, False)
    f_h2    = load_font(18, True)
    f_body  = load_font(14, False)

    d.text((36, 22), "SUARA ESP32-S3 WROOM N16R8 CAM — 3D CAD (.OBJ) HARDWARE & 3D-PRINT CASING", font=f_title, fill="#E2E8F0")
    d.text((36, 58), "100% Watertight 2-Manifold Meshes  •  Scale: 1 unit = 1 mm  •  Zero-Support Print Orientation  •  ESP32-S3 + OV5640 + Isolated INMP441 Wand", font=f_sub, fill="#94A3B8")

    # Exploded assembly copy for Panel 2
    lid_exp = build_casing_lid_assembly().translate(0.0, 0.0, 26.0)
    hw_exp = build_hardware_meshes()
    for p in hw_exp:
        if "INMP441" in p.name:
            p.translate(0.0, 22.0, 0.0)
        else:
            p.translate(0.0, 0.0, 10.0)
    wand_exp = build_mic_wand_vertical().rotate_x_deg(-90.0).translate(0.0, CASE_L / 2.0 + 14.0, WAND_Z)
    cap_exp  = build_mic_cap_vertical().rotate_x_deg(90.0).translate(0.0, CASE_L / 2.0 + WAND_LEN + 28.0, WAND_Z)

    # Build-plate layout (all 3 printable parts arranged flat on Z=0 bed)
    plate_base = build_casing_base().translate(-48.0, 0.0, 0.0)
    plate_lid  = build_casing_lid_assembly()
    plate_lid.rotate_x_deg(180.0)
    plate_lid.translate(18.0, 0.0, -plate_lid.bbox()[0][2])
    plate_wand = build_mic_wand_vertical().translate(66.0, -10.0, 0.0)
    plate_cap  = build_mic_cap_vertical().translate(66.0, 24.0, 0.0)

    panels = [
        ("1. COMPLETE ASSEMBLY (Casing + Hardware)",
         [base_print, lid_asm, wand_asm, cap_asm] + hw_parts, 38, 28, (36, 102)),
        ("2. EXPLODED VIEW (ESP32-S3, OV5640 & INMP441 Inside)",
         [base_print, lid_exp, wand_exp, cap_exp] + hw_exp, 42, 24, (972, 102)),
        ("3. HARDWARE ONLY (ESP32-S3 63.5x28mm + OV5640 + INMP441)",
         hw_parts, 35, 32, (36, 650)),
        ("4. 3D-PRINT BUILD PLATE (All 4 Solids Flat on Z=0, Zero Supports)",
         [plate_base, plate_lid, plate_wand, plate_cap], 30, 38, (972, 650)),
    ]

    pw, ph = 912, 520
    for title, meshes, az, el, (px, py) in panels:
        d.rounded_rectangle([px, py, px + pw, py + ph], radius=12, fill="#111A26", outline="#263548", width=2)
        ren = render_meshes_panel(meshes, pw - 16, ph - 52, azim_deg=az, elev_deg=el)
        canvas.paste(ren, (px + 8, py + 42))
        d.text((px + 16, py + 12), title, font=f_h2, fill="#38BDF8")

    # Footer spec bar
    d.text(
        (36, H - 34),
        "Print Specs: PETG/PLA | 0.20 mm layer | 3–4 walls | 20% gyroid infill | 0 supports | Fasteners: 4x M3x12 + 4x M3 inserts + 1x 1/4\"-20 tripod insert",
        font=f_body, fill="#4ADE80"
    )

    preview_repo = out_dir / "SUARA_ESP32S3_CAD_Preview.png"
    preview_art  = art_dir / "suara_esp32s3_cad_preview.png"
    canvas.save(preview_repo, "PNG")
    canvas.save(preview_art, "PNG")
    print(f"SAVED PREVIEW: {preview_repo}")
    print(f"SAVED ARTIFACT: {preview_art}")


if __name__ == "__main__":
    main()
