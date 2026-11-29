# Acoustic & Mechanical Design Guidelines

> **Ingress & Environmental Notice**: Prototype 3D-printed enclosures and consumer INMP441 breakouts are **`IEC 60529 NOT_VERIFIED`** and **`IEC 60068 NOT_VERIFIED`**. Do not deploy unprotected hardware in rain or condensing environments.

## 1. Acoustic Diffraction & Microphone Wand Geometry
In precision acoustics, placing a microphone flush against a flat rectangular enclosure box creates **pressure doubling ($+6\text{ dB}$) and comb-filtering reflections** above $\approx 1\text{–}2\text{ kHz}$ (where sound wavelength $\lambda = c/f$ approaches the box dimensions, e.g., $17\text{ cm}$ at $2\text{ kHz}$).

### Recommended Mechanical Layout
1. **Isolated Acoustic Wand / Boom**: Mount the INMP441 breakout at the tip of a slender, rigid, low-profile cylindrical boom or tapered mast extending **$\ge 10\text{–}15\text{ cm}$** away from the main ESP-0100 + battery chassis (while keeping I2S wires $\le 20\text{ cm}$ total).
2. **Minimum Front Surface Area**: Keep the mounting bracket around the INMP441 port as narrow as mechanically practical (ideally $\le 15\text{ mm}$ diameter cylindrical housing) to push edge-diffraction artifacts above the validated $8\text{ kHz}$ target band.
3. **Port Alignment & Sealing**:
   - The INMP441 is a **bottom-port** MEMS package mounted on a small PCB with a through-hole acoustic port.
   - Ensure the acoustic port is completely unobstructed (never blocked by tape, glue, or conformal coating!).
   - Seal the rear of the PCB tightly against the wand tube using a thin closed-cell silicone gasket so sound enters strictly through the front port (preventing rear-cavity acoustic short-circuiting or Helmholtz resonance).

## 2. Windscreen Selection
- Fit an open-cell reticulated acoustic polyurethane foam windscreen (**$60\text{–}90\text{ mm}$ diameter**) centered over the microphone tip for all outdoor measurements.
- Windscreens typically attenuate wind-induced low-frequency turbulence by $10\text{–}20\text{ dB}$ while altering high-frequency response ($> 4\text{ kHz}$) by $\pm 0.5\text{–}1.5\text{ dB}$.
- **Rule**: Always perform Mode C comparison calibration **with the exact field windscreen installed** (or characterize windscreen insertion loss separately in the GUM Type B budget).

## 3. Acoustic Calibrator Adapter Coupling (Mode B)
Because an IEC 60942 calibrator uses a $1/2\text{-inch}$ ($12.7\text{ mm}$) or $1\text{-inch}$ ($25.4\text{ mm}$) cylindrical coupler whereas the INMP441 is a flat PCB:
1. Machine or resin-print a **rigid, non-porous cylindrical adapter** ($12.7\text{ mm}$ OD to mate cleanly with the calibrator O-ring) with a smooth, short ($\le 5\text{ mm}$), flat-sealing silicone O-ring face that presses squarely over the INMP441 acoustic port without leaking.
2. Keep the internal coupling cavity volume as small as possible to minimize pressure-change errors relative to the calibrator's nominal reference volume.
3. Verify the adapter experimentally by comparing Mode B calibrator readings against a side-by-side Class 1 reference SLM in a diffuse/free-field test; record any systematic adapter offset and uncertainty in `CalibrationProfile`.

## 4. Camera (OV5640) & Thermal Separation
- **Thermal Isolation**: The OV5640 sensor and ESP32-S3 Wi-Fi PA generate significant localized heat. Keep the INMP441 separated on the external wand so thermal plumes and PCB heat do not drift the MEMS diaphragm tension.
- **Vibration Damping**: Mount the tripod interface securely and isolate any mechanical clicks or loose cables from slapping the microphone wand in wind.
- **Optical Window**: Position the OV5640 lens cleanly behind a clear optical glass/acrylic window (avoiding IR-blocking distortions or lens flare) aimed downward at $15^\circ\text{–}30^\circ$ toward the traffic ROI without intersecting the microphone wand.

## 5. Tripod Mounting
Standardize on a **$1/4\text{-inch}-20$ UNC** brass threaded tripod insert on the bottom of the chassis so the microphone can be positioned reproducibly at $1.2\text{–}1.5\text{ m}$ height per ISO 1996-2 / SNI 8427:2017 field protocols.
