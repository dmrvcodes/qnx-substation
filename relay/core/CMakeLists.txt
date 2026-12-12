add_library(relay_core STATIC
    src/relay_ar.c
    src/relay_config.c
    src/relay_core.c
    src/relay_curves.c
    src/relay_dft.c)

target_include_directories(relay_core
    PUBLIC  include
    PRIVATE src)

target_link_libraries(relay_core
    PUBLIC  m
    PRIVATE relay_warnings)

if(RELAY_BUILD_TOOLS)
    add_executable(bench_step tools/bench_step.c)
    target_link_libraries(bench_step PRIVATE relay_core relay_warnings)
endif()

if(BUILD_TESTING)
    add_subdirectory(test)
endif()
