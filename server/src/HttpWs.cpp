// Copyright (c) 2026 3body project contributors.
#include "HttpWs.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <openssl/evp.h>
#include <openssl/sha.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace threebody {

namespace {

std::string base64Encode(const unsigned char* data, std::size_t len) {
  // OpenSSL EVP_EncodeBlock pads to multiple of 3 with '='. Output buffer
  // size: 4 * ceil(len / 3) + 1 (for null terminator added by EVP_EncodeBlock).
  std::vector<unsigned char> out(4 * ((len + 2) / 3) + 1);
  const int n = EVP_EncodeBlock(out.data(), data, static_cast<int>(len));
  return std::string(reinterpret_cast<const char*>(out.data()),
                     static_cast<std::size_t>(n));
}

std::string sha1AndBase64(const std::string& s) {
  unsigned char digest[SHA_DIGEST_LENGTH];
  SHA1(reinterpret_cast<const unsigned char*>(s.data()), s.size(), digest);
  return base64Encode(digest, SHA_DIGEST_LENGTH);
}

std::string trim(std::string s) {
  while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
  std::size_t i = 0;
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
  return s.substr(i);
}

std::string toLower(std::string s) {
  for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool readN(int fd, void* buf, std::size_t n) {
  std::size_t total = 0;
  auto* p = static_cast<unsigned char*>(buf);
  while (total < n) {
    ssize_t r = ::recv(fd, p + total, n - total, 0);
    if (r <= 0) {
      if (r < 0 && errno == EINTR) continue;
      return false;
    }
    total += static_cast<std::size_t>(r);
  }
  return true;
}

bool writeAll(int fd, const void* buf, std::size_t n) {
  std::size_t total = 0;
  const auto* p = static_cast<const unsigned char*>(buf);
  while (total < n) {
    ssize_t r = ::send(fd, p + total, n - total, MSG_NOSIGNAL);
    if (r <= 0) {
      if (r < 0 && errno == EINTR) continue;
      return false;
    }
    total += static_cast<std::size_t>(r);
  }
  return true;
}

bool readHttpRequest(int fd, std::string& out) {
  // Read until "\r\n\r\n" or 16 KiB.
  out.clear();
  char buf[1024];
  while (out.size() < 16 * 1024) {
    ssize_t r = ::recv(fd, buf, sizeof(buf), 0);
    if (r <= 0) {
      if (r < 0 && errno == EINTR) continue;
      return false;
    }
    out.append(buf, static_cast<std::size_t>(r));
    if (out.find("\r\n\r\n") != std::string::npos) return true;
  }
  return false;
}

struct HttpRequest {
  std::string method;
  std::string target;
  std::unordered_map<std::string, std::string> headers;  // lowercase keys
};

bool parseHttpRequest(const std::string& raw, HttpRequest& req) {
  std::istringstream iss(raw);
  std::string line;
  if (!std::getline(iss, line)) return false;
  // Strip trailing \r.
  if (!line.empty() && line.back() == '\r') line.pop_back();
  std::istringstream lineSs(line);
  std::string version;
  if (!(lineSs >> req.method >> req.target >> version)) return false;
  while (std::getline(iss, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) break;
    const auto colon = line.find(':');
    if (colon == std::string::npos) continue;
    const std::string key = toLower(trim(line.substr(0, colon)));
    const std::string value = trim(line.substr(colon + 1));
    req.headers[key] = value;
  }
  return true;
}

const char* mimeTypeFor(std::string_view path) {
  auto endsWith = [&](std::string_view suf) {
    return path.size() >= suf.size() &&
           path.substr(path.size() - suf.size()) == suf;
  };
  if (endsWith(".html") || endsWith(".htm")) return "text/html; charset=utf-8";
  if (endsWith(".css")) return "text/css; charset=utf-8";
  if (endsWith(".js")) return "application/javascript; charset=utf-8";
  if (endsWith(".json")) return "application/json; charset=utf-8";
  if (endsWith(".svg")) return "image/svg+xml";
  if (endsWith(".png")) return "image/png";
  if (endsWith(".ico")) return "image/x-icon";
  return "application/octet-stream";
}

bool readFile(const std::string& path, std::string& out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  std::ostringstream ss;
  ss << f.rdbuf();
  out = ss.str();
  return true;
}

void sendHttp(int fd, int status, const char* reason, std::string_view contentType,
              std::string_view body) {
  std::ostringstream ss;
  ss << "HTTP/1.1 " << status << ' ' << reason << "\r\n"
     << "Content-Type: " << contentType << "\r\n"
     << "Content-Length: " << body.size() << "\r\n"
     << "Cache-Control: no-cache\r\n"
     << "Connection: close\r\n"
     << "\r\n";
  std::string head = ss.str();
  writeAll(fd, head.data(), head.size());
  writeAll(fd, body.data(), body.size());
}

bool serveStaticFile(int fd, const std::string& staticDir,
                     const std::string& reqTarget) {
  std::string target = reqTarget;
  // Strip query string.
  const auto q = target.find('?');
  if (q != std::string::npos) target.resize(q);
  if (target == "/" || target.empty()) target = "/index.html";
  // Prevent path traversal.
  if (target.find("..") != std::string::npos) {
    sendHttp(fd, 400, "Bad Request", "text/plain", "bad path");
    return false;
  }
  if (target.front() != '/') {
    sendHttp(fd, 400, "Bad Request", "text/plain", "bad path");
    return false;
  }
  const std::string path = staticDir + target;
  std::string body;
  if (!readFile(path, body)) {
    sendHttp(fd, 404, "Not Found", "text/plain", "not found");
    return false;
  }
  sendHttp(fd, 200, "OK", mimeTypeFor(target), body);
  return true;
}

constexpr const char* kWsMagic = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

bool wsHandshake(int fd, const HttpRequest& req) {
  auto getHeader = [&](const std::string& k) -> std::string {
    auto it = req.headers.find(k);
    return it == req.headers.end() ? std::string() : it->second;
  };
  if (toLower(getHeader("upgrade")) != "websocket") return false;
  const std::string key = getHeader("sec-websocket-key");
  if (key.empty()) return false;
  const std::string accept = sha1AndBase64(key + kWsMagic);

  std::ostringstream ss;
  ss << "HTTP/1.1 101 Switching Protocols\r\n"
     << "Upgrade: websocket\r\n"
     << "Connection: Upgrade\r\n"
     << "Sec-WebSocket-Accept: " << accept << "\r\n"
     << "\r\n";
  const std::string head = ss.str();
  return writeAll(fd, head.data(), head.size());
}

}  // namespace

WsConn::WsConn(HttpWsServer* server, int fd, std::uint64_t id)
    : server_(server), fd_(fd), id_(id) {}

WsConn::~WsConn() {
  if (fd_ >= 0) {
    ::shutdown(fd_, SHUT_RDWR);
    ::close(fd_);
    fd_ = -1;
  }
}

bool WsConn::sendFrame(std::uint8_t opcode, std::string_view payload) {
  if (closed_) return false;
  std::lock_guard<std::mutex> lk(sendMu_);
  if (closed_) return false;

  std::vector<unsigned char> hdr;
  hdr.reserve(10);
  hdr.push_back(static_cast<unsigned char>(0x80 | (opcode & 0x0F)));  // FIN | opcode
  const std::size_t n = payload.size();
  if (n < 126) {
    hdr.push_back(static_cast<unsigned char>(n));
  } else if (n <= 0xFFFF) {
    hdr.push_back(126);
    hdr.push_back(static_cast<unsigned char>((n >> 8) & 0xFF));
    hdr.push_back(static_cast<unsigned char>(n & 0xFF));
  } else {
    hdr.push_back(127);
    for (int i = 7; i >= 0; --i) {
      hdr.push_back(static_cast<unsigned char>((n >> (i * 8)) & 0xFF));
    }
  }

  if (!writeAll(fd_, hdr.data(), hdr.size())) {
    closed_ = true;
    return false;
  }
  if (n > 0 && !writeAll(fd_, payload.data(), n)) {
    closed_ = true;
    return false;
  }
  return true;
}

bool WsConn::sendText(std::string_view payload) {
  return sendFrame(0x1, payload);
}

void WsConn::close() {
  if (closed_.exchange(true)) return;
  // Send close frame with status 1000.
  unsigned char body[2] = {0x03, 0xE8};
  std::lock_guard<std::mutex> lk(sendMu_);
  unsigned char hdr[2] = {0x88, 0x02};  // FIN | opcode 0x8 | len=2
  writeAll(fd_, hdr, 2);
  writeAll(fd_, body, 2);
}

HttpWsServer::HttpWsServer(int port) : port_(port) {}

HttpWsServer::~HttpWsServer() { stop(); }

void HttpWsServer::start() {
  // Ignore SIGPIPE so writes to closed sockets just return EPIPE.
  ::signal(SIGPIPE, SIG_IGN);

  listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
  if (listenFd_ < 0) throw std::runtime_error("socket() failed");
  int yes = 1;
  ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  addr.sin_port = htons(static_cast<uint16_t>(port_));
  if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
    ::close(listenFd_);
    listenFd_ = -1;
    throw std::runtime_error("bind() failed: " + std::string(std::strerror(errno)));
  }
  if (::listen(listenFd_, 16) < 0) {
    ::close(listenFd_);
    listenFd_ = -1;
    throw std::runtime_error("listen() failed");
  }

