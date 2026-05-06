// Copyright (c) 2026 3body project contributors.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Body.h"
#include "Integrator.h"

namespace threebody {

struct Diagnostics {
  double kinetic = 0.0;
  double potential = 0.0;
  double energy = 0.0;     // K + U
  double angMom = 0.0;     // L_z = sum m_i (x_i v_y - y_i v_x)
  Vec2 com{};              // center of mass (mass-weighted)
  Vec2 comVel{};           // center-of-mass velocity
};

// Newtonian point-mass gravity, G = 1, no softening, no collisions.
class Simulation {
 public:
  Simulation();

  // Replace all bodies. IDs are reassigned 0..n-1 unless caller already set them
  // and `keepIds` is true.
  void setBodies(std::vector<Body> bodies, bool keepIds = false);

  // Insert a body; returns its new id.
  std::uint32_t addBody(const Body& b);

  // Modify an existing body. Returns false if no such id.
  bool removeBody(std::uint32_t id);
  bool editBody(std::uint32_t id,
                std::optional<double> mass,
                std::optional<double> x,
                std::optional<double> y,
                std::optional<double> vx,
                std::optional<double> vy);

  // Advance the simulation by `dtSim` simulation seconds. Internal adaptive
  // sub-steps. Returns the number of accepted DOPRI5 steps taken.
  long step(double dtSim);

  // Read-only access.
  const std::vector<Body>& bodies() const { return bodies_; }
  double time() const { return t_; }
  double lastDt() const { return integrator_->stats().lastDt; }
  long acceptedSteps() const { return integrator_->stats().acceptedSteps; }
  long rejectedSteps() const { return integrator_->stats().rejectedSteps; }

  Diagnostics computeDiagnostics() const;

  // Subtract center-of-mass velocity from all bodies. Useful right after
  // initialization so the system stays centered in the view.
  void zeroCenterOfMassVelocity();

  // Translate all bodies so center of mass is at origin.
  void centerOnCenterOfMass();

  // Reset integrator stats and step size; bodies & time unchanged.
  void resetIntegratorState();

  // Tolerances passed to the integrator.
  void setTolerances(double rtol, double atol);

 private:
  std::vector<Body> bodies_;
  double t_ = 0.0;
  std::uint32_t nextId_ = 0;

  // The integrator works on a flat state vector y of size 4*N
  // y = [x_0, y_0, x_1, y_1, ..., vx_0, vy_0, vx_1, vy_1, ...]
  // (positions block, then velocities block).
  std::unique_ptr<Dopri5> integrator_;
  std::vector<double> stateBuf_;

  void rebuildIntegrator();
  void packState(std::vector<double>& y) const;
  void unpackState(const std::vector<double>& y);
  void computeAccel(const std::vector<double>& y,
                    std::vector<double>& dydt) const;

  Dopri5::Options opts_{};
};

}  // namespace threebody
