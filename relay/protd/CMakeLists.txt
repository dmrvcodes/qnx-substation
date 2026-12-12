add_executable(protd protd.c)
target_include_directories(protd PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(protd PRIVATE relay_core relay_platform iec61850_stack relay_warnings Threads::Threads)
