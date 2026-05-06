// Copyright (c) 2026 3body project contributors.
#include "Integrator.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace threebody {

namespace {

// Dormand-Prince RK5(4) Butcher tableau (FSAL). Coefficients per Hairer,
// Norsett & Wanner, "Solving Ordinary Differential Equations I", 2nd ed.
constexpr double c2 = 1.0 / 5.0;
constexpr double c3 = 3.0 / 10.0;
constexpr double c4 = 4.0 / 5.0;
constexpr double c5 = 8.0 / 9.0;
// c6 = c7 = 1

constexpr double a21 = 1.0 / 5.0;

constexpr double a31 = 3.0 / 40.0;
constexpr double a32 = 9.0 / 40.0;

constexpr double a41 = 44.0 / 45.0;
constexpr double a42 = -56.0 / 15.0;
constexpr double a43 = 32.0 / 9.0;

constexpr double a51 = 19372.0 / 6561.0;
constexpr double a52 = -25360.0 / 2187.0;
constexpr double a53 = 64448.0 / 6561.0;
constexpr double a54 = -212.0 / 729.0;

constexpr double a61 = 9017.0 / 3168.0;
constexpr double a62 = -355.0 / 33.0;
constexpr double a63 = 46732.0 / 5247.0;
constexpr double a64 = 49.0 / 176.0;
constexpr double a65 = -5103.0 / 18656.0;

constexpr double a71 = 35.0 / 384.0;
constexpr double a72 = 0.0;
constexpr double a73 = 500.0 / 1113.0;
constexpr double a74 = 125.0 / 192.0;
constexpr double a75 = -2187.0 / 6784.0;
constexpr double a76 = 11.0 / 84.0;

// 5th-order solution weights b == a7*
constexpr double b1 = 35.0 / 384.0;
constexpr double b3 = 500.0 / 1113.0;
constexpr double b4 = 125.0 / 192.0;
constexpr double b5 = -2187.0 / 6784.0;
constexpr double b6 = 11.0 / 84.0;

// Difference between 5th-order b and 4th-order b-hat for error estimate.
// e_i = b_i - bHat_i
constexpr double e1 = 71.0 / 57600.0;
constexpr double e3 = -71.0 / 16695.0;
constexpr double e4 = 71.0 / 1920.0;
constexpr double e5 = -17253.0 / 339200.0;
constexpr double e6 = 22.0 / 525.0;
constexpr double e7 = -1.0 / 40.0;

}  // namespace

Dopri5::Dopri5(Rhs rhs, std::size_t dim)
    : Dopri5(std::move(rhs), dim, Options{}) {}

Dopri5::Dopri5(Rhs rhs, std::size_t dim, Options opts)
    : rhs_(std::move(rhs)),
      dim_(dim),
      opts_(opts),
      k1_(dim),
      k2_(dim),
      k3_(dim),
      k4_(dim),
      k5_(dim),
      k6_(dim),
      k7_(dim),
      yTmp_(dim),
      yNew_(dim),
      yErr_(dim) {}

