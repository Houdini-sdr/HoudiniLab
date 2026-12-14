// Known answers for houdini::qamDecisionFit. Each check names the mutation that breaks it.
// The MER here is the dashboard's (csi_server.py _mer_err): unit-power points sliced
// against the square-QAM alphabet at unit average power.
#include <cmath>
#include <complex>
#include <cstdio>
#include <random>
#include <vector>
#include "houdini/cns_refine.h"

using cf = std::complex<float>;
static int fails = 0;
static void check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); fails += !ok; }

// The test's own slicer, by search over the levels: the MER below must not use
// the header's qamSlice, or a slicer bug would cancel out of the measurement.
static double nearestLevel(double v, int lvl) {
  double best = 1 - lvl;
  for (int k = 1 - lvl; k <= lvl - 1; k += 2)
    if (std::fabs(v - k) < std::fabs(v - best)) best = k;
  return best;
}

static double merDb(const std::vector<cf>& pts, int mod) {
  const int lvl = 1 << (mod / 2);
  const double nrm = std::sqrt(2.0 * (lvl * lvl - 1) / 3.0);
  double e = 0.0;
  for (const auto& p : pts) {
    const double x = p.real() * nrm, y = p.imag() * nrm;
    e += (std::pow(x - nearestLevel(x, lvl), 2) + std::pow(y - nearestLevel(y, lvl), 2)) / (nrm * nrm);
  }
  return -10.0 * std::log10(std::max(e / pts.size(), 1e-10));
}

// The scaling sendConstellation applied before the fit, and still applies to QPSK.
static void unitRms(std::vector<cf>& pts) {
  double s = 0.0;
  for (const auto& x : pts) s += std::norm(x);
  const float k = static_cast<float>(1.0 / std::sqrt(s / pts.size()));
  for (auto& x : pts) x *= k;
}

// n points of the alphabet at unit average alphabet power, rotated by deg, scaled by
// amp, with complex Gaussian noise snr_db below the scaled signal's power.
static std::vector<cf> qam(int mod, size_t n, double deg, double amp, double snr_db, unsigned seed) {
  const int lvl = 1 << (mod / 2);
  const double nrm = std::sqrt(2.0 * (lvl * lvl - 1) / 3.0);
  std::mt19937 rng(seed);
  std::normal_distribution<double> g(0.0, amp * std::sqrt(0.5 * std::pow(10.0, -snr_db / 10.0)));
  const std::complex<double> r = std::polar(amp, deg * M_PI / 180.0);
  std::vector<cf> v;
  for (size_t i = 0; i < n; ++i) {
    const std::complex<double> s((2.0 * (rng() % lvl) - (lvl - 1)) / nrm, (2.0 * (rng() % lvl) - (lvl - 1)) / nrm);
    const std::complex<double> y = s * r + std::complex<double>(g(rng), g(rng));
    v.emplace_back(static_cast<float>(y.real()), static_cast<float>(y.imag()));
  }
  return v;
}

