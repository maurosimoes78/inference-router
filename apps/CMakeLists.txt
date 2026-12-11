add_executable(inference-router router_main.cpp cli_args.cpp shutdown_signal.cpp)
target_link_libraries(inference-router PRIVATE ir::core)
ir_set_warnings(inference-router)

add_executable(fake-upstream fake_upstream_main.cpp cli_args.cpp shutdown_signal.cpp)
target_link_libraries(fake-upstream PRIVATE ir::fake)
ir_set_warnings(fake-upstream)

add_executable(ir-loadgen loadgen_main.cpp cli_args.cpp)
target_link_libraries(ir-loadgen PRIVATE ir::core httplib::httplib)
ir_set_warnings(ir-loadgen)