bool Dopri5::tryStep(double t, std::vector<double>& y, double h,
                     double& errNorm) {
  const std::size_t n = dim_;

  rhs_(t, y, k1_);
  ++stats_.rhsEvals;

  for (std::size_t i = 0; i < n; ++i) {
    yTmp_[i] = y[i] + h * a21 * k1_[i];
  }
  rhs_(t + c2 * h, yTmp_, k2_);
  ++stats_.rhsEvals;

  for (std::size_t i = 0; i < n; ++i) {
    yTmp_[i] = y[i] + h * (a31 * k1_[i] + a32 * k2_[i]);
  }
  rhs_(t + c3 * h, yTmp_, k3_);
  ++stats_.rhsEvals;

  for (std::size_t i = 0; i < n; ++i) {
    yTmp_[i] = y[i] + h * (a41 * k1_[i] + a42 * k2_[i] + a43 * k3_[i]);
  }
  rhs_(t + c4 * h, yTmp_, k4_);
  ++stats_.rhsEvals;

  for (std::size_t i = 0; i < n; ++i) {
    yTmp_[i] = y[i] + h * (a51 * k1_[i] + a52 * k2_[i] + a53 * k3_[i] +
                           a54 * k4_[i]);
  }
  rhs_(t + c5 * h, yTmp_, k5_);
  ++stats_.rhsEvals;

  for (std::size_t i = 0; i < n; ++i) {
    yTmp_[i] = y[i] + h * (a61 * k1_[i] + a62 * k2_[i] + a63 * k3_[i] +
                           a64 * k4_[i] + a65 * k5_[i]);
  }
  rhs_(t + h, yTmp_, k6_);
  ++stats_.rhsEvals;

  // 5th-order solution.
  for (std::size_t i = 0; i < n; ++i) {
    yNew_[i] = y[i] + h * (b1 * k1_[i] + b3 * k3_[i] + b4 * k4_[i] +
                           b5 * k5_[i] + b6 * k6_[i]);
  }

  // k7 = f(t+h, yNew); needed for FSAL and error estimate.
  rhs_(t + h, yNew_, k7_);
  ++stats_.rhsEvals;

  // Error estimate y - yhat.
  for (std::size_t i = 0; i < n; ++i) {
    yErr_[i] = h * (e1 * k1_[i] + e3 * k3_[i] + e4 * k4_[i] +
                    e5 * k5_[i] + e6 * k6_[i] + e7 * k7_[i]);
  }

  // RMS error norm with mixed atol/rtol scaling.
  double sumSq = 0.0;
  for (std::size_t i = 0; i < n; ++i) {
    const double sc =
        opts_.atol + opts_.rtol * std::max(std::abs(y[i]), std::abs(yNew_[i]));
    const double r = yErr_[i] / sc;
    sumSq += r * r;
  }
  errNorm = std::sqrt(sumSq / static_cast<double>(n));

  if (errNorm <= 1.0) {
    // Accept.
    std::swap(y, yNew_);
    return true;
  }
  return false;
}

double Dopri5::integrate(double t, double tEnd, std::vector<double>& y) {
  if (y.size() != dim_) {
    throw std::invalid_argument("Dopri5::integrate: state size mismatch");
  }

  if (t == tEnd) return t;
  const double direction = (tEnd > t) ? 1.0 : -1.0;
  if (h_ == 0.0) h_ = 1e-3 * direction;
  if ((direction > 0) != (h_ > 0)) h_ = -h_;

  int rejected = 0;
  while ((direction > 0 ? t < tEnd : t > tEnd)) {
    // Don't overshoot tEnd.
    double h = h_;
    if ((direction > 0 ? t + h > tEnd : t + h < tEnd)) {
      h = tEnd - t;
    }
    if (std::abs(h) < opts_.hMin) {
      throw std::runtime_error("Dopri5::integrate: step size below hMin");
    }

    double errNorm = 0.0;
    const bool accepted = tryStep(t, y, h, errNorm);

    // PI controller (Gustafsson). p = 5 (order of the embedded estimator + 1).
    constexpr double p = 5.0;
    constexpr double alpha = 0.7 / p;
    constexpr double beta = 0.4 / p;
    double factor = 1.0;
    if (errNorm > 0.0) {
      factor = opts_.safety *
               std::pow(1.0 / errNorm, alpha) *
               std::pow(errPrev_, beta);
    } else {
      factor = opts_.maxScale;
    }
    factor = std::clamp(factor, opts_.minScale, opts_.maxScale);

    if (accepted) {
      t += h;
      ++stats_.acceptedSteps;
      stats_.lastDt = h;
      errPrev_ = std::max(errNorm, 1e-4);  // bound away from zero
      // Don't grow h beyond hMax.
      double newH = h * factor;
      if (std::abs(newH) > opts_.hMax) {
        newH = direction * opts_.hMax;
      }
      h_ = newH;
      rejected = 0;
    } else {
      // On rejection, never grow.
      ++stats_.rejectedSteps;
      ++rejected;
      if (rejected > opts_.maxRejections) {
        throw std::runtime_error("Dopri5::integrate: too many rejected steps");
      }
      h_ = h * std::min(factor, 1.0);
    }
  }

  return t;
}

}  // namespace threebody
