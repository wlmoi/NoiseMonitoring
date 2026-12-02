# SUARA ESP32-S3 Hardware & 3D-Print-Ready Casing (`.OBJ`)

All `.obj` meshes are exported in **millimeters (1 unit = 1 mm)**, verified **100% watertight 2-manifold (`non_manifold_edges = 0`, positive outward volume)**, and pre-oriented flat on `Z = 0` for **support-free FDM/SLA 3D printing**.

## Included Files

| File | Purpose | Dimensions (mm) | Triangles | Watertight | Print Orientation |
|---|---|---|---:|:---:|---|
| [`SUARA_ESP32S3_Complete_Assembly.obj`](SUARA_ESP32S3_Complete_Assembly.obj) | Full color-coded assembly (Hardware + Casing, with [`SUARA_ESP32S3.mtl`](SUARA_ESP32S3.mtl)) | `54.0 × 167.2 × 36.0` | 15,280+ | Reference | Inspection (Blender / FreeCAD / Fusion) |
| [`SUARA_Hardware_Only.obj`](SUARA_Hardware_Only.obj) | Nominal hardware models (ESP32-S3 `63.5×28×14 mm`, OV5640, INMP441 `Ø14.1 mm`) | `28.0 × 150.0 × 29.0` | — | Reference | Clearance check |
| [`SUARA_Casing_01_Base_PrintReady.obj`](SUARA_Casing_01_Base_PrintReady.obj) | **3D-Print Part 1:** Base housing (PCB standoffs, Dual USB-C cutout, MicroSD slot, 4× M3 insert bosses, `1/4"-20` tripod boss) | `54.0 × 88.0 × 24.0` | 7,076 | **YES** | Flat on `Z = 0` (0 supports) |
| [`SUARA_Casing_02_TopLid_PrintReady.obj`](SUARA_Casing_02_TopLid_PrintReady.obj) | **3D-Print Part 2:** Top lid (OV5640 recessed optical bezel, thermal louvers, BOOT/RST pinholes, 4× M3 countersinks, alignment lip) | `54.0 × 88.0 × 14.4` | 5,608 | **YES** | Flipped face-down on `Z = 0` (0 supports) |
| [`SUARA_Casing_03_MicWand_And_Cap_PrintReady.obj`](SUARA_Casing_03_MicWand_And_Cap_PrintReady.obj) | **3D-Print Part 3:** Low-diffraction `Ø18 mm` isolated INMP441 acoustic wand (`76 mm` standoff, `Ø14.5 mm` PCB cup) + chamfered `Ø6 mm` acoustic port cap | Wand `23×23×76` + Cap `18×18×9` | 1,280 + 896 | **YES** | Upright on `Z = 0` (45° chamfers, 0 supports) |

## Recommended 3D-Printing Settings (Cura / PrusaSlicer / Bambu Studio)

- **Material:** PETG or ASA (recommended for outdoor/thermal stability) or PLA+ (indoor bench)
- **Nozzle / Layer Height:** `0.4 mm` nozzle / `0.20 mm` layer height (`0.16 mm` optional for Mic Wand & Cap)
- **Perimeters / Walls:** `3–4 walls` (`≥ 1.6 mm` wall shell)
- **Infill:** `20% Gyroid`
- **Supports:** **None required** (all parts pre-oriented flat on `Z = 0` with self-supporting bridges/45° chamfers)
- **Brim:** Optional `4 mm` outer brim on `SUARA_Casing_03_MicWand_And_Cap_PrintReady.obj` for bed adhesion on the `76 mm` tall wand.

## Fastener & Mechanical BOM

- `4×` M3 × 12 mm socket-head cap screws (lid to base)
- `4×` M3 × 5 mm brass heat-set inserts (`OD 4.2–4.5 mm`, press into base corner bosses)
- `1×` `1/4"-20 UNC` brass heat-set tripod insert (optional, press into bottom base boss)
- `1×` Thin closed-cell foam/silicone ring behind the INMP441 PCB inside the wand tip (prevents rear-cavity acoustic leakage per `ESP32/docs/ACOUSTIC_MECHANICAL_DESIGN.md`)
- `1×` `60–90 mm` reticulated polyurethane acoustic windscreen (slides directly onto the `Ø18 mm` wand tip for outdoor use)

## Regeneration

```powershell
python ESP32\hardware_cad\generate_suara_cad.py
```
