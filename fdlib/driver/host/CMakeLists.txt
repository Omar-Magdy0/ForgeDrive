cmake_minimum_required(VERSION 3.20)
# Include device-specific CMake configuration
//@% if HasImpl("Usbxch") or HasImpl("Uart")
find_path(ASIO_INCLUDE_DIR asio.hpp REQUIRED)
//@% endif
find_package(Threads REQUIRED)

//@% include "Gen/Discover.cmake.j2"

add_library(fd_drv STATIC)
target_link_libraries(fd_drv PUBLIC Threads::Threads)
target_sources(fd_drv PRIVATE
    ${fd_drv_local}
)

target_include_directories(fd_drv PUBLIC
//@% if HasImpl("Usbxch") or HasImpl("Uart")
    ${ASIO_INCLUDE_DIR}
//@% endif
    ${fd_drv_includes}
    ${FDLIB_DIR}/fd
)

target_compile_features(fd_drv PUBLIC cxx_std_20)
