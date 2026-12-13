add_executable(field_day_runner runner.c)
target_link_libraries(field_day_runner PRIVATE relay_core relay_warnings)

add_executable(field_day_day_runner day_runner.c)
target_link_libraries(field_day_day_runner PRIVATE relay_core relay_warnings)

if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME field_day_scenarios
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run.py
                --binary $<TARGET_FILE:field_day_runner>
                --out ${CMAKE_BINARY_DIR}/field-day-REPORT.md)
    endif()
endif()
