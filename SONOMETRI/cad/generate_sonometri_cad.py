#!/usr/bin/env python3
"""
SONOMETRI V1 — Deterministic 1:1 mm Binary STL Generator.

Generates 4 printable mechanical parts (scale: 1 unit = 1.0 mm) for the
gasketed-box + 3D-printed internal tray baseline architecture:
  1. sonometri_internal_tray.stl     (142 x 76 x 14 mm internal organizer tray)
  2. sonometri_mic0m_vent_cap.stl    (MIC-0M acoustic vent cap w/ membrane seat)
  3. sonometri_strain_relief_collar.stl (MIC-1M/10M internal cable strain relief)
  4. sonometri_mic_head_housing.stl  (Shared external head enclosure for 1m/10m)

All dimensions are PROVISIONAL until verified with caliper measurements of the
physical ESP32-S3 CAM PCB, baseboard, battery, and purchased gasketed box.
"""

from __future__ import annotations

import json
import math
import struct
from pathlib import Path
from typing import List, Tuple

Vec3 = Tuple[float, float, float]
Tri = Tuple[Vec3, Vec3, Vec3]


def cross(a: Vec3, b: Vec3) -> Vec3:
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def sub(a: Vec3, b: Vec3) -> Vec3:
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def normalize(v: Vec3) -> Vec3:
    mag = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if mag <= 1e-12:
        return (0.0, 0.0, 0.0)
    return (v[0] / mag, v[1] / mag, v[2] / mag)


def add_box(tris: List[Tri], x0: float, y0: float, z0: float, dx: float, dy: float, dz: float) -> None:
    x1, y1, z1 = x0 + dx, y0 + dy, z0 + dz
    p = [
        (x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0),  # bottom 0..3
        (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1),  # top 4..7
    ]
    faces = [
        (0, 2, 1), (0, 3, 2),  # -Z
        (4, 5, 6), (4, 6, 7),  # +Z
        (0, 1, 5), (0, 5, 4),  # -Y
        (2, 3, 7), (2, 7, 6),  # +Y
        (0, 4, 7), (0, 7, 3),  # -X
        (1, 2, 6), (1, 6, 5),  # +X
    ]
    for a, b, c in faces:
        tris.append((p[a], p[b], p[c]))


def add_annulus_ring(tris: List[Tri], cx: float, cy: float, z0: float, height: float,
                     r_in: float, r_out: float, segs: int = 48) -> None:
    z1 = z0 + height
    for i in range(segs):
        a0 = 2.0 * math.pi * i / segs
        a1 = 2.0 * math.pi * (i + 1) / segs
        c0, s0 = math.cos(a0), math.sin(a0)
        c1, s1 = math.cos(a1), math.sin(a1)

        o00 = (cx + r_out * c0, cy + r_out * s0, z0)
        o10 = (cx + r_out * c1, cy + r_out * s1, z0)
        o11 = (cx + r_out * c1, cy + r_out * s1, z1)
        o01 = (cx + r_out * c0, cy + r_out * s0, z1)

        i00 = (cx + r_in * c0, cy + r_in * s0, z0)
        i10 = (cx + r_in * c1, cy + r_in * s1, z0)
        i11 = (cx + r_in * c1, cy + r_in * s1, z1)
        i01 = (cx + r_in * c0, cy + r_in * s0, z1)

        # Outer wall
        tris.append((o00, o10, o11))
        tris.append((o00, o11, o01))
        # Inner wall (facing inward)
        tris.append((i00, i11, i10))
        tris.append((i00, i01, i11))
        # Top cap
        tris.append((i01, o01, o11))
        tris.append((i01, o11, i11))
        # Bottom cap
        tris.append((i00, o10, o00))
        tris.append((i00, i10, o10))


