add_executable(mu_sim mu_sim.c)
target_include_directories(mu_sim PRIVATE ${PROJECT_SOURCE_DIR}/relay/protd)
target_link_libraries(mu_sim PRIVATE relay_core relay_platform iec61850_stack relay_warnings Threads::Threads)
