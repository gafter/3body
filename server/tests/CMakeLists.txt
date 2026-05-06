add_executable(3body-tests
  test_integrator.cpp
  test_simulation.cpp
  test_scenarios.cpp
)

target_link_libraries(3body-tests PRIVATE 3body_core Catch2::Catch2WithMain)

include(Catch)
catch_discover_tests(3body-tests)
