// Copyright (c) 2026 3body project contributors.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>
#include <vector>

#include "Integrator.h"

using threebody::Dopri5;

// d/dt [x; v] = [v; -omega^2 x] is a simple harmonic oscillator with known
// closed-form solution. Energy E = 0.5*v^2 + 0.5*omega^2*x^2 is conserved.
TEST_CASE("DOPRI5(4) integrates SHO with high accuracy", "[integrator]") {
  const double omega = 1.5;
  const double omegaSq = omega * omega;

  auto rhs = [&](double, const std::vector<double>& y,
                 std::vector<double>& dydt) {
    dydt.resize(2);
    dydt[0] = y[1];
    dydt[1] = -omegaSq * y[0];
  };

  Dopri5::Options opts;
  opts.rtol = 1e-12;
  opts.atol = 1e-14;
  Dopri5 ig(rhs, 2, opts);

  std::vector<double> y = {1.0, 0.0};
  const double tEnd = 20.0 * 2.0 * std::numbers::pi / omega;  // 20 periods
  ig.integrate(0.0, tEnd, y);

  // After an integer number of periods, state should be back to (1, 0).
  REQUIRE_THAT(y[0], Catch::Matchers::WithinAbs(1.0, 1e-8));
  REQUIRE_THAT(y[1], Catch::Matchers::WithinAbs(0.0, 1e-8));

  INFO("accepted=" << ig.stats().acceptedSteps
                   << " rejected=" << ig.stats().rejectedSteps);
  REQUIRE(ig.stats().acceptedSteps > 0);
}

// 2-body Kepler orbit with G = 1, central mass = 1 + planet mass = 1e-6.
// Integrate over many orbits and verify total energy and angular momentum
// drift is small.
TEST_CASE("DOPRI5(4) conserves energy in Kepler orbit", "[integrator][kepler]") {
  // Reduced 1-body problem: a particle of negligible mass orbits a fixed
  // point of mass M = 1 in a circular orbit of radius r.
  const double M = 1.0;
  const double r = 1.0;
  const double v = std::sqrt(M / r);

  auto rhs = [&](double, const std::vector<double>& y,
                 std::vector<double>& dydt) {
    dydt.resize(4);
    const double x = y[0];
    const double yc = y[1];
    const double rr = std::sqrt(x * x + yc * yc);
    const double a = -M / (rr * rr * rr);
    dydt[0] = y[2];
    dydt[1] = y[3];
    dydt[2] = a * x;
    dydt[3] = a * yc;
  };

  Dopri5::Options opts;
  opts.rtol = 1e-11;
  opts.atol = 1e-13;
  Dopri5 ig(rhs, 4, opts);

  std::vector<double> y = {r, 0.0, 0.0, v};

  auto energy = [&](const std::vector<double>& s) {
    const double rr = std::sqrt(s[0] * s[0] + s[1] * s[1]);
    return 0.5 * (s[2] * s[2] + s[3] * s[3]) - M / rr;
  };
  auto angMom = [&](const std::vector<double>& s) {
    return s[0] * s[3] - s[1] * s[2];
  };

  const double e0 = energy(y);
  const double l0 = angMom(y);

  const double T = 2.0 * std::numbers::pi * std::sqrt(r * r * r / M);
  ig.integrate(0.0, 100.0 * T, y);

  const double e1 = energy(y);
  const double l1 = angMom(y);

  INFO("dE/E = " << (e1 - e0) / std::abs(e0)
                 << "  dL/L = " << (l1 - l0) / std::abs(l0));

  REQUIRE(std::abs((e1 - e0) / e0) < 1e-9);
  REQUIRE(std::abs((l1 - l0) / l0) < 1e-9);

  // Should land back near starting position after integer orbits.
  REQUIRE_THAT(y[0], Catch::Matchers::WithinAbs(r, 1e-5));
  REQUIRE_THAT(y[1], Catch::Matchers::WithinAbs(0.0, 1e-5));
}

// Rough convergence sanity check: tighter tolerance gives smaller error.
TEST_CASE("DOPRI5(4) error decreases with tighter tolerance", "[integrator]") {
  auto rhs = [&](double, const std::vector<double>& y,
                 std::vector<double>& dydt) {
    dydt.resize(2);
    dydt[0] = y[1];
    dydt[1] = -y[0];
  };

  std::vector<double> errs;
  for (double rtol : {1e-4, 1e-7, 1e-10}) {
    Dopri5::Options opts;
    opts.rtol = rtol;
    opts.atol = rtol * 1e-3;
    Dopri5 ig(rhs, 2, opts);
    std::vector<double> y = {1.0, 0.0};
    const double tEnd = 50.0;
    ig.integrate(0.0, tEnd, y);
    // Reference: SHO of unit omega; closed-form.
    const double xRef = std::cos(tEnd);
    const double vRef = -std::sin(tEnd);
    const double err = std::sqrt((y[0] - xRef) * (y[0] - xRef) +
                                 (y[1] - vRef) * (y[1] - vRef));
    errs.push_back(err);
  }
  // Tighter tolerance should produce smaller error.
  REQUIRE(errs[0] > errs[1]);
  REQUIRE(errs[1] > errs[2]);
}