def write_binary_stl(path: Path, tris: List[Tri], label: str) -> dict:
    xs, ys, zs = [], [], []
    with path.open("wb") as f:
        header = f"SONOMETRI_V1_MM {label}".encode("ascii", errors="ignore")[:80].ljust(80, b"\x00")
        f.write(header)
        f.write(struct.pack("<I", len(tris)))
        for v0, v1, v2 in tris:
            n = normalize(cross(sub(v1, v0), sub(v2, v0)))
            f.write(struct.pack("<3f3f3f3fH", *n, *v0, *v1, *v2, 0))
            for v in (v0, v1, v2):
                xs.append(v[0]); ys.append(v[1]); zs.append(v[2])
    return {
        "file": path.name,
        "triangles": len(tris),
        "bytes": path.stat().st_size,
        "bbox_mm": {
            "x": round(max(xs) - min(xs), 2),
            "y": round(max(ys) - min(ys), 2),
            "z": round(max(zs) - min(zs), 2),
        },
    }


def build_internal_tray() -> List[Tri]:
    """142 x 76 x 14 mm internal mounting tray for gasketed box."""
    t: List[Tri] = []
    # Baseplate (2.4 mm thick)
    add_box(t, 0, 0, 0, 142.0, 76.0, 2.4)
    # Perimeter stiffening rim (2.4 mm wide, 6 mm high) with cable/SD relief openings
    add_box(t, 0, 0, 2.4, 142.0, 2.4, 6.0)           # Front wall
    add_box(t, 0, 73.6, 2.4, 142.0, 2.4, 6.0)        # Back wall
    add_box(t, 0, 2.4, 2.4, 2.4, 24.0, 6.0)          # Left lower
    add_box(t, 0, 50.0, 2.4, 2.4, 23.6, 6.0)         # Left upper (gap 26.4..50 for SD/USB access)
    add_box(t, 139.6, 2.4, 2.4, 2.4, 71.2, 6.0)      # Right wall

    # Divider wall between Battery zone (x=4..94) and ESP32-S3 CAM zone (x=96..138 -> wait: rotate PCB along Y)
    # Layout:
    #   Left zone  (x=4..96, y=4..50): Powerbank / Battery bay (92 x 46 mm)
    #   Top-left   (x=4..96, y=52..72): Cable routing + OLED 1.3" carrier (36 x 34 mm offset)
    #   Right zone (x=98..138, y=6..70): ESP32-S3 WROOM N16R8 CAM (64 x 40 mm bay, antenna facing +Y clear wall)
    add_box(t, 95.0, 2.4, 2.4, 2.4, 71.2, 11.6)      # Battery-to-ESP32 isolation divider
    add_box(t, 2.4, 50.5, 2.4, 92.6, 2.4, 9.0)       # Battery front retainer rail

    # 4 M3 standoffs for ESP32-S3 carrier / perfboard (hollow cylinders OD=7mm, ID=3.2mm, h=8mm)
    for sx, sy in [(103.0, 12.0), (133.0, 12.0), (103.0, 64.0), (133.0, 64.0)]:
        add_annulus_ring(t, sx, sy, 2.4, 8.0, r_in=1.6, r_out=3.5, segs=32)

    # 4 corner mounting ears to box floor bosses (OD=8mm, ID=3.4mm)
    for bx, by in [(8.0, 8.0), (134.0, 8.0), (8.0, 68.0), (134.0, 68.0)]:
        add_annulus_ring(t, bx, by, 2.4, 4.0, r_in=1.7, r_out=4.0, segs=24)

    # OLED 1.3" mounting bosses in upper-left bay
    for ox, oy in [(22.0, 56.0), (54.0, 56.0), (22.0, 70.0), (54.0, 70.0)]:
        add_annulus_ring(t, ox, oy, 2.4, 6.0, r_in=1.2, r_out=2.6, segs=24)

    return t


def build_mic0m_vent_cap() -> List[Tri]:
    """MIC-0M acoustic vent cap (OD 24 mm, 4 mm central acoustic bore, ePTFE membrane seat)."""
    t: List[Tri] = []
    # Outer mounting flange (z=0..3 mm, r_in=2.0 mm acoustic bore, r_out=12.0 mm)
    add_annulus_ring(t, 0.0, 0.0, 0.0, 3.0, r_in=2.0, r_out=12.0, segs=48)
    # Recessed ePTFE membrane retaining collar (z=3..6 mm, r_in=5.2 mm seat, r_out=10.0 mm)
    add_annulus_ring(t, 0.0, 0.0, 3.0, 3.0, r_in=5.2, r_out=10.0, segs=48)
    # Panel feed-through spigot for box wall (z=6..10 mm, r_in=2.0 mm, r_out=7.0 mm)
    add_annulus_ring(t, 0.0, 0.0, 6.0, 4.0, r_in=2.0, r_out=7.0, segs=48)
    return t