int main() {
  // The slicer against known answers, inside the grid and far past its edges.
  {
    // 8.5 and 4.5 round to k == lvl, one past the top level: only the clamp at lvl - 1 catches them.
    const double cases[][3] = {{8, -100.0, -7}, {8, 100.0, 7}, {8, 8.5, 7}, {8, 7.9, 7}, {8, -7.9, -7},
                               {8, 6.1, 7},     {8, 5.9, 5},   {8, 0.2, 1}, {8, -0.2, -1}, {8, 2.1, 3},
                               {8, 1.9, 1},     {4, 100.0, 3}, {4, 4.5, 3}, {4, -100.0, -3}, {4, 2.1, 3},
                               {4, -1.9, -1}};
    bool ok = true;
    for (const auto& c : cases) ok = ok && houdini::qamSlice(c[1], static_cast<int>(c[0])) == c[2];
    check(ok, "qamSlice's known answers, the grid's edges included (mutations: the clamp at k > lvl, or no clamp, or "
              "no clamp below 0)");
  }
  // 64-QAM, 600 points, 2 degrees off and at an arbitrary level, 39 dB: the demo's sub-6 case.
  {
    auto a = qam(6, 600, 2.0, 0.37, 39.0, 1), b = a;
    unitRms(a);
    const double before = merDb(a, 6);
    check(before < 31.0, "64-QAM 2 deg off: unit rms alone reads under 31 dB (the test's impairment is real; mutation: no rotation in qam())");
    check(houdini::qamDecisionFit(b, 6), "64-QAM: the fit applies (mutation: gate on mod_ord 2 only)");
    const double after = merDb(b, 6);
    check(after > 37.5, "64-QAM 2 deg off at 39 dB: the fit reads above 37.5 dB (mutation: iters 0, or the gain's conj on the wrong side)");
    std::printf("     64-QAM: %.1f dB unit rms, %.1f dB fitted\n", before, after);
  }
  {
    auto b = qam(6, 600, -3.0, 2.5, 39.0, 2);
    houdini::qamDecisionFit(b, 6);
    check(merDb(b, 6) > 37.5, "64-QAM 3 deg the other way: fitted above 37.5 dB (mutation: the phase's sign flipped)");
  }
  // A noise-free 64-QAM sample whose power is 0.970 of the alphabet's (seed 2), as a
  // 600-point frame's is: unit rms puts it 1.5 % off the grid, the fit puts it on.
  {
    auto b = qam(6, 600, 0.0, 1.0, 200.0, 2), a = b;
    double pw = 0.0;
    for (const auto& x : b) pw += std::norm(x);
    pw /= b.size();
    unitRms(a);
    check(pw < 0.975 && merDb(a, 6) < 38.0,
          "a sample at 0.970 of the alphabet's power, unit rms: under 38 dB (the test's premise; mutation: a fixture "
          "seed whose sample sits at the alphabet's power, so unit rms alone is on the grid)");
    houdini::qamDecisionFit(b, 6);
    check(merDb(b, 6) > 60.0, "the same sample fitted: on the grid, above 60 dB (mutation: rescale to unit rms after the fit)");
    std::printf("     power %.3f: %.1f dB unit rms, %.1f dB fitted\n", pw, merDb(a, 6), merDb(b, 6));
  }
  // 64-QAM 8 degrees off, past what the blind estimate leaves (about 3.6 at most in
  // simulation): one fit's decisions err at the corners, the second fit's do not.
  {
    auto b = qam(6, 600, 8.0, 1.0, 39.0, 7), c = b;
    houdini::qamDecisionFit(c, 6, 1);
    houdini::qamDecisionFit(b, 6);
    check(merDb(c, 6) < 30.0 && merDb(b, 6) > 37.5,
          "64-QAM 8 deg off at 39 dB: under 30 dB after one fit, above 37.5 dB after the default two (mutation: "
          "the default iters 1)");
  }
  // 16-QAM, 5 degrees off at 35 dB.
  {
    auto a = qam(4, 600, 5.0, 1.0, 35.0, 3), b = a;
    unitRms(a);
    houdini::qamDecisionFit(b, 4);
    check(merDb(a, 4) < 22.0 && merDb(b, 4) > 33.5, "16-QAM 5 deg off at 35 dB: under 22 dB unit rms, above 33.5 dB fitted (mutation: 8 levels for mod 4)");
  }
  // QPSK and too few points are left as they are.
  {
    auto q = qam(2, 600, 4.0, 0.5, 30.0, 4), q0 = q;
    check(!houdini::qamDecisionFit(q, 2) && q == q0, "QPSK: not fitted, points unchanged (mutation: gate on mod_ord >= 2)");
    auto s = qam(6, 7, 1.0, 1.0, 40.0, 5), s0 = s;
    check(!houdini::qamDecisionFit(s, 6) && s == s0, "7 points: not fitted (mutation: drop the 8-point floor)");
    std::vector<cf> z(20, cf(0.0f, 0.0f));
    check(!houdini::qamDecisionFit(z, 6), "all-zero points: not fitted, no division by zero (mutation: drop the psum guard)");
  }
  // At 18 dB, 64-QAM decisions start to err: the fit must not make it worse than unit rms with no rotation.
  {
    auto a = qam(6, 600, 0.0, 1.0, 18.0, 6), b = a;
    unitRms(a);
    houdini::qamDecisionFit(b, 6);
    check(merDb(b, 6) >= merDb(a, 6) - 0.1 && merDb(b, 6) < 21.0, "64-QAM at 18 dB, no rotation: fitted no worse than unit rms and under 21 dB, so wrong decisions do not lift it far (mutation: send the decided grid points in place of the fitted ones)");
    std::printf("     64-QAM 18 dB: %.1f dB unit rms, %.1f dB fitted\n", merDb(a, 6), merDb(b, 6));
  }
  std::printf("%d failure(s)\n", fails);
  return fails ? 1 : 0;
}
