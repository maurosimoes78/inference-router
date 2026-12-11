include(GoogleTest)

add_executable(ir_tests
  complexity_test.cpp
  routing_test.cpp
  metrics_test.cpp
  telemetry_test.cpp
  openai_protocol_test.cpp
  config_test.cpp
  inference_service_test.cpp
  integration_test.cpp)
target_include_directories(ir_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(ir_tests PRIVATE ir::core ir::fake httplib::httplib GTest::gtest_main)
ir_set_warnings(ir_tests)

gtest_discover_tests(ir_tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 120)
