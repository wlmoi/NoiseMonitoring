#!/usr/bin/env python3
"""
SUARA-AVNet-Tiny V7 — Single-Model Audio-Visual TinyML Graph, INT8 TFLite Exporter,
and Embedded Preprocessing Parity Verifier.

Specification (SUARA V7 Master Engineering Prompt, Sections 5-15):
  - Single Keras computational graph -> Single INT8 TFLite FlatBuffer
  - Fixed-shape INT8 inputs:
      1) image_in     : [1, 96, 96, 1]   (grayscale)
      2) audio_in     : [1, 24, 129, 1]  (24 STFT frames x 129 grouped freq bins, 48 kHz, N_fft=2048, hop=512)
      3) visual_valid : [1, 1]           (explicit camera validity soft-prior gate)
  - Multi-task outputs:
      1) vehicle_heatmap : [1, 12, 12, 5]   (bg + motorcycle, car, truck, heavy_vehicle)
      2) acoustic_logits : [1, 6]           (motorcycle, car, truck, heavy_vehicle, background, unknown_residual)
      3) spectral_masks  : [1, 24, 129, 6]  (mixture-consistent softmax masks across 6 sources)
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import numpy as np


VEHICLE_CLASSES = ("motorcycle", "car", "truck", "heavy_vehicle")
ACOUSTIC_SOURCES = (
    "motorcycle",
    "car",
    "truck",
    "heavy_vehicle",
    "background",
    "unknown_residual",
)

SAMPLE_RATE_HZ = 48000
FFT_SIZE = 2048
HOP_SIZE = 512
NUM_FFT_BINS = FFT_SIZE // 2 + 1  # 1025
NUM_FREQ_GROUPS = 129
AUDIO_CONTEXT_FRAMES = 24
AUDIO_NEW_FRAMES_PER_CALL = 6
IMG_H = 96
IMG_W = 96


def group_fft_1025_to_129(mag_1025: np.ndarray) -> np.ndarray:
    """
    Deterministic frequency grouping (Section 13):
      - Bins 0..63 preserved individually (64 groups, 0..1476.6 Hz @ 23.44 Hz/bin)
      - Bins 64..1023 grouped into 64 groups of 15 consecutive bins (mean magnitude)
      - Bin 1024 preserved individually (1 group, 24000 Hz Nyquist)
    Accepts shape (..., 1025) and returns shape (..., 129).
    """
    if mag_1025.shape[-1] != NUM_FFT_BINS:
        raise ValueError(f"Expected last dim {NUM_FFT_BINS}, got {mag_1025.shape[-1]}")
    low = mag_1025[..., :64]
    mid = mag_1025[..., 64:1024].reshape(*mag_1025.shape[:-1], 64, 15).mean(axis=-1)
    nyq = mag_1025[..., 1024:1025]
    return np.concatenate([low, mid, nyq], axis=-1)


def expand_mask_129_to_1025(mask_129: np.ndarray) -> np.ndarray:
    """
    Expand grouped spectral mask (..., 129, K) back to full STFT bins (..., 1025, K)
    preserving mixture consistency sum_k M_k(t, f) == 1.
    """
    if mask_129.shape[-2] != NUM_FREQ_GROUPS:
        raise ValueError(f"Expected freq dim {NUM_FREQ_GROUPS}, got {mask_129.shape[-2]}")
    low = mask_129[..., :64, :]
    mid = np.repeat(mask_129[..., 64:128, :], repeats=15, axis=-2)
    nyq = mask_129[..., 128:129, :]
    return np.concatenate([low, mid, nyq], axis=-2)


def enforce_mixture_consistency(raw_masks: np.ndarray) -> np.ndarray:
    """Softmax across source axis (-1) so sum_k M_k(t, f) == 1 (Wisdom et al., ICASSP 2019)."""
    shifted = raw_masks - np.max(raw_masks, axis=-1, keepdims=True)
    exps = np.exp(shifted)
    return exps / np.sum(exps, axis=-1, keepdims=True)


def compute_analytical_budget() -> dict:
    """Exact analytical MACs, parameter count, and INT8 tensor arena estimate."""
    # Section 11: Micro vision encoder
    v_l1 = 48 * 48 * 8 * (3 * 3 * 1)
    v_l2 = 24 * 24 * 8 * 9 + 24 * 24 * 8 * 12
    v_l3 = 12 * 12 * 12 * 9 + 12 * 12 * 12 * 16
    v_l4 = 12 * 12 * 16 * 9 + 12 * 12 * 16 * 16
    v_l5 = 12 * 12 * 16 * 5
    vision_macs = v_l1 + v_l2 + v_l3 + v_l4 + v_l5

    # Section 12: Shared audio encoder
    a_l1 = 24 * 129 * 8 * (3 * 3 * 1)
    a_l2 = 24 * 129 * 8 * 9 + 24 * 129 * 8 * 8
    a_l3 = 24 * 129 * 8 * 9 + 24 * 129 * 8 * 12
    audio_macs = a_l1 + a_l2 + a_l3

    # Lightweight fusion + classification + 6-source mask head (1x1 convs)
    fusion_and_heads_macs = (
        16 * 12  # visual soft-prior projection (16 -> 12)
        + 12 * 6  # acoustic logits head
        + 24 * 129 * 12 * 6  # 1x1 spectral mask head
    )

    # Parameter counts (weights + biases)
    vision_params = (
        (3 * 3 * 1 * 8 + 8)
        + (3 * 3 * 8 + 8 + 8 * 12 + 12)
        + (3 * 3 * 12 + 12 + 12 * 16 + 16)
        + (3 * 3 * 16 + 16 + 16 * 16 + 16)
        + (16 * 5 + 5)
    )
    audio_params = (
        (3 * 3 * 1 * 8 + 8)
        + (3 * 3 * 8 + 8 + 8 * 8 + 8)
        + (3 * 3 * 8 + 8 + 8 * 12 + 12)
    )
    head_params = (16 * 12 + 12) + (12 * 6 + 6) + (12 * 6 + 6)
    total_params = vision_params + audio_params + head_params

    # Peak INT8 activation tensors (ping-pong buffers)
    peak_vision_act_bytes = 48 * 48 * 8 + 24 * 24 * 12
    peak_audio_act_bytes = 24 * 129 * 12 + 24 * 129 * 8
    estimated_arena_bytes = int((peak_vision_act_bytes + peak_audio_act_bytes) * 1.5)

    return {
        "model_name": "SUARA-AVNet-Tiny V7",
        "vision_encoder_macs": vision_macs,
        "audio_encoder_macs": audio_macs,
        "fusion_and_heads_macs": fusion_and_heads_macs,
        "total_macs": vision_macs + audio_macs + fusion_and_heads_macs,
        "total_parameters": total_params,
        "int8_weights_bytes_est": total_params,
        "int8_tensor_arena_bytes_est": estimated_arena_bytes,
        "inputs": {
            "image_in": [1, IMG_H, IMG_W, 1],
            "audio_in": [1, AUDIO_CONTEXT_FRAMES, NUM_FREQ_GROUPS, 1],
            "visual_valid": [1, 1],
        },
        "outputs": {
            "vehicle_heatmap": [1, 12, 12, 5],
            "acoustic_logits": [1, 6],
            "spectral_masks": [1, AUDIO_CONTEXT_FRAMES, NUM_FREQ_GROUPS, 6],
        },
    }


def build_keras_model():
    """Construct the single SUARA-AVNet-Tiny V7 Keras computational graph."""
    import tensorflow as tf
    from tensorflow import keras
    from tensorflow.keras import layers

    img_in = keras.Input(shape=(IMG_H, IMG_W, 1), name="image_in")
    aud_in = keras.Input(shape=(AUDIO_CONTEXT_FRAMES, NUM_FREQ_GROUPS, 1), name="audio_in")
    vis_valid = keras.Input(shape=(1,), name="visual_valid")

    # --- Micro Vision Encoder (Section 11) ---
    v = layers.Conv2D(8, 3, strides=2, padding="same", use_bias=True, activation="relu", name="vis_conv1")(img_in)
    v = layers.SeparableConv2D(12, 3, strides=2, padding="same", activation="relu", name="vis_ds2")(v)
    v = layers.SeparableConv2D(16, 3, strides=2, padding="same", activation="relu", name="vis_ds3")(v)
    v = layers.SeparableConv2D(16, 3, strides=1, padding="same", activation="relu", name="vis_ds4")(v)
    vehicle_heatmap = layers.Conv2D(5, 1, strides=1, padding="same", name="vehicle_heatmap")(v)

    # --- Shared Audio Encoder (Section 12) ---
    a = layers.Conv2D(8, 3, strides=1, padding="same", activation="relu", name="aud_conv1")(aud_in)
    a = layers.SeparableConv2D(8, 3, strides=1, padding="same", activation="relu", name="aud_ds2")(a)
    a = layers.SeparableConv2D(12, 3, strides=1, padding="same", activation="relu", name="aud_ds3")(a)

    # --- Lightweight Soft-Prior Audio-Visual Fusion (Section 14) ---
    # Visual evidence acts ONLY as an additive residual soft prior gated by visual_valid;
    # when visual_valid == 0 (or vehicle off-screen), audio features pass through unsuppressed.
    v_pool = layers.GlobalAveragePooling2D(name="vis_gap")(v)
    v_prior = layers.Dense(12, activation="tanh", name="vis_soft_prior")(v_pool)
    v_gated = layers.Multiply(name="vis_valid_gate")([v_prior, vis_valid])
    v_bias = layers.Reshape((1, 1, 12), name="vis_prior_broadcast")(v_gated)
    a_fused = layers.Add(name="av_soft_fusion")([a, v_bias])

    # --- Multi-label Acoustic Classification Head (Head 2) ---
    a_pool = layers.GlobalAveragePooling2D(name="aud_gap")(a_fused)
    acoustic_logits = layers.Dense(6, name="acoustic_logits")(a_pool)

    # --- Class-Conditioned Mixture-Consistent Spectral Mask Head (Head 3) ---
    mask_logits = layers.Conv2D(6, 1, strides=1, padding="same", name="mask_logits")(a_fused)
    spectral_masks = layers.Softmax(axis=-1, name="spectral_masks")(mask_logits)

    return keras.Model(
        inputs=[img_in, aud_in, vis_valid],
        outputs={
            "vehicle_heatmap": vehicle_heatmap,
            "acoustic_logits": acoustic_logits,
            "spectral_masks": spectral_masks,
        },
        name="SUARA_AVNet_Tiny_V7",
    )


def export_int8_tflite(output_path: Path) -> None:
    """Export single full-integer INT8 TFLite FlatBuffer for ESP-TFLite-Micro."""
    import tensorflow as tf

    model = build_keras_model()
    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    converter.optimizations = [tf.lite.Optimize.DEFAULT]

    def rep_dataset():
        rng = np.random.default_rng(42)
        for _ in range(32):
            yield [
                rng.uniform(0.0, 1.0, size=(1, IMG_H, IMG_W, 1)).astype(np.float32),
                rng.uniform(-1.0, 1.0, size=(1, AUDIO_CONTEXT_FRAMES, NUM_FREQ_GROUPS, 1)).astype(np.float32),
                rng.choice([0.0, 1.0], size=(1, 1)).astype(np.float32),
            ]

    converter.representative_dataset = rep_dataset
    converter.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
    converter.inference_input_type = tf.int8
    converter.inference_output_type = tf.int8
    tflite_bytes = converter.convert()
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_bytes(tflite_bytes)
    print(f"Exported INT8 TFLite FlatBuffer: {output_path} ({len(tflite_bytes)} bytes)")


def run_self_verification() -> dict:
    """Verify exact MACs, 1025->129->1025 frequency grouping, and mixture consistency."""
    budget = compute_analytical_budget()
    assert budget["vision_encoder_macs"] == 374976, f"Vision MAC mismatch: {budget['vision_encoder_macs']}"
    assert budget["audio_encoder_macs"] == 1164096, f"Audio MAC mismatch: {budget['audio_encoder_macs']}"

    rng = np.random.default_rng(7)
    stft_complex = rng.normal(size=(AUDIO_CONTEXT_FRAMES, NUM_FFT_BINS)) + 1j * rng.normal(
        size=(AUDIO_CONTEXT_FRAMES, NUM_FFT_BINS)
    )
    grouped = group_fft_1025_to_129(np.abs(stft_complex))
    assert grouped.shape == (AUDIO_CONTEXT_FRAMES, NUM_FREQ_GROUPS)
    assert np.allclose(grouped[:, :64], np.abs(stft_complex)[:, :64])
    assert np.allclose(grouped[:, 128], np.abs(stft_complex)[:, 1024])

    raw_masks = rng.normal(size=(AUDIO_CONTEXT_FRAMES, NUM_FREQ_GROUPS, 6))
    masks_129 = enforce_mixture_consistency(raw_masks)
    masks_1025 = expand_mask_129_to_1025(masks_129)
    assert masks_1025.shape == (AUDIO_CONTEXT_FRAMES, NUM_FFT_BINS, 6)

    # Verify mixture consistency: sum_k (M_k * X) == X
    separated = masks_1025 * stft_complex[..., None]
    reconstructed = np.sum(separated, axis=-1)
    max_recon_err = float(np.max(np.abs(reconstructed - stft_complex)))
    assert max_recon_err < 1e-12, f"Mixture consistency violated: {max_recon_err}"

    budget["mixture_consistency_max_err"] = max_recon_err
    budget["freq_grouping_verified"] = True
    return budget


def main() -> None:
    parser = argparse.ArgumentParser(description="SUARA-AVNet-Tiny V7 builder and verifier")
    parser.add_argument("--verify", action="store_true", help="Run analytical MACs & DSP parity verification")
    parser.add_argument("--export-tflite", type=Path, default=None, help="Export INT8 TFLite FlatBuffer")
    args = parser.parse_args()

    result = run_self_verification()
    print(json.dumps(result, indent=2))

    if args.export_tflite is not None:
        export_int8_tflite(args.export_tflite)


if __name__ == "__main__":
    main()
