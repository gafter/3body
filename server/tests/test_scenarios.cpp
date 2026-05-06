// Copyright (c) 2026 3body project contributors.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>

#include "Scenarios.h"
#include "Simulation.h"

namespace s = threebody::scenarios;

TEST_CASE("All named scenarios produce nonzero bodies", "[scenarios]") {
  for (const auto& name : s::names()) {
    std::vector<threebody::Body> bs;
    REQUIRE(s::byName(name, 10, 1234, bs));
    REQUIRE(!bs.empty());
    // IDs must be unique.
    std::vector<std::uint32_t> ids;
    for (const auto& b : bs) ids.push_back(b.id);
    std::sort(ids.begin(), ids.end());
    REQUIRE(std::unique(ids.begin(), ids.end()) == ids.end());
    // Masses must be positive.
    for (const auto& b : bs) REQUIRE(b.mass > 0.0);
  }
}

TEST_CASE("Random scenario is reproducible from seed", "[scenarios][random]") {
  auto a = s::random(20, 42);
  auto b = s::random(20, 42);
  REQUIRE(a.size() == b.size());
  for (std::size_t i = 0; i < a.size(); ++i) {
    REQUIRE(a[i].mass == b[i].mass);
    REQUIRE(a[i].pos.x == b[i].pos.x);
    REQUIRE(a[i].pos.y == b[i].pos.y);
    REQUIRE(a[i].vel.x == b[i].vel.x);
    REQUIRE(a[i].vel.y == b[i].vel.y);
  }
  auto c = s::random(20, 43);
  bool anyDifferent = false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (a[i].pos.x != c[i].pos.x) { anyDifferent = true; break; }
  }
  REQUIRE(anyDifferent);
}

TEST_CASE("Figure-8 returns to its initial configuration after one period",
          "[scenarios][figure8]") {
  auto bs = s::figureEight();
  threebody::Simulation sim;
  sim.setBodies(bs);
  sim.setTolerances(1e-12, 1e-14);

  const auto d0 = sim.computeDiagnostics();

  // Period of the Chenciner-Montgomery figure-8 in these units.
  const double T = 6.32591398;
  sim.step(T);

  for (std::size_t i = 0; i < bs.size(); ++i) {
    REQUIRE_THAT(sim.bodies()[i].pos.x,
                 Catch::Matchers::WithinAbs(bs[i].pos.x, 1e-3));
    REQUIRE_THAT(sim.bodies()[i].pos.y,
                 Catch::Matchers::WithinAbs(bs[i].pos.y, 1e-3));
  }

  const auto d1 = sim.computeDiagnostics();
  REQUIRE(std::abs((d1.energy - d0.energy) / d0.energy) < 1e-9);
}

TEST_CASE("All scenarios start with COM at origin (or close to it)",
          "[scenarios][com]") {
  for (const auto& name : s::names()) {
    std::vector<threebody::Body> bs;
    REQUIRE(s::byName(name, 8, 7, bs));
    threebody::Vec2 c{};
    double m = 0.0;
    for (const auto& b : bs) {
      c += b.pos * b.mass;
      m += b.mass;
    }
    if (m > 0) {
      c = c / m;
      INFO("scenario=" << name << " com=(" << c.x << "," << c.y << ")");
      REQUIRE(c.norm() < 1e-9);
    }
  }
}
