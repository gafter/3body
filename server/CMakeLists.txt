add_library(3body_core STATIC
  src/Simulation.cpp
  src/Integrator.cpp
  src/Scenarios.cpp
  src/HttpWs.cpp
  src/Server.cpp
)

target_include_directories(3body_core PUBLIC src)

target_link_libraries(3body_core
  PUBLIC
    nlohmann_json::nlohmann_json
    Threads::Threads
    OpenSSL::Crypto
)

add_executable(3body-server src/main.cpp)
target_link_libraries(3body-server PRIVATE 3body_core)

# Compile a path to the client/ directory into the binary so it can serve
# static files even when launched from elsewhere.
target_compile_definitions(3body-server PRIVATE
  THREEBODY_DEFAULT_CLIENT_DIR="${CMAKE_SOURCE_DIR}/client"
)

add_subdirectory(tests)
