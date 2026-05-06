// Copyright (c) 2026 3body project contributors.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "HttpWs.h"
#include "Simulation.h"

namespace threebody {

// Owns the Simulation, runs it on a worker thread driven by wall clock and a
// speed multiplier, and broadcasts JSON snapshots over a WebSocket.
//
// Single shared simulation across all connected clients (intentional: clients
// see the same world).
class AppServer {
 public:
  AppServer(int port, std::string staticDir);
  ~AppServer();

  AppServer(const AppServer&) = delete;
  AppServer& operator=(const AppServer&) = delete;

  // Start HTTP/WS listener and simulation worker thread. Loads default
  // scenario.
  void start();

  // Stop everything; joins all threads.
  void stop();

  // Block the calling thread until stop() is called from elsewhere
  // (typically a signal handler).
  void waitForShutdown();

  void requestShutdown();

 private:
  void simWorker();
  void handleMessage(std::shared_ptr<WsConn> conn, std::string_view text);
  void broadcastState();
  std::string renderState() const;
  void sendError(WsConn& conn, std::string_view msg);
  void loadDefault();

  int port_;
  std::string staticDir_;
  HttpWsServer http_;

  // Single mutex protects sim_, paused_, speed_, and a pending message queue.
  mutable std::mutex mu_;
  Simulation sim_;
  std::atomic<bool> paused_{true};
  std::atomic<double> speed_{1.0};

  // Signal worker that the body list / time / speed changed in ways the
  // worker should pick up immediately (e.g. on load, edit, etc.).
  std::condition_variable simCv_;

  std::atomic<bool> running_{false};
  std::thread simThread_;

  std::atomic<bool> shutdownRequested_{false};
  std::condition_variable shutdownCv_;
  std::mutex shutdownMu_;

  // Throttle snapshot broadcasts.
  std::chrono::steady_clock::time_point lastBroadcast_{};
};

}  // namespace threebody
