// Copyright (c) 2026 3body project contributors.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>

namespace threebody {

class HttpWsServer;

// One WebSocket connection. Methods are thread-safe.
class WsConn : public std::enable_shared_from_this<WsConn> {
 public:
  WsConn(HttpWsServer* server, int fd, std::uint64_t id);
  ~WsConn();

  // Send a UTF-8 text frame. Returns false on send failure (connection
  // closed or socket error).
  bool sendText(std::string_view payload);

  // Initiate a graceful close.
  void close();

  std::uint64_t id() const { return id_; }

 private:
  friend class HttpWsServer;

  bool sendFrame(std::uint8_t opcode, std::string_view payload);

  HttpWsServer* server_;
  int fd_;
  std::uint64_t id_;
  std::mutex sendMu_;
  std::atomic<bool> closed_{false};
};

// Minimal HTTP + WebSocket server. Single port; serves a static directory
// for HTTP GET requests, and upgrades a configurable path (default "/ws")
// to a WebSocket endpoint.
class HttpWsServer {
 public:
  using ConnectCb = std::function<void(std::shared_ptr<WsConn>)>;
  using MessageCb = std::function<void(std::shared_ptr<WsConn>, std::string_view)>;
  using CloseCb = std::function<void(std::shared_ptr<WsConn>)>;

  explicit HttpWsServer(int port);
  ~HttpWsServer();

  HttpWsServer(const HttpWsServer&) = delete;
  HttpWsServer& operator=(const HttpWsServer&) = delete;

  void setStaticDir(std::string dir) { staticDir_ = std::move(dir); }
  void setWsPath(std::string path) { wsPath_ = std::move(path); }

  void onOpen(ConnectCb cb) { onOpen_ = std::move(cb); }
  void onMessage(MessageCb cb) { onMessage_ = std::move(cb); }
  void onClose(CloseCb cb) { onClose_ = std::move(cb); }

  // Start listening; returns immediately. Background thread accepts.
  void start();

  // Stop accepting and close all connections; blocks until threads exit.
  void stop();

  int port() const { return port_; }

  // Visit each currently connected client under an internal lock.
  void forEachConn(const std::function<void(WsConn&)>& fn);

 private:
  void acceptLoop();
  void handleClient(int clientFd);
  void readLoop(std::shared_ptr<WsConn> conn);

  void registerConn(std::shared_ptr<WsConn> conn);
  void unregisterConn(std::uint64_t id);

  int port_;
  int listenFd_ = -1;
  std::atomic<bool> running_{false};
  std::thread acceptThread_;

  std::string staticDir_;
  std::string wsPath_ = "/ws";

  ConnectCb onOpen_;
  MessageCb onMessage_;
  CloseCb onClose_;

  std::mutex connMu_;
  std::unordered_map<std::uint64_t, std::shared_ptr<WsConn>> conns_;
  std::uint64_t nextConnId_ = 1;
};

}  // namespace threebody
