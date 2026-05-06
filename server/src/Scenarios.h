// Copyright (c) 2026 3body project contributors.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Body.h"

namespace threebody {

// Built-in initial conditions.
//
// All scenarios return bodies in natural units with G = 1.
// Center of mass is placed at origin and total momentum is zero (where the
// formulation allows it). IDs are assigned 0..n-1.
namespace scenarios {

// Random scenario: n bodies with random positions in a [-50,50]^2 box,
// masses sampled log-uniformly in [0.5, 5], velocities scaled to roughly
// virial. Reproducible given the same seed.
std::vector<Body> random(int n, std::uint64_t seed);

// Plummer-model star cluster (n bodies). Looks like a small globular cluster.
std::vector<Body> plummerCluster(int n, std::uint64_t seed);

// Chenciner-Montgomery figure-eight choreography. 3 equal masses on a single
// closed orbit shaped like a figure 8.
std::vector<Body> figureEight();

// Two close stars (mass 1 each) in a circular binary orbit, plus a far
// planet (mass ~1e-3) on a wide circular orbit around the binary's COM.
std::vector<Body> binaryPlanet();

// Three equal masses at the vertices of an equilateral triangle, each in a
// circular orbit about the COM. This is an exact rotating equilibrium of
// the 3-body problem.
std::vector<Body> lagrangeTriangle();

// Pythagorean three-body problem: three masses 3, 4, 5 at the vertices of
// a 3-4-5 right triangle, each placed opposite the side bearing its mass,
// initial velocities zero. Famously chaotic; one body usually escapes
// after several close encounters.
std::vector<Body> pythagorean();

// Solar-system-like demo: a heavy "sun" at the center with several planets
// in roughly circular orbits.
std::vector<Body> solarSystemLike();

// Returns true and writes a scenario into `out` for any name above; or
// false if the name is unknown.
//
// The optional `n` and `seed` arguments are used only by scenarios that take
// them (random, plummerCluster). They are ignored otherwise.
bool byName(const std::string& name,
            int n,
            std::uint64_t seed,
            std::vector<Body>& out);

// Convenience: list of names in stable order, suitable for populating a UI
// dropdown.
const std::vector<std::string>& names();

}  // namespace scenarios
}  // namespace threebody
