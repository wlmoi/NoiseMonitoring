"""Headless plots with deterministic figure cleanup, including failed saves."""

import gc
import numpy as np
import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt


def plot_result(result, nominal_labels, logger, seconds_per_minute):
    fig = None
    try:
        leq_bands_raw = result["leq_bands_raw"]
        leq_total_raw = result["leq_total_raw"]
        leq_total_weighted_a = result["leq_total_weighted_a"]
        leq_total_weighted_c = result["leq_total_weighted_c"]
        freq_bands = result["freq_bands"]
        label = result["label"]
        mode = result["display_mode"]

        freq_labels = nominal_labels[: len(freq_bands)]
        fig, ax = plt.subplots(figsize=(14, 7))
        x_pos = np.arange(len(freq_bands))
        bars = ax.bar(
            x_pos, leq_bands_raw, color="steelblue", alpha=0.7, edgecolor="black", linewidth=0.5
        )

        for bar, level in zip(bars, leq_bands_raw):
            bar.set_color("red" if level > 80 else ("orange" if level > 65 else "green"))
            ax.text(
                bar.get_x() + bar.get_width() / 2.0,
                bar.get_height() + 1.5,
                f"{level:.1f}",
                ha="center",
                va="bottom",
                fontsize=8,
                fontweight="bold",
            )

        ax.set_xticks(x_pos)
        ax.set_xticklabels(freq_labels, rotation=45, ha="right", fontsize=10)
        ax.set_xlabel("Frequency (Hz)", fontsize=12, fontweight="bold")
        ax.set_ylabel("LZeq (dBZ)", fontsize=12, fontweight="bold")
        duration_str = f"{seconds_per_minute}-second" if mode == "minute" else "1-second"
        ax.set_title(
            f"1/3 Octave Band LZeq [{duration_str}] [{label}]\n"
            f"LZeq={leq_total_raw:.1f}dBZ  "
            f"LAeq={leq_total_weighted_a:.1f}dBA  "
            f"LCeq={leq_total_weighted_c:.1f}dBC",
            fontsize=14,
            fontweight="bold",
        )
        ax.set_ylim(20, 125)
        ax.grid(True, alpha=0.3, axis="y", linestyle="--")
        plt.tight_layout()

        filename = f"leq_{mode}_s{result['second']}.png"
        fig.savefig(filename, dpi=150, bbox_inches="tight")
        logger.info(f"Plot saved: {filename}")
    except Exception as e:
        logger.error("Plot could not be saved (%s). Check the output directory.", type(e).__name__)
    finally:
        if fig is not None:
            plt.close(fig)
        gc.collect()
