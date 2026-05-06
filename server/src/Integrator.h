// Copyright (c) 2026 3body project contributors.
#pragma once

#include <functional>
#include <vector>

namespace threebody {

// Adaptive Dormand-Prince RK5(4) integrator with PI step-size control.
// State is a flat std::vector<double>; the user provides the right-hand side
// f(t, y) -> dy/dt of matching length.
class Dopri5 {
 public:
  using Rhs = std::function<void(double t,
                                 const std::vector<double>& y,
                                 std::vector<double>& dydt)>;

  struct Options {
    double rtol = 1e-9;        // relative tolerance
    double atol = 1e-12;       // absolute tolerance
    double safety = 0.9;       // safety factor for step adjustment
    double minScale = 0.2;     // minimum factor by which h can shrink in one step
    double maxScale = 5.0;     // maximum factor by which h can grow in one step
    double hMin = 1e-14;       // minimum allowed |h|; below this we throw
    double hMax = 1e6;         // maximum allowed |h|
    int maxRejections = 50;    // max consecutive rejected steps before giving up
  };

  struct Stats {
    long acceptedSteps = 0;
    long rejectedSteps = 0;
    long rhsEvals = 0;
    double lastDt = 0.0;
  };

  Dopri5(Rhs rhs, std::size_t dim);
  Dopri5(Rhs rhs, std::size_t dim, Options opts);

  // Integrate from current state at time `t` to time `tEnd`. The internal
  // step size is preserved between calls.
  // Returns the final time (which equals tEnd on success).
  double integrate(double t, double tEnd, std::vector<double>& y);

  void setStepSize(double h) { h_ = h; }
  double stepSize() const { return h_; }

  const Stats& stats() const { return stats_; }
  void resetStats() { stats_ = {}; errPrev_ = 1.0; }

 private:
  Rhs rhs_;
  std::size_t dim_;
  Options opts_;
  Stats stats_;

  double h_ = 1e-3;        // current step size
  double errPrev_ = 1.0;   // for PI controller

  // Scratch buffers; sized to dim_ in constructor.
  std::vector<double> k1_, k2_, k3_, k4_, k5_, k6_, k7_;
  std::vector<double> yTmp_, yNew_, yErr_;

  // One adaptive step; returns true if step was accepted.
  bool tryStep(double t, std::vector<double>& y, double hAttempt,
               double& errNorm);
};

}  // namespace threebody
