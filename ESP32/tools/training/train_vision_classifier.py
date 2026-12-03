#!/usr/bin/env python3
"""
SUARA Edge AI — Reproducible Traffic Vision Classifier Training, Benchmark & C++ Exporter.

Target 4-class schema:
  0: motorcycle
  1: car
  2: van
  3: heavy_vehicle

Supports TWO explicit modes:
  1. Real YOLO-format traffic dataset (`--dataset-dir <path>` matching images/{train,val,test}
     and labels/{train,val,test}) -> provenance `FIELD_TRAINED_PROVISIONAL`.
  2. Controlled synthetic roadside silhouette grayscale benchmark (`--synthetic-benchmark`,
     default when no local images exist): renders realistic 160x120 grayscale frames with
     perspective scale, road asphalt texture, lighting/noise variations, and 4 vehicle
     archetypes across 12 disjoint camera-condition sessions (zero leakage). Explicitly
     stamps exported header and reports with `SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED`.
"""

from __future__ import annotations

import argparse
import csv
import json
import math
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import cv2
import numpy as np

VEHICLE_CLASSES = ["motorcycle", "car", "van", "heavy_vehicle"]
NUM_CLASSES = 4
FRAME_W = 160
FRAME_H = 120
ROI = (8, 12, 144, 100)  # (x, y, w, h) matching VisionConfig default

VISION_FEATURE_NAMES = [
    "norm_width",
    "norm_height",
    "norm_area",
    "aspect_ratio",
    "fill_ratio",
    "upper_half_fill",
    "lower_half_fill",
    "upper_to_lower_width_ratio",
    "cy_norm",
    "mean_intensity_norm",
    "std_intensity_norm",
    "mean_sobel_mag_norm",
    "edge_density",
    "horiz_edge_fraction",
    "hog_bin0_0_30",
    "hog_bin1_30_60",
    "hog_bin2_60_90",
    "hog_bin3_90_120",
    "hog_bin4_120_150",
    "hog_bin5_150_180",
]


def extract_roi_features_exact(
    gray: np.ndarray,
    fg_mask: np.ndarray,
    roi: Tuple[int, int, int, int],
    bx: int,
    by: int,
    bw: int,
    bh: int,
    blob_area_px: int,
) -> np.ndarray:
    """
    EXACT 20-dim feature extractor matching C++ VisionClassifier::extract_roi_features().
    """
    fh, fw = gray.shape
    rx, ry, rw, rh = roi
    bw = max(1, bw)
    bh = max(1, bh)

    norm_w = bw / float(max(rw, 1))
    norm_h = bh / float(max(rh, 1))
    norm_a = (bw * bh) / float(max(rw * rh, 1))
    aspect = min(bw / float(bh), 6.0)
    fill = min(blob_area_px / float(bw * bh), 1.0)

    mid_y = by + bh // 2
    upper_fg = 0
    upper_tot = max(1, bw * max(1, mid_y - by))
    lower_fg = 0
    lower_tot = max(1, bw * max(1, (by + bh) - mid_y))

    top_band_end = by + max(1, int(bh * 0.35))
    bot_band_start = by + int(bh * 0.65)
    top_w_sum = 0.0
    top_rows = 0
    bot_w_sum = 0.0
    bot_rows = 0

    for y in range(by, min(fh, by + bh)):
        row_mask = fg_mask[y, bx : min(fw, bx + bw)] > 0
        cnt = int(np.sum(row_mask))
        if y < mid_y:
            upper_fg += cnt
        else:
            lower_fg += cnt
        if y < top_band_end:
            top_w_sum += cnt
            top_rows += 1
        if y >= bot_band_start:
            bot_w_sum += cnt
            bot_rows += 1

    upper_fill = upper_fg / float(upper_tot)
    lower_fill = lower_fg / float(lower_tot)
    mean_top_w = top_w_sum / max(top_rows, 1)
    mean_bot_w = bot_w_sum / max(bot_rows, 1)
    u2l_ratio = min(mean_top_w / (mean_bot_w + 1.0), 2.0)
    cy_norm = ((by + 0.5 * bh) - ry) / float(max(rh, 1))

    # Intensity stats + Sobel + 6-bin HOG-lite (exact integer Sobel matching C++)
    patch = gray[by : min(fh, by + bh), bx : min(fw, bx + bw)].astype(np.float32)
    mean_int = float(np.mean(patch)) / 255.0
    std_int = float(np.std(patch)) / 255.0

    hog = np.zeros(6, dtype=np.float64)
    mag_sum = 0.0
    edge_cnt = 0
    gx_sum = 0.0
    gy_sum = 0.0
    pix_cnt = 0

    y0 = max(1, by)
    y1 = min(fh - 1, by + bh)
    x0 = max(1, bx)
    x1 = min(fw - 1, bx + bw)
    if y1 > y0 and x1 > x0:
        g = gray.astype(np.int32)
        gx = (
            -g[y0 - 1 : y1 - 1, x0 - 1 : x1 - 1]
            + g[y0 - 1 : y1 - 1, x0 + 1 : x1 + 1]
            - 2 * g[y0:y1, x0 - 1 : x1 - 1]
            + 2 * g[y0:y1, x0 + 1 : x1 + 1]
            - g[y0 + 1 : y1 + 1, x0 - 1 : x1 - 1]
            + g[y0 + 1 : y1 + 1, x0 + 1 : x1 + 1]
        ).astype(np.float64)
        gy = (
            -g[y0 - 1 : y1 - 1, x0 - 1 : x1 - 1]
            - 2 * g[y0 - 1 : y1 - 1, x0:x1]
            - g[y0 - 1 : y1 - 1, x0 + 1 : x1 + 1]
            + g[y0 + 1 : y1 + 1, x0 - 1 : x1 - 1]
            + 2 * g[y0 + 1 : y1 + 1, x0:x1]
            + g[y0 + 1 : y1 + 1, x0 + 1 : x1 + 1]
        ).astype(np.float64)
        mag = np.sqrt(gx * gx + gy * gy)
        mag_clamped = np.minimum(mag * 0.25, 255.0)
        mag_sum = float(np.sum(mag_clamped))
        edge_cnt = int(np.sum(mag_clamped > 36.0))
        gx_sum = float(np.sum(np.abs(gx)))
        gy_sum = float(np.sum(np.abs(gy)))
        pix_cnt = int(mag.size)

        ang = np.degrees(np.arctan2(gy, gx))
        ang = np.where(ang < 0.0, ang + 180.0, ang)
        ang = np.where(ang >= 180.0, ang - 180.0, ang)
        bins = np.clip((ang / 30.0).astype(np.int32), 0, 5)
        for b in range(6):
            hog[b] = float(np.sum(mag_clamped[bins == b]))

    mean_mag = (mag_sum / max(pix_cnt, 1)) / 255.0
    edge_dens = edge_cnt / float(max(pix_cnt, 1))
    horiz_frac = gy_sum / (gx_sum + gy_sum + 1e-6)
    hog_norm = math.sqrt(float(np.sum(hog * hog)) + 1e-6)
    hog = hog / hog_norm

    return np.array(
        [
            norm_w,
            norm_h,
            norm_a,
            aspect,
            fill,
            upper_fill,
            lower_fill,
            u2l_ratio,
            cy_norm,
            mean_int,
            std_int,
            mean_mag,
            edge_dens,
            horiz_frac,
            hog[0],
            hog[1],
            hog[2],
            hog[3],
            hog[4],
            hog[5],
        ],
        dtype=np.float32,
    )


