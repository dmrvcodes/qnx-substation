add_executable(cpuhog cpuhog.c)
target_include_directories(cpuhog PRIVATE ${PROJECT_SOURCE_DIR}/relay/platform)
target_link_libraries(cpuhog PRIVATE relay_platform relay_warnings Threads::Threads)

add_executable(jitter jitter.c)
target_include_directories(jitter PRIVATE ${PROJECT_SOURCE_DIR}/relay/platform)
target_link_libraries(jitter PRIVATE relay_platform relay_warnings)
