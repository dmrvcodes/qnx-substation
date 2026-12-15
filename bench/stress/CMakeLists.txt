add_executable(cpuhog cpuhog.c)
target_include_directories(cpuhog PRIVATE ${PROJECT_SOURCE_DIR}/relay/platform)
target_link_libraries(cpuhog PRIVATE relay_platform relay_warnings Threads::Threads)

add_executable(rngprobe rngprobe.c)
target_include_directories(rngprobe PRIVATE ${PROJECT_SOURCE_DIR}/relay/platform)
target_link_libraries(rngprobe PRIVATE relay_platform relay_warnings)

add_executable(jitter jitter.c)
target_include_directories(jitter PRIVATE ${PROJECT_SOURCE_DIR}/relay/platform)
target_link_libraries(jitter PRIVATE relay_platform relay_warnings)

# the flood sender runs on a Linux host (ws); not built for QNX
if(NOT CMAKE_SYSTEM_NAME STREQUAL "QNX")
  add_executable(udpflood udpflood.c)
  target_link_libraries(udpflood PRIVATE Threads::Threads)
endif()
