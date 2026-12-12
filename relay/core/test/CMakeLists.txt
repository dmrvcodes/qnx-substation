set(RELAY_CORE_TESTS
    config
    dft
    inst
    timed
    harm
    sv
    trip_bf
    ar
    replay)

foreach(name IN LISTS RELAY_CORE_TESTS)
    add_executable(test_${name} test_${name}.c)
    target_include_directories(test_${name} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../src) # white-box tests use the private headers
    target_link_libraries(test_${name} PRIVATE relay_core relay_warnings)
    add_test(NAME core.${name} COMMAND test_${name})
endforeach()
