// Copyright (c) 2026 3body project contributors.
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

#include "Server.h"

namespace {

threebody::AppServer* g_server = nullptr;

void onSignal(int) {
  if (g_server) g_server->requestShutdown();
}

}  // namespace

int main(int argc, char** argv) {
  int port = 8080;
  std::string staticDir;

#ifdef THREEBODY_DEFAULT_CLIENT_DIR
  staticDir = THREEBODY_DEFAULT_CLIENT_DIR;
#endif

  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "--port" && i + 1 < argc) {
      port = std::atoi(argv[++i]);
    } else if (a == "--static" && i + 1 < argc) {
      staticDir = argv[++i];
    } else if (a == "--help" || a == "-h") {
      std::cout
          << "Usage: 3body-server [--port N] [--static DIR]\n"
             "  --port N      Listen on TCP port N (default 8080).\n"
             "  --static DIR  Serve static files from DIR (default: client/ dir at compile time).\n";
      return 0;
    } else {
      std::cerr << "Unknown argument: " << a << "\n";
      return 2;
    }
  }

  threebody::AppServer server(port, staticDir);
  g_server = &server;
  std::signal(SIGINT, onSignal);
  std::signal(SIGTERM, onSignal);

  try {
    server.start();
  } catch (const std::exception& e) {
    std::cerr << "fatal: " << e.what() << "\n";
    return 1;
  }

  server.waitForShutdown();
  std::cerr << "shutting down...\n";
  server.stop();
  return 0;
}
