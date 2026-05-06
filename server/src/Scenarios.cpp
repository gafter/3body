// Copyright (c) 2026 3body project contributors.
#include "Scenarios.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <random>
#include <stdexcept>

namespace threebody::scenarios {

namespace {

constexpr std::array<const char*, 12> kColors = {
    "#7ad7ff", "#ffa07a", "#9bff7a", "#ff7ad7", "#ffeb7a", "#7affd7",
    "#ff7a7a", "#b07aff", "#7aff9b", "#ff9b7a", "#7a9bff", "#d7ff7a",
};

const char* pickColor(std::size_t i) {
  return kColors[i % kColors.size()];
}

void assignIds(std::vector<Body>& bs) {
  for (std::uint32_t i = 0; i < bs.size(); ++i) {
    bs[i].id = i;
    bs[i].color = pickColor(i);
  }
}

// Subtract center-of-mass position and velocity.
void recenter(std::vector<Body>& bs) {
  if (bs.empty()) return;
  Vec2 c{};
  Vec2 p{};
  double m = 0.0;
  for (const auto& b : bs) {
    c += b.pos * b.mass;
    p += b.vel * b.mass;
    m += b.mass;
  }
  if (m == 0.0) return;
  const Vec2 cr = c / m;
  const Vec2 pv = p / m;
  for (auto& b : bs) {
    b.pos -= cr;
    b.vel -= pv;
  }
}

}  // namespace

std::vector<Body> random(int n, std::uint64_t seed) {
  if (n <= 0) return {};
  std::mt19937_64 rng(seed);

  // Log-uniform mass distribution in [0.5, 5].
  std::uniform_real_distribution<double> uMass(std::log(0.5), std::log(5.0));
  std::uniform_real_distribution<double> uPos(-50.0, 50.0);
  std::uniform_real_distribution<double> uPhase(0.0, 2.0 * std::numbers::pi);

  std::vector<Body> bs;
  bs.reserve(n);

  // Place bodies, rejecting any that land too close to an existing one.
  for (int i = 0; i < n; ++i) {
    Body b;
    b.mass = std::exp(uMass(rng));
    for (int attempt = 0; attempt < 200; ++attempt) {
      b.pos = {uPos(rng), uPos(rng)};
      bool ok = true;
      for (const auto& other : bs) {
        const double r = (b.pos - other.pos).norm();
        if (r < 2.0) { ok = false; break; }
      }
      if (ok) break;
    }
    bs.push_back(b);
  }

  // Compute virial-scale velocity from total mass and bounding scale.
  double totalMass = 0.0;
  for (const auto& b : bs) totalMass += b.mass;
  // sqrt(GM/R) characteristic speed; G=1; R ~ 50.
  const double vScale = std::sqrt(totalMass / 50.0);

  std::uniform_real_distribution<double> uMag(0.2 * vScale, 1.0 * vScale);
  for (auto& b : bs) {
    const double th = uPhase(rng);
    const double v = uMag(rng);
    b.vel = {v * std::cos(th), v * std::sin(th)};
  }

  assignIds(bs);
  recenter(bs);
  return bs;
}

std::vector<Body> plummerCluster(int n, std::uint64_t seed) {
  if (n <= 0) return {};
  std::mt19937_64 rng(seed);
  std::uniform_real_distribution<double> u(0.0, 1.0);

  // Plummer model with scale radius a = 10, total mass M = n.
  const double a = 10.0;
  const double totalMass = static_cast<double>(n);

  std::vector<Body> bs;
  bs.reserve(n);
  for (int i = 0; i < n; ++i) {
    Body b;
    b.mass = totalMass / n;

    // Sample radius from Plummer mass profile: r = a / sqrt(X^{-2/3} - 1)
    double X;
    do { X = u(rng); } while (X <= 1e-9 || X >= 1.0 - 1e-9);
    const double r = a / std::sqrt(std::pow(X, -2.0 / 3.0) - 1.0);
    const double th = 2.0 * std::numbers::pi * u(rng);
    b.pos = {r * std::cos(th), r * std::sin(th)};

    // Sample speed from Plummer velocity DF (rejection in q = v/v_e).
    const double v_e = std::sqrt(2.0 * totalMass / std::sqrt(r * r + a * a));
    double q;
    while (true) {
      q = u(rng);
      const double g = q * q * std::pow(1.0 - q * q, 3.5);
      if (u(rng) * 0.1 <= g) break;  // 0.1 is an upper envelope for g(q)
    }
    const double v = q * v_e;
    const double vth = 2.0 * std::numbers::pi * u(rng);
    b.vel = {v * std::cos(vth), v * std::sin(vth)};

    bs.push_back(b);
  }

  assignIds(bs);
  recenter(bs);
  return bs;
}

std::vector<Body> figureEight() {
  // Chenciner-Montgomery initial conditions (Moore 1993; Chenciner-Montgomery 2000).
  // 3 equal masses m=1, period T ~= 6.32591398... in units where G = 1.
  std::vector<Body> bs(3);
  for (auto& b : bs) b.mass = 1.0;

  bs[0].pos = { 0.97000436, -0.24308753};
  bs[1].pos = {-0.97000436,  0.24308753};
  bs[2].pos = { 0.0,         0.0};

  bs[0].vel = { 0.466203685,  0.43236573};
  bs[1].vel = { 0.466203685,  0.43236573};
  bs[2].vel = {-0.93240737,  -0.86473146};

  assignIds(bs);
  recenter(bs);
  return bs;
}

std::vector<Body> binaryPlanet() {
  // Two equal-mass stars in a tight circular binary, plus a small planet
  // at a wider orbit.
  std::vector<Body> bs(3);
  bs[0].mass = 1.0;
  bs[1].mass = 1.0;
  bs[2].mass = 1e-3;

  // Binary: separation 2, so each star is at radius 1 from COM. v = sqrt(M/4r) but
  // for two equal masses orbiting their COM with separation d, each at d/2:
  // mutual force = m^2 / d^2; orbital v = sqrt(m / (2d)) ... easier:
  // orbital period for equal binary at separation d: T = 2*pi*sqrt(d^3/(2m))
  // Each star moves at v = pi*d/T = sqrt(m/(2d)).
  const double d = 2.0;
  const double m = 1.0;
  const double v = std::sqrt(m / (2.0 * d));

  bs[0].pos = { 1.0, 0.0};
  bs[0].vel = { 0.0,  v};
  bs[1].pos = {-1.0, 0.0};
  bs[1].vel = { 0.0, -v};

  // Planet at radius R from COM, orbit speed sqrt(M_total / R) ignoring binary.
  const double R = 30.0;
  const double M = bs[0].mass + bs[1].mass;
  const double vp = std::sqrt(M / R);
  bs[2].pos = {R, 0.0};
  bs[2].vel = {0.0, vp};

  assignIds(bs);
  recenter(bs);
  return bs;
}

std::vector<Body> lagrangeTriangle() {
  // 3 equal masses at vertices of an equilateral triangle, side L,
  // each in a circular orbit at radius L/sqrt(3) about the COM.
  // Net inward gravitational force on one body equals m*omega^2*r where
  // r = L/sqrt(3). Net force magnitude = sqrt(3) * m^2 / L^2.
  // omega = sqrt(3 m / L^3) -> v = omega * r = sqrt(m/L) * 1.
  std::vector<Body> bs(3);
  for (auto& b : bs) b.mass = 1.0;

  const double L = 10.0;
  const double r = L / std::sqrt(3.0);
  const double m = 1.0;
  const double v = std::sqrt(m / L);  // tangential speed

  for (int i = 0; i < 3; ++i) {
    const double th = i * (2.0 * std::numbers::pi / 3.0) + std::numbers::pi / 2.0;
    bs[i].pos = {r * std::cos(th), r * std::sin(th)};
    // Velocity perpendicular to position, magnitude v.
    bs[i].vel = {-v * std::sin(th), v * std::cos(th)};
  }

  assignIds(bs);
  recenter(bs);
  return bs;
}

std::vector<Body> pythagorean() {
  // Burrau (1913) / Szebehely-Peters (1967) initial conditions.
  // Masses 3, 4, 5 placed at vertices of a 3-4-5 right triangle, each at
  // the vertex opposite the side whose length equals their mass.
  std::vector<Body> bs(3);
  bs[0].mass = 3.0;
  bs[1].mass = 4.0;
  bs[2].mass = 5.0;

  // Side lengths 3, 4, 5 -> mass at vertex opposite to the matching side.
  // Place on a comfortable scale.
  const double s = 3.0;
  bs[0].pos = { 1.0 * s,  3.0 * s};   // opposite side of length 3
  bs[1].pos = {-2.0 * s, -1.0 * s};   // opposite side of length 4
  bs[2].pos = { 1.0 * s, -1.0 * s};   // opposite side of length 5

  // All velocities zero.
  for (auto& b : bs) b.vel = {0.0, 0.0};

  assignIds(bs);
  recenter(bs);
  return bs;
}

std::vector<Body> solarSystemLike() {
  // A heavy central body and several planets on roughly circular orbits.
  std::vector<Body> bs;
  bs.reserve(6);

  Body sun;
  sun.mass = 100.0;
  sun.pos = {0, 0};
  sun.vel = {0, 0};
  bs.push_back(sun);

  // Planets at increasing radii.
  const std::array<double, 5> radii = {5.0, 10.0, 18.0, 30.0, 50.0};
  const std::array<double, 5> masses = {0.1, 0.3, 1.0, 0.4, 0.2};
  const double M = sun.mass;
  for (std::size_t i = 0; i < radii.size(); ++i) {
    Body p;
    p.mass = masses[i];
    const double r = radii[i];
    const double v = std::sqrt(M / r);
    const double th = i * (2.0 * std::numbers::pi / radii.size());
    p.pos = {r * std::cos(th), r * std::sin(th)};
    p.vel = {-v * std::sin(th), v * std::cos(th)};
    bs.push_back(p);
  }

  assignIds(bs);
  recenter(bs);
  return bs;
}

const std::vector<std::string>& names() {
  static const std::vector<std::string> n = {
      "random", "figure8", "binaryPlanet", "lagrangeTriangle",
      "pythagorean", "solarSystemLike", "plummerCluster",
  };
  return n;
}

bool byName(const std::string& name,
            int n,
            std::uint64_t seed,
            std::vector<Body>& out) {
  if (name == "random") {
    out = random(n, seed);
    return true;
  }
  if (name == "plummerCluster") {
    out = plummerCluster(n, seed);
    return true;
  }
  if (name == "figure8") {
    out = figureEight();
    return true;
  }
  if (name == "binaryPlanet") {
    out = binaryPlanet();
    return true;
  }
  if (name == "lagrangeTriangle") {
    out = lagrangeTriangle();
    return true;
  }
  if (name == "pythagorean") {
    out = pythagorean();
    return true;
  }
  if (name == "solarSystemLike") {
    out = solarSystemLike();
    return true;
  }
  return false;
}

}  // namespace threebody::scenarios
