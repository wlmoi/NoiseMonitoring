"""Existing energy-domain Leq averaging, with unchanged numerical behavior."""

import numpy as np


def _leq_average(leq_array_db, n):
    linear = 10 ** (leq_array_db / 10)
    linear_mean = np.sum(linear, axis=0) / n
    linear_mean = np.where(linear_mean > 1e-10, linear_mean, 1e-10)
    return 10 * np.log10(linear_mean)