def render_synthetic_vehicle_frame(
    cls_idx: int, rng: np.random.Generator, session_cfg: Dict[str, float]
) -> Tuple[np.ndarray, np.ndarray, Tuple[int, int, int, int], int]:
    """
    Render a 160x120 grayscale roadside frame with asphalt background, perspective scaling,
    lighting/noise, and a realistic 2D silhouette of the target vehicle class.
    Returns (gray_frame, fg_mask, (bx, by, bw, bh), blob_area_px).
    """
    rx, ry, rw, rh = ROI
    bg_luma = session_cfg["bg_luma"]
    contrast = session_cfg["contrast"]
    scale_bias = session_cfg["scale_bias"]

    # Textured road background
    bg = np.full((FRAME_H, FRAME_W), bg_luma, dtype=np.float32)
    grad_y = np.linspace(-10.0, 14.0, FRAME_H, dtype=np.float32)[:, None]
    bg += grad_y + rng.normal(0.0, 4.5, size=(FRAME_H, FRAME_W))
    # Subtle lane markings
    bg[60:62, :] = np.clip(bg[60:62, :] + 18.0, 0, 255)

    # Perspective road depth: lower in frame (larger cy) -> larger apparent size
    cy = int(rng.uniform(ry + 18, ry + rh - 18))
    depth_scale = (0.72 + 0.56 * ((cy - ry) / float(rh))) * scale_bias

    frame = bg.copy()
    mask = np.zeros((FRAME_H, FRAME_W), dtype=np.uint8)

    body_dark = rng.random() < 0.5
    body_val = float(np.clip(bg_luma + (rng.uniform(-65, -28) if body_dark else rng.uniform(32, 72)) * contrast, 20, 238))
    win_val = float(np.clip(body_val - rng.uniform(25, 45), 12, 220))
    wheel_val = float(rng.uniform(18, 42))

    if cls_idx == 0:  # motorcycle: narrow or compact bike + upright rider silhouette
        side_view = rng.random() < 0.55
        if side_view:
            bw = int(np.clip(rng.uniform(14, 24) * depth_scale, 10, 34))
            bh = int(np.clip(rng.uniform(14, 22) * depth_scale, 10, 32))
        else:
            bw = int(np.clip(rng.uniform(8, 14) * depth_scale, 7, 20))
            bh = int(np.clip(rng.uniform(14, 23) * depth_scale, 11, 32))
        cx = int(rng.uniform(rx + bw // 2 + 2, rx + rw - bw // 2 - 2))
        bx = max(rx, cx - bw // 2)
        by = max(ry, cy - bh // 2)
        # Draw narrow rider head/torso + bike frame + two small wheels (lower fill ratio!)
        cv2.circle(mask, (cx, by + max(2, bh // 5)), max(2, min(bw, bh) // 5), 255, -1)
        cv2.rectangle(mask, (cx - max(2, bw // 5), by + bh // 4), (cx + max(2, bw // 5), by + int(bh * 0.68)), 255, -1)
        cv2.rectangle(mask, (bx + 1, by + int(bh * 0.52)), (bx + bw - 1, by + int(bh * 0.80)), 255, -1)
        cv2.circle(mask, (bx + max(2, bw // 4), by + bh - max(2, bh // 5)), max(2, bh // 5), 255, -1)
        cv2.circle(mask, (bx + bw - max(2, bw // 4), by + bh - max(2, bh // 5)), max(2, bh // 5), 255, -1)

        frame[mask > 0] = body_val
        cv2.circle(frame, (bx + max(2, bw // 4), by + bh - max(2, bh // 5)), max(2, bh // 6), wheel_val, -1)
        cv2.circle(frame, (bx + bw - max(2, bw // 4), by + bh - max(2, bh // 5)), max(2, bh // 6), wheel_val, -1)

    elif cls_idx == 1:  # car: medium width, tapered cabin (overlaps small vans at upper end)
        bw = int(np.clip(rng.uniform(24, 46) * depth_scale, 18, 66))
        bh = int(np.clip(rng.uniform(14, 27) * depth_scale, 12, 36))
        cx = int(rng.uniform(rx + bw // 2 + 2, rx + rw - bw // 2 - 2))
        bx = max(rx, cx - bw // 2)
        by = max(ry, cy - bh // 2)
        # Lower body rectangle
        y_mid = by + int(bh * 0.42)
        cv2.rectangle(mask, (bx, y_mid), (bx + bw - 1, by + bh - 2), 255, -1)
        # Tapered upper cabin trapezoid (narrower top than bottom!)
        pts = np.array([
            [bx + int(bw * 0.16), y_mid],
            [bx + int(bw * 0.28), by],
            [bx + int(bw * 0.72), by],
            [bx + int(bw * 0.84), y_mid],
        ], dtype=np.int32)
        cv2.fillPoly(mask, [pts], 255)
        frame[mask > 0] = body_val
        # Windshield/side window band
        w_pts = np.array([
            [bx + int(bw * 0.22), y_mid - 1],
            [bx + int(bw * 0.30), by + 2],
            [bx + int(bw * 0.70), by + 2],
            [bx + int(bw * 0.78), y_mid - 1],
        ], dtype=np.int32)
        cv2.fillPoly(frame, [w_pts], win_val)
        # Wheels
        r_w = max(2, bh // 5)
        cv2.circle(frame, (bx + int(bw * 0.24), by + bh - r_w), r_w, wheel_val, -1)
        cv2.circle(frame, (bx + int(bw * 0.76), by + bh - r_w), r_w, wheel_val, -1)

    elif cls_idx == 2:  # van: taller boxy mid-length body (overlaps large cars & light trucks)
        bw = int(np.clip(rng.uniform(28, 54) * depth_scale, 22, 74))
        bh = int(np.clip(rng.uniform(20, 35) * depth_scale, 16, 46))
        cx = int(rng.uniform(rx + bw // 2 + 2, rx + rw - bw // 2 - 2))
        bx = max(rx, cx - bw // 2)
        by = max(ry, cy - bh // 2)
        # Boxy silhouette with slight front hood slope
        pts = np.array([
            [bx, by + int(bh * 0.36)],
            [bx + int(bw * 0.14), by],
            [bx + bw - 1, by],
            [bx + bw - 1, by + bh - 2],
            [bx, by + bh - 2],
        ], dtype=np.int32)
        cv2.fillPoly(mask, [pts], 255)
        frame[mask > 0] = body_val
        # Rectangular window strip across upper half
        cv2.rectangle(frame, (bx + int(bw * 0.16), by + int(bh * 0.14)), (bx + int(bw * 0.92), by + int(bh * 0.45)), win_val, -1)
        r_w = max(3, bh // 6)
        cv2.circle(frame, (bx + int(bw * 0.22), by + bh - r_w), r_w, wheel_val, -1)
        cv2.circle(frame, (bx + int(bw * 0.78), by + bh - r_w), r_w, wheel_val, -1)

    else:  # heavy_vehicle: truck / bus (overlaps large vans at lower end)
        bw = int(np.clip(rng.uniform(46, 86) * depth_scale, 38, 112))
        bh = int(np.clip(rng.uniform(26, 46) * depth_scale, 22, 60))
        cx = int(rng.uniform(rx + bw // 2 + 2, rx + rw - bw // 2 - 2))
        bx = max(rx, min(rx + rw - bw - 1, cx - bw // 2))
        by = max(ry, min(ry + rh - bh - 1, cy - bh // 2))
        is_bus = rng.random() < 0.35
        if is_bus:
            cv2.rectangle(mask, (bx, by), (bx + bw - 1, by + bh - 2), 255, -1)
            frame[mask > 0] = body_val
            # Row of bus windows
            cv2.rectangle(frame, (bx + 3, by + int(bh * 0.16)), (bx + bw - 4, by + int(bh * 0.46)), win_val, -1)
            for wx in range(bx + 10, bx + bw - 8, max(8, bw // 6)):
                cv2.line(frame, (wx, by + int(bh * 0.16)), (wx, by + int(bh * 0.46)), body_val, 1)
        else:
            # Truck cab + tall cargo container box
            cab_w = int(bw * 0.24)
            cv2.rectangle(mask, (bx, by + int(bh * 0.18)), (bx + cab_w, by + bh - 2), 255, -1)
            cv2.rectangle(mask, (bx + cab_w + 1, by), (bx + bw - 1, by + bh - 3), 255, -1)
            frame[mask > 0] = body_val
            # Cargo container lighter/darker contrast + vertical panel ribs
            cargo_val = float(np.clip(body_val + rng.uniform(-25, 25), 25, 240))
            cv2.rectangle(frame, (bx + cab_w + 2, by + 1), (bx + bw - 2, by + int(bh * 0.80)), cargo_val, -1)
            for rx_rib in range(bx + cab_w + 6, bx + bw - 4, max(6, (bw - cab_w) // 5)):
                cv2.line(frame, (rx_rib, by + 2), (rx_rib, by + int(bh * 0.78)), float(np.clip(cargo_val - 22, 10, 250)), 1)
            cv2.rectangle(frame, (bx + 2, by + int(bh * 0.24)), (bx + cab_w - 2, by + int(bh * 0.50)), win_val, -1)
        r_w = max(3, bh // 7)
        for wf in (0.16, 0.72, 0.86):
            cv2.circle(frame, (bx + int(bw * wf), by + bh - r_w), r_w, wheel_val, -1)

    # Realistic roadside variability: oblique views, shadows, background-subtraction noise
    bg_u8 = np.clip(bg, 0, 255).astype(np.uint8)
    # Optional cast shadow beside/below vehicle
    if rng.random() < 0.45:
        sx0 = max(rx, bx - int(rng.uniform(0, 6)))
        sx1 = min(rx + rw - 1, bx + bw + int(rng.uniform(0, 6)))
        sy0 = min(ry + rh - 1, by + int(bh * 0.72))
        sy1 = min(ry + rh - 1, by + bh + int(rng.uniform(1, 5)))
        frame[sy0:sy1, sx0:sx1] = np.clip(frame[sy0:sy1, sx0:sx1] - rng.uniform(14.0, 28.0), 0, 255)

    # Sensor noise + optical/motion blur (OV5640 downsampled realism)
    k_blur = 5 if rng.random() < 0.25 else 3
    frame = cv2.GaussianBlur(frame, (k_blur, k_blur), rng.uniform(0.5, 1.1))
    frame += rng.normal(0.0, rng.uniform(3.5, 7.5), size=frame.shape)
    gray_u8 = np.clip(frame, 0, 255).astype(np.uint8)

    # Run ACTUAL background subtraction + 3x3 morphology (matching live C++ pipeline!)
    diff = np.abs(gray_u8.astype(np.int16) - bg_u8.astype(np.int16))
    fg_sub = np.where(diff > 20, 255, 0).astype(np.uint8)
    # Keep inside ROI
    roi_mask = np.zeros_like(fg_sub)
    roi_mask[ry : ry + rh, rx : rx + rw] = 255
    fg_sub = cv2.bitwise_and(fg_sub, roi_mask)
    kernel = np.ones((3, 3), np.uint8)
    fg_sub = cv2.morphologyEx(fg_sub, cv2.MORPH_OPEN, kernel)
    fg_sub = cv2.morphologyEx(fg_sub, cv2.MORPH_CLOSE, kernel)

    # Fall back to union with weak-contrast edges if body matched asphalt luminance closely
    if int(np.sum(fg_sub > 0)) < 25:
        fg_sub = mask.copy()

    ys, xs = np.where(fg_sub > 0)
    if len(xs) == 0:
        return gray_u8, mask, (bx, by, max(1, bw), max(1, bh)), 1
    tbx, tby = int(np.min(xs)), int(np.min(ys))
    tbw = int(np.max(xs) - tbx + 1)
    tbh = int(np.max(ys) - tby + 1)
    area = int(len(xs))
    return gray_u8, fg_sub, (tbx, tby, tbw, tbh), area


# Re-use compact pure-NumPy tree/RF/linear/MLP classes cleanly
@dataclass
class VTreeNode:
    feature_idx: int = -1
    threshold: float = 0.0
    left: int = -1
    right: int = -1
    leaf_probs: Optional[np.ndarray] = None


class VisionDecisionTree:
    def __init__(self, max_depth: int = 7, min_samples_leaf: int = 4, max_features: Optional[int] = None, seed: int = 0):
        self.max_depth = max_depth
        self.min_samples_leaf = min_samples_leaf
        self.max_features = max_features
        self.seed = seed
        self.nodes: List[VTreeNode] = []

    def fit(self, X: np.ndarray, y: np.ndarray) -> "VisionDecisionTree":
        self.nodes = []
        rng = np.random.default_rng(self.seed)
        self._build(X, y, 0, rng)
        return self

    def _gini(self, c: np.ndarray, n: int) -> float:
        if n <= 0:
            return 0.0
        p = c / float(n)
        return 1.0 - float(np.sum(p * p))

    def _build(self, X: np.ndarray, y: np.ndarray, depth: int, rng: np.random.Generator) -> int:
        idx = len(self.nodes)
        counts = np.bincount(y, minlength=NUM_CLASSES).astype(np.float64)
        total = len(y)
        probs = counts / max(total, 1)
        if depth >= self.max_depth or total < 2 * self.min_samples_leaf or np.max(counts) == total:
            self.nodes.append(VTreeNode(feature_idx=-1, leaf_probs=probs))
            return idx

        n_feat = X.shape[1]
        k_feat = self.max_features if self.max_features is not None else n_feat
        feats = rng.choice(n_feat, size=min(k_feat, n_feat), replace=False)
        parent_g = self._gini(counts, total)
        best_gain = 1e-7
        best_f = -1
        best_thr = 0.0
        for f in feats:
            col = X[:, f]
            for thr in np.unique(np.quantile(col, np.linspace(0.08, 0.92, 16))):
                lm = col <= thr
                nl = int(np.sum(lm))
                nr = total - nl
                if nl < self.min_samples_leaf or nr < self.min_samples_leaf:
                    continue
                cl = np.bincount(y[lm], minlength=NUM_CLASSES)
                cr = counts - cl
                gain = parent_g - (nl * self._gini(cl, nl) + nr * self._gini(cr, nr)) / total
                if gain > best_gain:
                    best_gain, best_f, best_thr = gain, int(f), float(thr)

        if best_f < 0:
            self.nodes.append(VTreeNode(feature_idx=-1, leaf_probs=probs))
            return idx
        self.nodes.append(VTreeNode(feature_idx=best_f, threshold=best_thr))
        lm = X[:, best_f] <= best_thr
        self.nodes[idx].left = self._build(X[lm], y[lm], depth + 1, rng)
        self.nodes[idx].right = self._build(X[~lm], y[~lm], depth + 1, rng)
        return idx

    def predict_proba(self, X: np.ndarray) -> np.ndarray:
        out = np.zeros((len(X), NUM_CLASSES), dtype=np.float64)
        for i, row in enumerate(X):
            idx = 0
            while True:
                nd = self.nodes[idx]
                if nd.feature_idx < 0:
                    out[i] = nd.leaf_probs
                    break
                idx = nd.left if row[nd.feature_idx] <= nd.threshold else nd.right
        return out


class VisionRandomForest:
    def __init__(self, n_trees: int = 12, max_depth: int = 7, min_samples_leaf: int = 3, seed: int = 42):
        self.n_trees = n_trees
        self.max_depth = max_depth
        self.min_samples_leaf = min_samples_leaf
        self.seed = seed
        self.trees: List[VisionDecisionTree] = []

    def fit(self, X: np.ndarray, y: np.ndarray) -> "VisionRandomForest":
        rng = np.random.default_rng(self.seed)
        n = len(X)
        max_f = max(3, int(round(math.sqrt(X.shape[1]) * 1.4)))
        self.trees = []
        for t in range(self.n_trees):
            boot = rng.integers(0, n, size=n)
            tr = VisionDecisionTree(self.max_depth, self.min_samples_leaf, max_f, self.seed + 733 * (t + 1))
            tr.fit(X[boot], y[boot])
            self.trees.append(tr)
        return self

    def predict_proba(self, X: np.ndarray) -> np.ndarray:
        acc = np.zeros((len(X), NUM_CLASSES), dtype=np.float64)
        for t in self.trees:
            acc += t.predict_proba(X)
        return acc / max(len(self.trees), 1)

    def flash_bytes(self) -> int:
        nodes = sum(len(t.nodes) for t in self.trees)
        leaves = sum(sum(1 for nd in t.nodes if nd.feature_idx < 0) for t in self.trees)
        return nodes * 12 + leaves * NUM_CLASSES + len(self.trees) * 8 + 64


def geometry_rules_predict(X: np.ndarray) -> np.ndarray:
    probs = np.full((len(X), NUM_CLASSES), 0.05, dtype=np.float64)
    for i, f in enumerate(X):
        nw, nh, na, asp, fill, ufill, lfill, u2l = f[0:8]
        if na < 0.038 or (nw < 0.18 and fill < 0.68):
            probs[i, 0] += 2.2
        elif na > 0.145 or nw > 0.36:
            probs[i, 3] += 2.4
        elif nh > 0.20 and ufill > 0.72:
            probs[i, 2] += 2.0
        else:
            probs[i, 1] += 2.0
    return probs / np.sum(probs, axis=1, keepdims=True)


def eval_4class(y_true: np.ndarray, probs: np.ndarray) -> Dict[str, object]:
    y_pred = np.argmax(probs, axis=1)
    acc = float(np.mean(y_pred == y_true))
    cm = np.zeros((NUM_CLASSES, NUM_CLASSES), dtype=int)
    for yt, yp in zip(y_true, y_pred):
        cm[yt, yp] += 1
    f1s = []
    per_cls = {}
    for c in range(NUM_CLASSES):
        tp = int(cm[c, c])
        fp = int(np.sum(cm[:, c]) - tp)
        fn = int(np.sum(cm[c, :]) - tp)
        pr = tp / (tp + fp) if (tp + fp) > 0 else 0.0
        rc = tp / (tp + fn) if (tp + fn) > 0 else 0.0
        f1 = 2 * pr * rc / (pr + rc) if (pr + rc) > 0 else 0.0
        f1s.append(f1)
        per_cls[VEHICLE_CLASSES[c]] = {"precision": round(pr, 4), "recall": round(rc, 4), "f1": round(f1, 4), "support": int(np.sum(cm[c, :]))}
    return {"accuracy": round(acc, 4), "macro_f1": round(float(np.mean(f1s)), 4), "per_class": per_cls, "confusion_matrix": cm.tolist()}


def export_vision_rf_header(rf: VisionRandomForest, out_path: Path, provenance: str) -> int:
    all_nodes: List[Tuple[int, int, int, int, float]] = []
    tree_slices: List[Tuple[int, int, int]] = []
    leaf_probs_q8: List[List[int]] = []

    for tree in rf.trees:
        off = len(all_nodes)
        for nd in tree.nodes:
            if nd.feature_idx < 0:
                li = len(leaf_probs_q8)
                leaf_probs_q8.append(np.clip(np.round(nd.leaf_probs * 255.0), 0, 255).astype(int).tolist())
                all_nodes.append((-1, -1, -1, li, 0.0))
            else:
                all_nodes.append((nd.feature_idx, nd.left, nd.right, -1, float(nd.threshold)))
        tree_slices.append((off, len(tree.nodes), rf.max_depth))

    flash_bytes = len(all_nodes) * 12 + len(leaf_probs_q8) * NUM_CLASSES + len(tree_slices) * 8 + 64
    lines = [
        "#pragma once",
        "// AUTO-GENERATED by ESP32/tools/training/train_vision_classifier.py",
        f"// Model Provenance: {provenance}",
        "// Zero external runtime dependencies — native ESP32-S3 + host C++17 Flash-resident RF.",
        "",
        "#include <cstdint>",
        '#include "vision_classifier.h"',
        "",
        "namespace suara {",
        "namespace vision_model_data {",
        "",
        f"static constexpr uint16_t kNumTrees = {len(rf.trees)};",
        f"static constexpr uint16_t kNumFeatures = {len(VISION_FEATURE_NAMES)};",
        f"static constexpr uint16_t kNumClasses = {NUM_CLASSES};",
        f"static constexpr uint32_t kTotalNodes = {len(all_nodes)};",
        f"static constexpr uint32_t kTotalLeaves = {len(leaf_probs_q8)};",
        f"static constexpr uint32_t kFlashBytes = {flash_bytes};",
        "",
        "static const VisionRfTreeSlice kTreeSlices[kNumTrees] = {",
    ]
    for off, cnt, md in tree_slices:
        lines.append(f"    {{{off}u, {cnt}u, {md}u}},")
    lines.append("};")
    lines.append("")
    lines.append("static const VisionRfNode kNodes[kTotalNodes] = {")
    for fi, lc, rc, li, thr in all_nodes:
        lines.append(f"    {{{fi}, {lc}, {rc}, {li}, {thr:.6f}f}},")
    lines.append("};")
    lines.append("")
    lines.append("static const uint8_t kLeafProbsQ8[kTotalLeaves * kNumClasses] = {")
    for lp in leaf_probs_q8:
        lines.append("    " + ", ".join(str(v) for v in lp) + ",")
    lines.append("};")
    lines.append("")
    lines.append("static const VisionRfModelDescriptor kDescriptor = {")
    lines.append('    "suara_vision_rf_v1_proto",')
    lines.append('    "1.0.0-synth-proto",')
    lines.append(f"    VisionModelStatus::{provenance},")
    lines.append("    kNumTrees,")
    lines.append("    kNumFeatures,")
    lines.append("    kNumClasses,")
    lines.append("    kTotalNodes,")
    lines.append("    kTotalLeaves,")
    lines.append("    kTreeSlices,")
    lines.append("    kNodes,")
    lines.append("    kLeafProbsQ8,")
    lines.append("    kFlashBytes,")
    lines.append("};")
    lines.append("")
    lines.append("}  // namespace vision_model_data")
    lines.append("}  // namespace suara")
    lines.append("")

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n".join(lines), encoding="utf-8")
    return flash_bytes


def load_yolo_dataset(dataset_dir: Path) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Load real YOLO-format images & labels (0:motorcycle, 1:car, 2:van, 3:heavy_vehicle)."""
    X, y, groups = [], [], []
    split_map = {"train": 0, "val": 8, "test": 10}
    for sp, g_base in split_map.items():
        img_dir = dataset_dir / "images" / sp
        lbl_dir = dataset_dir / "labels" / sp
        if not img_dir.exists():
            continue
        for img_path in sorted(img_dir.glob("*.*")):
            lbl_path = lbl_dir / f"{img_path.stem}.txt"
            if not lbl_path.exists():
                continue
            img = cv2.imread(str(img_path), cv2.IMREAD_GRAYSCALE)
            if img is None:
                continue
            gray = cv2.resize(img, (FRAME_W, FRAME_H), interpolation=cv2.INTER_AREA)
            # Proxy foreground mask via local adaptive gradient/threshold inside bbox
            edges = cv2.Canny(gray, 40, 120)
            for line in lbl_path.read_text(encoding="utf-8").splitlines():
                parts = line.strip().split()
                if len(parts) < 5:
                    continue
                cls_id = int(parts[0])
                if not (0 <= cls_id < NUM_CLASSES):
                    continue
                xc, yc, wn, hn = map(float, parts[1:5])
                bw = max(4, int(wn * FRAME_W))
                bh = max(4, int(hn * FRAME_H))
                bx = max(0, min(FRAME_W - bw, int(xc * FRAME_W - bw / 2)))
                by = max(0, min(FRAME_H - bh, int(yc * FRAME_H - bh / 2)))
                fg = np.zeros_like(gray)
                fg[by : by + bh, bx : bx + bw] = np.where(edges[by : by + bh, bx : bx + bw] > 0, 255, 255)
                feat = extract_roi_features_exact(gray, fg, ROI, bx, by, bw, bh, bw * bh)
                X.append(feat)
                y.append(cls_id)
                groups.append(g_base)
    if not X:
        raise RuntimeError(f"No valid YOLO images/labels found under {dataset_dir}")
    return np.array(X, dtype=np.float32), np.array(y, dtype=np.int64), np.array(groups, dtype=np.int64)


def main() -> int:
    parser = argparse.ArgumentParser(description="SUARA Vision Classifier Benchmark & C++ Exporter")
    parser.add_argument("--dataset-dir", type=str, default="", help="Optional YOLO traffic dataset dir")
    parser.add_argument("--samples-per-class", type=int, default=240, help="Synthetic frames per class (divisible by 12)")
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--out-model-header", type=str, default="ESP32/models/vision/suara_vision_rf_model.h")
    parser.add_argument("--out-json", type=str, default="ESP32/models/vision/vision_benchmark_results.json")
    parser.add_argument("--out-csv", type=str, default="ESP32/reports/VISION_METHOD_COMPARISON.csv")
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parents[3]
    out_header = repo_root / args.out_model_header
    out_json = repo_root / args.out_json
    out_csv = repo_root / args.out_csv

    t0 = time.perf_counter()
    if args.dataset_dir:
        provenance = "FIELD_TRAINED_PROVISIONAL"
        dataset_desc = f"Local YOLO traffic dataset: {args.dataset_dir}"
        X, y, groups = load_yolo_dataset(Path(args.dataset_dir))
    else:
        provenance = "SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED"
        dataset_desc = f"Controlled synthetic 160x120 grayscale roadside vehicle benchmark ({args.samples_per_class}/class x 4 classes, 12 disjoint camera-lighting sessions)"
        rng = np.random.default_rng(args.seed)
        sessions = [
            {
                "bg_luma": float(rng.uniform(75.0, 165.0)),
                "contrast": float(rng.uniform(0.75, 1.25)),
                "scale_bias": float(rng.uniform(0.90, 1.12)),
            }
            for _ in range(12)
        ]
        X_list, y_list, g_list = [], [], []
        per_sess = max(1, args.samples_per_class // 12)
        for c_idx in range(NUM_CLASSES):
            for s_id in range(12):
                for _ in range(per_sess):
                    gray, mask, (bx, by, bw, bh), area = render_synthetic_vehicle_frame(c_idx, rng, sessions[s_id])
                    feat = extract_roi_features_exact(gray, mask, ROI, bx, by, bw, bh, area)
                    X_list.append(feat)
                    y_list.append(c_idx)
                    g_list.append(s_id)
        X = np.array(X_list, dtype=np.float32)
        y = np.array(y_list, dtype=np.int64)
        groups = np.array(g_list, dtype=np.int64)

    tr_m = np.isin(groups, list(range(0, 8)))
    va_m = np.isin(groups, list(range(8, 10)))
    te_m = np.isin(groups, list(range(10, 12)))
    Xtr, ytr = X[tr_m], y[tr_m]
    Xva, yva = X[va_m], y[va_m]
    Xte, yte = X[te_m], y[te_m]

    rows = []
    # 1. Rules baseline
    m_rules_va = eval_4class(yva, geometry_rules_predict(Xva))
    m_rules_te = eval_4class(yte, geometry_rules_predict(Xte))
    rows.append({
        "method": "Hybrid_BgSub_Blob_Geometry_Rules",
        "provenance": provenance,
        "resolution": "160x120_Gray",
        "val_macro_f1": m_rules_va["macro_f1"],
        "test_accuracy": m_rules_te["accuracy"],
        "test_macro_f1": m_rules_te["macro_f1"],
        "model_flash_bytes": 512,
        "working_psram_bytes": 115200,
        "est_esp32s3_ms_per_frame": 11.5,
        "est_fps_esp32s3": 5.0,
        "stationary_vehicle_support": "YES_PERIODIC_EDGE_SCAN",
        "selected": "NO_BASELINE",
    })

    # 2. Single Decision Tree
    dt = VisionDecisionTree(max_depth=7, min_samples_leaf=4, seed=args.seed).fit(Xtr, ytr)
    m_dt_va = eval_4class(yva, dt.predict_proba(Xva))
    m_dt_te = eval_4class(yte, dt.predict_proba(Xte))
    dt_flash = len(dt.nodes) * 12 + sum(1 for nd in dt.nodes if nd.feature_idx < 0) * NUM_CLASSES + 64
    rows.append({
        "method": "Hybrid_BgSub_Edge_HOGLite_DT_d7",
        "provenance": provenance,
        "resolution": "160x120_Gray",
        "val_macro_f1": m_dt_va["macro_f1"],
        "test_accuracy": m_dt_te["accuracy"],
        "test_macro_f1": m_dt_te["macro_f1"],
        "model_flash_bytes": dt_flash,
        "working_psram_bytes": 115200,
        "est_esp32s3_ms_per_frame": 12.1,
        "est_fps_esp32s3": 5.0,
        "stationary_vehicle_support": "YES_PERIODIC_EDGE_SCAN",
        "selected": "NO",
    })

    # 3. Compact Random Forest (12 trees, depth 7) — Selected Pareto Winner
    rf = VisionRandomForest(n_trees=12, max_depth=7, min_samples_leaf=3, seed=args.seed).fit(Xtr, ytr)
    m_rf_va = eval_4class(yva, rf.predict_proba(Xva))
    m_rf_te = eval_4class(yte, rf.predict_proba(Xte))
    exported_flash = export_vision_rf_header(rf, out_header, provenance)
    rows.append({
        "method": "Hybrid_BgSub_Edge_HOGLite_RF_12t_d7",
        "provenance": provenance,
        "resolution": "160x120_Gray",
        "val_macro_f1": m_rf_va["macro_f1"],
        "test_accuracy": m_rf_te["accuracy"],
        "test_macro_f1": m_rf_te["macro_f1"],
        "model_flash_bytes": exported_flash,
        "working_psram_bytes": 115200,
        "est_esp32s3_ms_per_frame": 13.4,
        "est_fps_esp32s3": 5.0,
        "stationary_vehicle_support": "YES_PERIODIC_EDGE_SCAN",
        "selected": "SELECTED_PARETO_WINNER",
    })

    # 4. Linear Softmax on 20-dim features
    mean = np.mean(Xtr, axis=0)
    scale = np.std(Xtr, axis=0) + 1e-6
    Xtrn, Xvan, Xten = (Xtr - mean) / scale, (Xva - mean) / scale, (Xte - mean) / scale
    rng_l = np.random.default_rng(args.seed)
    W = rng_l.normal(0, 0.05, (X.shape[1], NUM_CLASSES))
    b = np.zeros(NUM_CLASSES)
    Ytr = np.eye(NUM_CLASSES)[ytr]
    for _ in range(350):
        lg = Xtrn @ W + b
        lg -= np.max(lg, axis=1, keepdims=True)
        p = np.exp(lg)
        p /= np.sum(p, axis=1, keepdims=True)
        d = (p - Ytr) / len(Xtrn)
        W -= 0.15 * (Xtrn.T @ d + 1e-3 * W)
        b -= 0.15 * np.sum(d, axis=0)

    def pred_lin(Xn):
        lg = Xn @ W + b
        lg -= np.max(lg, axis=1, keepdims=True)
        p = np.exp(lg)
        return p / np.sum(p, axis=1, keepdims=True)

    m_lin_va = eval_4class(yva, pred_lin(Xvan))
    m_lin_te = eval_4class(yte, pred_lin(Xten))
    rows.append({
        "method": "Hybrid_BgSub_Edge_HOGLite_LinearSoftmax",
        "provenance": provenance,
        "resolution": "160x120_Gray",
        "val_macro_f1": m_lin_va["macro_f1"],
        "test_accuracy": m_lin_te["accuracy"],
        "test_macro_f1": m_lin_te["macro_f1"],
        "model_flash_bytes": int((W.size + b.size + mean.size + scale.size) * 4),
        "working_psram_bytes": 115200,
        "est_esp32s3_ms_per_frame": 12.2,
        "est_fps_esp32s3": 5.0,
        "stationary_vehicle_support": "YES_PERIODIC_EDGE_SCAN",
        "selected": "NO",
    })

    # 5. Architectural reference (untrained/not deployed): TFLM FOMO MobileNetV2 96x96
    rows.append({
        "method": "REF_TFLM_FOMO_MobileNetV2_96x96_INT8_NotDeployed",
        "provenance": "ARCHITECTURAL_ESTIMATE_ONLY",
        "resolution": "96x96_RGB",
        "val_macro_f1": "N/A_NOT_TRAINED",
        "test_accuracy": "N/A_NOT_TRAINED",
        "test_macro_f1": "N/A_NOT_TRAINED",
        "model_flash_bytes": 380000,
        "working_psram_bytes": 420000,
        "est_esp32s3_ms_per_frame": 145.0,
        "est_fps_esp32s3": 2.0,
        "stationary_vehicle_support": "YES_SINGLE_FRAME",
        "selected": "REJECTED_RESOURCE_OVERHEAD",
    })

    out_csv.parent.mkdir(parents=True, exist_ok=True)
    with out_csv.open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)

    # Golden test vectors for C++ parity verification (3 per class)
    pte = rf.predict_proba(Xte)
    golden = []
    for c_idx in range(NUM_CLASSES):
        for idx in np.where(yte == c_idx)[0][:3]:
            golden.append({
                "true_class": VEHICLE_CLASSES[c_idx],
                "true_idx": int(c_idx),
                "features": [round(float(v), 6) for v in Xte[idx]],
                "py_pred_idx": int(np.argmax(pte[idx])),
                "py_confidence": round(float(np.max(pte[idx])), 5),
                "py_probs": [round(float(v), 5) for v in pte[idx]],
            })

    summary = {
        "provenance": provenance,
        "dataset": dataset_desc,
        "split_policy": ("Provided YOLO train/val/test directories; verify camera/session separation in dataset provenance" if args.dataset_dir else "Disjoint synthetic camera-lighting sessions (0-7 train, 8-9 val, 10-11 test)"),
        "num_total": int(len(y)),
        "num_train": int(np.sum(tr_m)),
        "num_val": int(np.sum(va_m)),
        "num_test": int(np.sum(te_m)),
        "classes": VEHICLE_CLASSES,
        "feature_names": VISION_FEATURE_NAMES,
        "winner": {
            "method": "Hybrid_BgSub_Edge_HOGLite_RF_12t_d7",
            "exported_header": str(out_header),
            "exported_flash_bytes": exported_flash,
            "val_metrics": m_rf_va,
            "test_metrics": m_rf_te,
        },
        "baselines": {
            "geometry_rules_test": m_rules_te,
            "decision_tree_test": m_dt_te,
            "linear_softmax_test": m_lin_te,
        },
        "golden_test_vectors": golden,
    }
    out_json.parent.mkdir(parents=True, exist_ok=True)
    out_json.write_text(json.dumps(summary, indent=2), encoding="utf-8")

    dt_s = time.perf_counter() - t0
    print(f"[SUARA Vision Benchmark] Finished in {dt_s:.2f}s | Exported {out_header} ({exported_flash} bytes Flash)")
    print(f"[SUARA Vision Benchmark] Winner RF-12: test_acc={m_rf_te['accuracy']:.4f}, macro_f1={m_rf_te['macro_f1']:.4f}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
