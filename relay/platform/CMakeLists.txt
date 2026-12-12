if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    set(_plat platform_qnx.c)
else()
    set(_plat platform_linux.c)
endif()

add_library(relay_platform STATIC ${_plat})
target_include_directories(relay_platform PUBLIC .)
target_link_libraries(relay_platform PRIVATE relay_warnings)