  running_ = true;
  acceptThread_ = std::thread([this]() { acceptLoop(); });
}

void HttpWsServer::stop() {
  if (!running_.exchange(false)) return;

  // Shut down listener so accept() returns.
  if (listenFd_ >= 0) {
    ::shutdown(listenFd_, SHUT_RDWR);
    ::close(listenFd_);
    listenFd_ = -1;
  }

  // Close all live connections.
  std::vector<std::shared_ptr<WsConn>> snapshot;
  {
    std::lock_guard<std::mutex> lk(connMu_);
    for (auto& [_, c] : conns_) snapshot.push_back(c);
  }
  for (auto& c : snapshot) c->close();

  if (acceptThread_.joinable()) acceptThread_.join();
}

void HttpWsServer::acceptLoop() {
  while (running_) {
    sockaddr_in cliAddr{};
    socklen_t alen = sizeof(cliAddr);
    int client = ::accept(listenFd_, reinterpret_cast<sockaddr*>(&cliAddr), &alen);
    if (client < 0) {
      if (errno == EINTR) continue;
      if (!running_) break;
      std::cerr << "accept(): " << std::strerror(errno) << "\n";
      continue;
    }
    int yes = 1;
    ::setsockopt(client, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
    std::thread([this, client]() { handleClient(client); }).detach();
  }
}

void HttpWsServer::handleClient(int fd) {
  std::string raw;
  if (!readHttpRequest(fd, raw)) {
    ::close(fd);
    return;
  }
  HttpRequest req;
  if (!parseHttpRequest(raw, req)) {
    sendHttp(fd, 400, "Bad Request", "text/plain", "bad request");
    ::close(fd);
    return;
  }

  // Strip query string for path comparison.
  std::string path = req.target;
  const auto q = path.find('?');
  if (q != std::string::npos) path.resize(q);

  if (req.method == "GET" && path == wsPath_) {
    if (!wsHandshake(fd, req)) {
      sendHttp(fd, 400, "Bad Request", "text/plain", "bad ws request");
      ::close(fd);
      return;
    }
    auto conn = std::make_shared<WsConn>(this, fd, 0);
    {
      std::lock_guard<std::mutex> lk(connMu_);
      conn->id_ = nextConnId_++;
      conns_[conn->id()] = conn;
    }
    if (onOpen_) onOpen_(conn);
    readLoop(conn);
    return;
  }

  if (req.method == "GET") {
    if (staticDir_.empty()) {
      sendHttp(fd, 404, "Not Found", "text/plain", "no static dir");
    } else {
      serveStaticFile(fd, staticDir_, path);
    }
    ::close(fd);
    return;
  }

  sendHttp(fd, 405, "Method Not Allowed", "text/plain", "only GET");
  ::close(fd);
}

void HttpWsServer::readLoop(std::shared_ptr<WsConn> conn) {
  const int fd = conn->fd_;
  std::string assembled;
  std::uint8_t fragOpcode = 0;

  while (running_ && !conn->closed_) {
    unsigned char hdr[2];
    if (!readN(fd, hdr, 2)) break;

    const bool fin = (hdr[0] & 0x80) != 0;
    const std::uint8_t opcode = hdr[0] & 0x0F;
    const bool masked = (hdr[1] & 0x80) != 0;
    std::uint64_t plen = hdr[1] & 0x7F;

    if (plen == 126) {
      unsigned char ext[2];
      if (!readN(fd, ext, 2)) break;
      plen = (static_cast<std::uint64_t>(ext[0]) << 8) | ext[1];
    } else if (plen == 127) {
      unsigned char ext[8];
      if (!readN(fd, ext, 8)) break;
      plen = 0;
      for (int i = 0; i < 8; ++i) plen = (plen << 8) | ext[i];
    }

    if (plen > 16 * 1024 * 1024) {  // 16 MiB cap
      conn->close();
      break;
    }

    unsigned char mask[4] = {0, 0, 0, 0};
    if (masked) {
      if (!readN(fd, mask, 4)) break;
    }

    std::string payload;
    payload.resize(plen);
    if (plen > 0) {
      if (!readN(fd, payload.data(), plen)) break;
      if (masked) {
        for (std::uint64_t i = 0; i < plen; ++i) {
          payload[i] ^= mask[i % 4];
        }
      }
    }

    // Control frames.
    if (opcode == 0x8) {  // close
      conn->close();
      break;
    }
    if (opcode == 0x9) {  // ping -> pong
      conn->sendFrame(0xA, payload);
      continue;
    }
    if (opcode == 0xA) {  // pong
      continue;
    }

    if (opcode == 0x1 || opcode == 0x2) {
      assembled = std::move(payload);
      fragOpcode = opcode;
    } else if (opcode == 0x0) {  // continuation
      assembled += payload;
    } else {
      // unsupported opcode
      conn->close();
      break;
    }

    if (fin) {
      if (fragOpcode == 0x1 && onMessage_) {
        onMessage_(conn, assembled);
      }
      // Binary frames ignored for now.
      assembled.clear();
      fragOpcode = 0;
    }
  }

  conn->closed_ = true;
  if (onClose_) onClose_(conn);

  std::shared_ptr<WsConn> kept;  // keep alive until after we erase
  {
    std::lock_guard<std::mutex> lk(connMu_);
    auto it = conns_.find(conn->id());
    if (it != conns_.end()) {
      kept = it->second;
      conns_.erase(it);
    }
  }
}

void HttpWsServer::forEachConn(const std::function<void(WsConn&)>& fn) {
  std::vector<std::shared_ptr<WsConn>> snapshot;
  {
    std::lock_guard<std::mutex> lk(connMu_);
    snapshot.reserve(conns_.size());
    for (auto& [_, c] : conns_) snapshot.push_back(c);
  }
  for (auto& c : snapshot) fn(*c);
}

}  // namespace threebody
