/**
 * @file houdini/cns_refine.h
 * @brief The decision-directed gain and phase that put a 16/64-QAM constellation
 * on its grid before the dashboard reads its MER.
 *
 * sendConstellation removes the common phase with a blind 4th-power estimate and
 * then scaled the points to unit average power. Both are exact for QPSK: every
 * QPSK point's 4th power is the same, and every point has the same power. For
 * 16/64-QAM over the 600 points one frame samples, neither is: the 4th powers do
 * not cancel and the sample's power is not the alphabet's. The UE's data slot
 * comes from a fixed seed, so the same points carry the same error every frame.
 * On the cabled demo in 64-QAM the sub-6 points sat about 2 degrees and 1.4 %
 * off the grid and the page read 28.2 dB, against 39.0 dB with the
 * points fitted (QPSK read 38 dB on the same link).
 *
 * qamDecisionFit scales the points to unit power, then twice: slices each point
 * to the nearest alphabet point and applies the complex gain that fits them
 * best in least squares (the data-aided normalisation an EVM measurement uses).
 * It is a fine step after the blind estimate: its decisions need the points
 * within half a grid step, so it follows the blind estimate, not replaces it.
 * Below about 20 dB MER for 64-QAM some decisions are wrong and the fit reads
 * high, more than the unit-rms scaling did: on noise alone (a dead uplink) a
 * 600-point frame reads about 16 dB fitted against 12.5 dB at unit rms for
 * 64-QAM, and about 11 dB against 9 dB for 16-QAM (simulated), both far under
 * the verdict's MER floors (33 dB sub-6, 28 dB X-IF).
 */
#pragma once

#include <cmath>
#include <complex>
#include <cstddef>
#include <vector>

namespace houdini {

/// The nearest of the levels -(lvl-1), ..., -1, 1, ..., lvl-1 to v.
inline double qamSlice(double v, int lvl) {
  int k = static_cast<int>(std::lround((v + lvl - 1) / 2.0));
  if (k < 0) k = 0;
  if (k > lvl - 1) k = lvl - 1;
  return 2.0 * k - (lvl - 1);
}

/// Fits 16-QAM (mod_ord 4) or 64-QAM (mod_ord 6) points to their alphabet at
/// unit average power, in place, and returns true. Any other order (QPSK is 2),
/// or fewer than 8 points, leaves the points as they are and returns false: the
/// caller scales them as before.
inline bool qamDecisionFit(std::vector<std::complex<float>>& pts, int mod_ord, int iters = 2) {
  if ((mod_ord != 4 && mod_ord != 6) || pts.size() < 8) return false;
  const int lvl = 1 << (mod_ord / 2);                 // levels a dimension: 4 or 8
  const double nrm = std::sqrt(2.0 * (lvl * lvl - 1) / 3.0);  // the integer alphabet's rms
  double psum = 0.0;
  for (const auto& x : pts) psum += std::norm(x);
  if (!(psum > 0.0)) return false;
  // Unit power, in integer-alphabet units (the grid at odd integers).
  std::complex<double> g(nrm / std::sqrt(psum / pts.size()), 0.0);
  for (int it = 0; it < iters; ++it) {
    std::complex<double> num(0.0, 0.0);
    double den = 0.0;
    for (const auto& x : pts) {
      const std::complex<double> q = g * std::complex<double>(x.real(), x.imag());
      const std::complex<double> d(qamSlice(q.real(), lvl), qamSlice(q.imag(), lvl));
      num += d * std::conj(q);
      den += std::norm(q);
    }
    if (!(den > 0.0)) break;
    g *= num / den;
  }
  g /= nrm;  // back to unit average alphabet power
  const std::complex<float> gf(static_cast<float>(g.real()), static_cast<float>(g.imag()));
  for (auto& x : pts) x *= gf;
  return true;
}

}  // namespace houdini
