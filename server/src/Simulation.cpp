// Copyright (c) 2026 3body project contributors.
#include "Simulation.h"

#include <algorithm>
#include <cmath>

namespace threebody {

Simulation::Simulation() {
  rebuildIntegrator();
}

void Simulation::setBodies(std::vector<Body> bodies, bool keepIds) {
  bodies_ = std::move(bodies);
  if (!keepIds) {
    for (std::uint32_t i = 0; i < bodies_.size(); ++i) {
      bodies_[i].id = i;
    }
  }
  nextId_ = 0;
  for (const auto& b : bodies_) {
    nextId_ = std::max(nextId_, b.id + 1);
  }
  t_ = 0.0;
  rebuildIntegrator();
}

std::uint32_t Simulation::addBody(const Body& bIn) {
  Body b = bIn;
  b.id = nextId_++;
  bodies_.push_back(b);
  rebuildIntegrator();
  return b.id;
}

bool Simulation::removeBody(std::uint32_t id) {
  auto it = std::find_if(bodies_.begin(), bodies_.end(),
                         [&](const Body& b) { return b.id == id; });
  if (it == bodies_.end()) return false;
  bodies_.erase(it);
  rebuildIntegrator();
  return true;
}

bool Simulation::editBody(std::uint32_t id,
                          std::optional<double> mass,
                          std::optional<double> x,
                          std::optional<double> y,
                          std::optional<double> vx,
                          std::optional<double> vy) {
  auto it = std::find_if(bodies_.begin(), bodies_.end(),
                         [&](const Body& b) { return b.id == id; });
  if (it == bodies_.end()) return false;
  if (mass) it->mass = *mass;
  if (x) it->pos.x = *x;
  if (y) it->pos.y = *y;
  if (vx) it->vel.x = *vx;
  if (vy) it->vel.y = *vy;
  // Editing perturbs state; reset adaptive step size.
  integrator_->setStepSize(0.0);
  integrator_->resetStats();
  return true;
}

void Simulation::setTolerances(double rtol, double atol) {
  opts_.rtol = rtol;
  opts_.atol = atol;
  rebuildIntegrator();
}

void Simulation::resetIntegratorState() {
  integrator_->setStepSize(0.0);
  integrator_->resetStats();
}

void Simulation::packState(std::vector<double>& y) const {
  const std::size_t n = bodies_.size();
  y.resize(4 * n);
  for (std::size_t i = 0; i < n; ++i) {
    y[2 * i + 0] = bodies_[i].pos.x;
    y[2 * i + 1] = bodies_[i].pos.y;
    y[2 * n + 2 * i + 0] = bodies_[i].vel.x;
    y[2 * n + 2 * i + 1] = bodies_[i].vel.y;
  }
}

void Simulation::unpackState(const std::vector<double>& y) {
  const std::size_t n = bodies_.size();
  for (std::size_t i = 0; i < n; ++i) {
    bodies_[i].pos.x = y[2 * i + 0];
    bodies_[i].pos.y = y[2 * i + 1];
    bodies_[i].vel.x = y[2 * n + 2 * i + 0];
    bodies_[i].vel.y = y[2 * n + 2 * i + 1];
  }
}

void Simulation::computeAccel(const std::vector<double>& y,
                              std::vector<double>& dydt) const {
  const std::size_t n = bodies_.size();
  dydt.assign(4 * n, 0.0);

  // dpos/dt = vel
  for (std::size_t i = 0; i < n; ++i) {
    dydt[2 * i + 0] = y[2 * n + 2 * i + 0];
    dydt[2 * i + 1] = y[2 * n + 2 * i + 1];
  }

  // dvel/dt = sum_{j != i} G m_j (r_j - r_i) / |r_j - r_i|^3
  // G = 1.
  for (std::size_t i = 0; i < n; ++i) {
    double ax = 0.0;
    double ay = 0.0;
    const double xi = y[2 * i + 0];
    const double yi = y[2 * i + 1];
    for (std::size_t j = 0; j < n; ++j) {
      if (i == j) continue;
      const double dx = y[2 * j + 0] - xi;
      const double dy = y[2 * j + 1] - yi;
      const double r2 = dx * dx + dy * dy;
      const double r = std::sqrt(r2);
      const double inv_r3 = 1.0 / (r2 * r);
      const double f = bodies_[j].mass * inv_r3;
      ax += f * dx;
      ay += f * dy;
    }
    dydt[2 * n + 2 * i + 0] = ax;
    dydt[2 * n + 2 * i + 1] = ay;
  }
}

void Simulation::rebuildIntegrator() {
  const std::size_t n = bodies_.size();
  const std::size_t dim = 4 * n;
  // The RHS captures `this` so it can read masses; integrator state is just
  // positions and velocities.
  auto rhs = [this](double /*t*/, const std::vector<double>& y,
                    std::vector<double>& dydt) {
    computeAccel(y, dydt);
  };
  integrator_ = std::make_unique<Dopri5>(rhs, dim, opts_);
}

long Simulation::step(double dtSim) {
  if (bodies_.empty() || dtSim <= 0.0) return 0;

  packState(stateBuf_);
  const long stepsBefore = integrator_->stats().acceptedSteps;
  t_ = integrator_->integrate(t_, t_ + dtSim, stateBuf_);
  unpackState(stateBuf_);
  return integrator_->stats().acceptedSteps - stepsBefore;
}

Diagnostics Simulation::computeDiagnostics() const {
  Diagnostics d;
  const std::size_t n = bodies_.size();
  if (n == 0) return d;

  double totalMass = 0.0;
  for (const auto& b : bodies_) {
    d.kinetic += 0.5 * b.mass * b.vel.normSquared();
    d.angMom += b.mass * (b.pos.x * b.vel.y - b.pos.y * b.vel.x);
    d.com += b.pos * b.mass;
    d.comVel += b.vel * b.mass;
    totalMass += b.mass;
  }
  if (totalMass > 0.0) {
    d.com = d.com / totalMass;
    d.comVel = d.comVel / totalMass;
  }
  for (std::size_t i = 0; i < n; ++i) {
    for (std::size_t j = i + 1; j < n; ++j) {
      const Vec2 dr = bodies_[j].pos - bodies_[i].pos;
      const double r = dr.norm();
      if (r > 0.0) {
        d.potential -= bodies_[i].mass * bodies_[j].mass / r;
      }
    }
  }
  d.energy = d.kinetic + d.potential;
  return d;
}

void Simulation::zeroCenterOfMassVelocity() {
  if (bodies_.empty()) return;
  Vec2 p{};
  double m = 0.0;
  for (const auto& b : bodies_) {
    p += b.vel * b.mass;
    m += b.mass;
  }
  if (m == 0.0) return;
  const Vec2 v = p / m;
  for (auto& b : bodies_) {
    b.vel -= v;
  }
}

void Simulation::centerOnCenterOfMass() {
  if (bodies_.empty()) return;
  Vec2 c{};
  double m = 0.0;
  for (const auto& b : bodies_) {
    c += b.pos * b.mass;
    m += b.mass;
  }
  if (m == 0.0) return;
  const Vec2 r = c / m;
  for (auto& b : bodies_) {
    b.pos -= r;
  }
}

}  // namespace threebody
