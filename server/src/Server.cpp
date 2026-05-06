// Copyright (c) 2026 3body project contributors.
#include "Server.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <iostream>
#include <thread>

#include "Scenarios.h"

namespace threebody {

using json = nlohmann::json;
using clock_t_ = std::chrono::steady_clock;

AppServer::AppServer(int port, std::string staticDir)
    : port_(port), staticDir_(std::move(staticDir)), http_(port) {
  http_.setStaticDir(staticDir_);
  http_.setWsPath("/ws");
  http_.onOpen([this](std::shared_ptr<WsConn> c) {
    // Send current state immediately on connect.
    const std::string snap = renderState();
    c->sendText(snap);
  });
  http_.onMessage([this](std::shared_ptr<WsConn> c, std::string_view t) {
    handleMessage(c, t);
  });
  http_.onClose([](std::shared_ptr<WsConn>) { /* no-op */ });
}

AppServer::~AppServer() { stop(); }

void AppServer::loadDefault() {
  std::vector<Body> bs;
  scenarios::byName("solarSystemLike", 0, 0, bs);
  std::lock_guard<std::mutex> lk(mu_);
  sim_.setBodies(bs);
  sim_.resetIntegratorState();
}

void AppServer::start() {
  loadDefault();
  http_.start();
  running_ = true;
  simThread_ = std::thread([this]() { simWorker(); });
  std::cerr << "Listening on http://127.0.0.1:" << port_ << "/  (ws on /ws)\n";
}

void AppServer::stop() {
  if (!running_.exchange(false)) return;
  simCv_.notify_all();
  if (simThread_.joinable()) simThread_.join();
  http_.stop();
}

void AppServer::requestShutdown() {
  shutdownRequested_ = true;
  shutdownCv_.notify_all();
}

void AppServer::waitForShutdown() {
  std::unique_lock<std::mutex> lk(shutdownMu_);
  shutdownCv_.wait(lk, [this]() { return shutdownRequested_.load(); });
}

void AppServer::simWorker() {
  // Snapshot at 60 Hz wall-clock. Between snapshots, advance sim time by
  // (dtWall * speed) using the adaptive integrator.
  using namespace std::chrono;
  const auto frame = std::chrono::duration<double>(1.0 / 60.0);

  auto prev = clock_t_::now();
  while (running_) {
    auto now = clock_t_::now();
    const double dtWall = std::chrono::duration<double>(now - prev).count();
    prev = now;

    if (!paused_) {
      const double dtSim = dtWall * speed_;
      try {
        std::lock_guard<std::mutex> lk(mu_);
        sim_.step(dtSim);
      } catch (const std::exception& e) {
        std::cerr << "sim step error: " << e.what() << "\n";
        paused_ = true;
      }
    }

    broadcastState();

    // Sleep to maintain frame rate.
    auto target = now + duration_cast<clock_t_::duration>(frame);
    std::this_thread::sleep_until(target);
  }
}

std::string AppServer::renderState() const {
  std::lock_guard<std::mutex> lk(mu_);
  const auto diag = sim_.computeDiagnostics();

  json bodiesJ = json::array();
  for (const auto& b : sim_.bodies()) {
    bodiesJ.push_back({
        {"id", b.id},
        {"x", b.pos.x}, {"y", b.pos.y},
        {"vx", b.vel.x}, {"vy", b.vel.y},
        {"m", b.mass},
        {"color", b.color},
    });
  }
  json msg = {
      {"type", "state"},
      {"t", sim_.time()},
      {"speed", speed_.load()},
      {"paused", paused_.load()},
      {"bodies", std::move(bodiesJ)},
      {"energy", diag.energy},
      {"kinetic", diag.kinetic},
      {"potential", diag.potential},
      {"angMom", diag.angMom},
      {"comX", diag.com.x}, {"comY", diag.com.y},
      {"acceptedSteps", sim_.acceptedSteps()},
      {"rejectedSteps", sim_.rejectedSteps()},
      {"lastDt", sim_.lastDt()},
  };
  return msg.dump();
}

void AppServer::broadcastState() {
  const std::string s = renderState();
  http_.forEachConn([&](WsConn& c) { c.sendText(s); });
}

void AppServer::sendError(WsConn& conn, std::string_view msg) {
  json e = {{"type", "error"}, {"msg", std::string(msg)}};
  conn.sendText(e.dump());
}

namespace {
std::optional<double> getOpt(const json& j, const char* k) {
  if (!j.contains(k) || j.at(k).is_null()) return std::nullopt;
  return j.at(k).get<double>();
}
}  // namespace

void AppServer::handleMessage(std::shared_ptr<WsConn> conn,
                              std::string_view text) {
  json j;
  try {
    j = json::parse(text);
  } catch (const std::exception& e) {
    sendError(*conn, std::string("invalid JSON: ") + e.what());
    return;
  }
  const std::string type = j.value("type", "");

  if (type == "load") {
    const std::string scenario = j.value("scenario", "random");
    const int n = j.value("n", 10);
    const std::uint64_t seed = j.value("seed", static_cast<std::uint64_t>(1));
    std::vector<Body> bs;
    if (!scenarios::byName(scenario, n, seed, bs)) {
      sendError(*conn, "unknown scenario: " + scenario);
      return;
    }
    {
      std::lock_guard<std::mutex> lk(mu_);
      sim_.setBodies(bs);
      sim_.resetIntegratorState();
    }
    paused_ = j.value("autoStart", false) ? false : true;
    broadcastState();
    return;
  }

  if (type == "pause") { paused_ = true; broadcastState(); return; }
  if (type == "resume") { paused_ = false; return; }
  if (type == "togglePause") { paused_ = !paused_; broadcastState(); return; }

  if (type == "setSpeed") {
    const double s = j.value("multiplier", 1.0);
    speed_ = s;
    broadcastState();
    return;
  }

  if (type == "step") {
    const double dt = j.value("dtSim", 0.05);
    try {
      std::lock_guard<std::mutex> lk(mu_);
      sim_.step(dt);
    } catch (const std::exception& e) {
      sendError(*conn, std::string("step failed: ") + e.what());
    }
    broadcastState();
    return;
  }

  if (type == "reset") {
    {
      std::lock_guard<std::mutex> lk(mu_);
      sim_.resetIntegratorState();
    }
    broadcastState();
    return;
  }

  if (type == "addBody") {
    Body b;
    b.mass = j.value("m", 1.0);
    b.pos.x = j.value("x", 0.0);
    b.pos.y = j.value("y", 0.0);
    b.vel.x = j.value("vx", 0.0);
    b.vel.y = j.value("vy", 0.0);
    b.color = j.value("color", std::string("#cccccc"));
    {
      std::lock_guard<std::mutex> lk(mu_);
      sim_.addBody(b);
    }
    broadcastState();
    return;
  }

  if (type == "editBody") {
    if (!j.contains("id")) { sendError(*conn, "editBody: missing id"); return; }
    const std::uint32_t id = j.at("id").get<std::uint32_t>();
    bool ok;
    {
      std::lock_guard<std::mutex> lk(mu_);
      ok = sim_.editBody(id,
                         getOpt(j, "m"),
                         getOpt(j, "x"),
                         getOpt(j, "y"),
                         getOpt(j, "vx"),
                         getOpt(j, "vy"));
    }
    if (!ok) { sendError(*conn, "editBody: unknown id"); return; }
    broadcastState();
    return;
  }

  if (type == "removeBody") {
    if (!j.contains("id")) { sendError(*conn, "removeBody: missing id"); return; }
    const std::uint32_t id = j.at("id").get<std::uint32_t>();
    bool ok;
    {
      std::lock_guard<std::mutex> lk(mu_);
      ok = sim_.removeBody(id);
    }
    if (!ok) { sendError(*conn, "removeBody: unknown id"); return; }
    broadcastState();
    return;
  }

  if (type == "scenarios") {
    json names = json::array();
    for (const auto& n : scenarios::names()) names.push_back(n);
    json msg = {{"type", "scenarios"}, {"names", names}};
    conn->sendText(msg.dump());
    return;
  }

  sendError(*conn, "unknown type: " + type);
}

}  // namespace threebody
