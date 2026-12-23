cmake_minimum_required(VERSION 3.20)
# Include device-specific CMake configuration
{% if usbxch is defined %}
find_path(ASIO_INCLUDE_DIR asio.hpp REQUIRED)
{% endif %}
find_package(Threads REQUIRED)

file(GLOB_RECURSE fd_drv_local CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
)
# Collect directories containing headers recursively
file(GLOB_RECURSE fd_drv_headers CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.hpp"
)
set(fd_drv_includes "")
foreach(header IN LISTS fd_drv_headers)
    get_filename_component(header_dir "${header}" DIRECTORY)
    list(APPEND fd_drv_includes "${header_dir}")
endforeach()
# Remove duplicate include directories
list(REMOVE_DUPLICATES fd_drv_includes)

if(NOT DEFINED FD_DRIVER_TARGET)
    set(FD_DRIVER_TARGET fd_drv)
endif()
add_library(${FD_DRIVER_TARGET} STATIC)
target_link_libraries(${FD_DRIVER_TARGET} PUBLIC Threads::Threads)
target_sources(${FD_DRIVER_TARGET} PRIVATE
    ${fd_drv_local}
)

target_include_directories(${FD_DRIVER_TARGET} PUBLIC
{% if usbxch is defined %}
    ${ASIO_INCLUDE_DIR}
{% endif %}
    ${fd_drv_includes}
    ${FDLIB_DIR}/fd
)

target_compile_features(${FD_DRIVER_TARGET} PUBLIC cxx_std_20)
{% if drv is defined and drv.get("simulated_delay") %}
target_compile_definitions(${FD_DRIVER_TARGET} PRIVATE FDDRV_SIMULATED_DELAY)
{% endif %}

{% if drv is defined and drv.get("periodic_ms") %}
target_compile_definitions(${FD_DRIVER_TARGET} PUBLIC FDDRV_PERIODIC_MS)
{% endif %}
