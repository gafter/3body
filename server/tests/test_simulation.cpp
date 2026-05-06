// Copyright (c) 2026 3body project contributors.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>
#include <vector>

#include "Simulation.h"

using threebody::Body;
using threebody::Simulation;
using threebody::Vec2;

// Two equal masses in a circular orbit of separation 2 (so each at radius 1
// from COM). Period: T = 2*pi*sqrt(d^3/(2m)). Integrate one period; verify
// each body returns to its starting position.
TEST_CASE("Two-body circular binary returns to start after one period",
          "[simulation][kepler]") {
  Simulation sim;
  std::vector<Body> bs(2);
  bs[0].mass = 1.0;
  bs[0].pos = { 1.0, 0.0};
  // For equal binary, each orbits at v = sqrt(m / (2d)), d = 2.
  const double v = std::sqrt(1.0 / 4.0);  // = 0.5
  bs[0].vel = {0.0,  v};
  bs[1].mass = 1.0;
  bs[1].pos = {-1.0, 0.0};
  bs[1].vel = {0.0, -v};
  sim.setBodies(bs);
  sim.setTolerances(1e-11, 1e-13);

  const double d = 2.0;
  const double m = 1.0;
  const double T = 2.0 * std::numbers::pi * std::sqrt(d * d * d / (2.0 * m));

  const auto d0 = sim.computeDiagnostics();

  sim.step(T);

  REQUIRE_THAT(sim.bodies()[0].pos.x, Catch::Matchers::WithinAbs( 1.0, 1e-6));
  REQUIRE_THAT(sim.bodies()[0].pos.y, Catch::Matchers::WithinAbs( 0.0, 1e-6));
  REQUIRE_THAT(sim.bodies()[1].pos.x, Catch::Matchers::WithinAbs(-1.0, 1e-6));
  REQUIRE_THAT(sim.bodies()[1].pos.y, Catch::Matchers::WithinAbs( 0.0, 1e-6));

  const auto d1 = sim.computeDiagnostics();
  REQUIRE(std::abs((d1.energy - d0.energy) / d0.energy) < 1e-9);
  REQUIRE(std::abs(d1.angMom - d0.angMom) < 1e-9);
}

TEST_CASE("DOPRI5 conserves E and L on equal-mass Lagrange triangle",
          "[simulation][lagrange]") {
  // Build the equilateral configuration directly here so the test is
  // independent of Scenarios.
  Simulation sim;
  std::vector<Body> bs(3);
  const double L = 10.0;
  const double r = L / std::sqrt(3.0);
  const double m = 1.0;
  const double v = std::sqrt(m / L);
  for (int i = 0; i < 3; ++i) {
    bs[i].mass = m;
    const double th = i * (2.0 * std::numbers::pi / 3.0);
    bs[i].pos = { r * std::cos(th), r * std::sin(th)};
    bs[i].vel = {-v * std::sin(th), v * std::cos(th)};
  }
  sim.setBodies(bs);
  sim.setTolerances(1e-11, 1e-13);

  const auto d0 = sim.computeDiagnostics();

  // T = 2 pi r / v. The equal-mass equilateral configuration is linearly
  // unstable (it requires a mass ratio > ~24.96 to be stable), so we keep
  // the integration window moderate.
  const double T = 2.0 * std::numbers::pi * r / v;
  sim.step(10.0 * T);

  const auto d1 = sim.computeDiagnostics();

  INFO("dE/E = " << (d1.energy - d0.energy) / d0.energy);
  INFO("dL/L = " << (d1.angMom - d0.angMom) / d0.angMom);

  // E and L are integrals of motion regardless of the (linearly unstable)
  // configuration drift, so they should be conserved by the integrator.
  REQUIRE(std::abs((d1.energy - d0.energy) / d0.energy) < 1e-9);
  REQUIRE(std::abs((d1.angMom - d0.angMom) / d0.angMom) < 1e-9);
}

TEST_CASE("Adding/removing/editing bodies works", "[simulation][api]") {
  Simulation sim;
  std::vector<Body> bs(2);
  bs[0].mass = 1.0;
  bs[0].pos = {1, 0};
  bs[1].mass = 1.0;
  bs[1].pos = {-1, 0};
  sim.setBodies(bs);

  REQUIRE(sim.bodies().size() == 2);

  Body extra;
  extra.mass = 0.5;
  extra.pos = {0, 5};
  const auto id = sim.addBody(extra);
  REQUIRE(sim.bodies().size() == 3);
  REQUIRE(id == 2);

  REQUIRE(sim.editBody(0, std::nullopt, std::nullopt, std::nullopt, 0.1, std::nullopt));
  REQUIRE(sim.bodies()[0].vel.x == 0.1);

  REQUIRE_FALSE(sim.editBody(999, 1.0, std::nullopt, std::nullopt, std::nullopt, std::nullopt));

  REQUIRE(sim.removeBody(id));
  REQUIRE(sim.bodies().size() == 2);
  REQUIRE_FALSE(sim.removeBody(999));
}
