# Core library: domain, routing, metrics, telemetry, upstream and HTTP layer.
add_library(ir_core
  domain/domain.cpp
  complexity/estimators.cpp
  routing/backend_registry.cpp
  routing/policies.cpp
  routing/router.cpp
  routing/policy_chain_factory.cpp
  metrics/metrics_hub.cpp
  metrics/rolling_metrics.cpp
  metrics/log_observer.cpp
  metrics/exporters.cpp
  telemetry/shared_library.cpp
  telemetry/nvml_telemetry.cpp
  telemetry/simulated_telemetry.cpp
  telemetry/telemetry_factory.cpp
  telemetry/telemetry_sampler.cpp
  upstream/openai_protocol.cpp
  upstream/httplib_upstream.cpp
  net/background_listener.cpp
  server/inference_service.cpp
  server/proxy_server.cpp
  config/config.cpp)
add_library(ir::core ALIAS ir_core)

target_include_directories(ir_core
  PUBLIC ${PROJECT_SOURCE_DIR}/include
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ir_core
  PUBLIC nlohmann_json::nlohmann_json
  PRIVATE httplib::httplib ${CMAKE_DL_LIBS})
find_package(Threads REQUIRED)
target_link_libraries(ir_core PUBLIC Threads::Threads)
ir_set_warnings(ir_core)

# Fake OpenAI-compatible upstream, shared by the demo binary and the tests.
add_library(ir_fake fake/fake_upstream_server.cpp)
add_library(ir::fake ALIAS ir_fake)
target_include_directories(ir_fake PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ir_fake PUBLIC ir_core PRIVATE httplib::httplib)
ir_set_warnings(ir_fake)