def build_strain_relief_collar() -> List[Tri]:
    """Internal cable strain-relief saddle for MIC-1M / MIC-10M STP cable (32 x 22 x 16 mm)."""
    t: List[Tri] = []
    # Base flange with 2 bolt ears
    add_box(t, 0.0, 0.0, 0.0, 32.0, 22.0, 3.5)
    # Twin cable saddle walls leaving 7.2 mm STP Cat6 channel in the center
    add_box(t, 5.0, 0.0, 3.5, 6.0, 22.0, 12.5)
    add_box(t, 21.0, 0.0, 3.5, 6.0, 22.0, 12.5)
    # Top bridge clamp bar
    add_box(t, 5.0, 4.0, 13.0, 22.0, 14.0, 3.0)
    # M3 mounting bosses at ends
    add_annulus_ring(t, 2.5, 11.0, 3.5, 3.0, r_in=1.6, r_out=2.5, segs=20)
    add_annulus_ring(t, 29.5, 11.0, 3.5, 3.0, r_in=1.6, r_out=2.5, segs=20)
    return t


def build_mic_head_housing() -> List[Tri]:
    """Shared external microphone head housing for MIC-1M & MIC-10M (46 x 26 x 20 mm)."""
    t: List[Tri] = []
    w, d, h, wall = 46.0, 26.0, 20.0, 2.4
    # Bottom plate
    add_box(t, 0, 0, 0, w, d, wall)
    # Side walls (Y=0 and Y=d-wall)
    add_box(t, 0, 0, wall, w, wall, h - wall)
    add_box(t, 0, d - wall, wall, w, wall, h - wall)
    # Front acoustic face (X=0) with central acoustic slot for INMP441 port
    add_box(t, 0, wall, wall, wall, 8.0, h - wall)
    add_box(t, 0, d - wall - 8.0, wall, wall, 8.0, h - wall)
    add_box(t, 0, wall + 8.0, wall, wall, d - 2 * wall - 16.0, 5.0)
    add_box(t, 0, wall + 8.0, 13.0, wall, d - 2 * wall - 16.0, h - 13.0)
    # Rear cable-gland bulkhead (X=w-wall) with PG9 opening (15.2 mm slot)
    add_box(t, w - wall, wall, wall, wall, 3.0, h - wall)
    add_box(t, w - wall, d - wall - 3.0, wall, wall, 3.0, h - wall)
    # Internal PCB rails for INMP441 + LVDS/LDO board
    add_box(t, wall, wall, wall, w - 2 * wall, 2.0, 3.0)
    add_box(t, wall, d - wall - 2.0, wall, w - 2 * wall, 2.0, 3.0)
    return t


def main() -> None:
    cad_dir = Path(__file__).resolve().parent
    parts = [
        ("sonometri_internal_tray.stl", build_internal_tray()),
        ("sonometri_mic0m_vent_cap.stl", build_mic0m_vent_cap()),
        ("sonometri_strain_relief_collar.stl", build_strain_relief_collar()),
        ("sonometri_mic_head_housing.stl", build_mic_head_housing()),
    ]
    manifest = {
        "unit": "mm (1:1)",
        "status": "PROVISIONAL (verify against physical PCB & gasketed box caliper measurements)",
        "parts": [],
    }
    for fname, tris in parts:
        info = write_binary_stl(cad_dir / fname, tris, fname)
        manifest["parts"].append(info)
        print(f"Generated {info['file']}: {info['triangles']} tris, {info['bytes']} B, bbox={info['bbox_mm']} mm")

    (cad_dir / "cad_manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
