# Command-line plumbing shared by the executables.
add_library(ir_app_support STATIC cli_args.cpp cli_main.cpp shutdown_signal.cpp)
target_include_directories(ir_app_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
ir_set_warnings(ir_app_support)

add_executable(inference-router router_main.cpp)
target_link_libraries(inference-router PRIVATE ir::core ir_app_support)
ir_set_warnings(inference-router)

add_executable(fake-upstream fake_upstream_main.cpp)
target_link_libraries(fake-upstream PRIVATE ir::fake ir_app_support)
ir_set_warnings(fake-upstream)

add_executable(ir-loadgen loadgen_main.cpp)
target_link_libraries(ir-loadgen PRIVATE ir::core ir_app_support httplib::httplib)
ir_set_warnings(ir-loadgen)
