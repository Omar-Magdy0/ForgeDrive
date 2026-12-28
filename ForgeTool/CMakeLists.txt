cmake_minimum_required(VERSION 3.10)

# Project name and version
project(ForgeTool VERSION 1.0.0 LANGUAGES C CXX)
set(THIRDPARTY_DIR ${CMAKE_SOURCE_DIR}/../thirdparty)
set(FDLIB_DIR ${CMAKE_SOURCE_DIR}/../fdlib)
set(IMGUI_DIR ${THIRDPARTY_DIR}/imgui)
set(IMPLOT_DIR ${THIRDPARTY_DIR}/implot)
set(IMGUIFD_DIR ${THIRDPARTY_DIR}/ImGuiFileDialog)
set(FDMC_DIR ${CMAKE_SOURCE_DIR}/../ForgeDriveMC/Fdmc)
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# Set build type to Release if not specified
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()

set(IMGUI_SRC  
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_demo.cpp
    ${IMPLOT_DIR}/implot_items.cpp
    ${IMPLOT_DIR}/implot.cpp
    ${IMPLOT_DIR}/implot_demo.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
    ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp

)

set(IMGUI_INCLUDES
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
    ${IMGUIFD_DIR}
    ${IMPLOT_DIR}
)

find_path(ASIO_INCLUDE_DIR asio.hpp REQUIRED)
find_package(Protobuf REQUIRED)
find_package(ZLIB REQUIRED)
find_package(PkgConfig REQUIRED)
find_package(OpenGL REQUIRED)
find_package(glfw3 REQUIRED)
find_package(Threads REQUIRED)

pkg_check_modules(LIBUSB REQUIRED libusb-1.0)
add_subdirectory(${THIRDPARTY_DIR}/etl etl)

cmake_policy(SET CMP0077 NEW)
set(FD_RTPLOT_IMGUI ON)
set(FD_RTPLOT_HDF ON)
add_subdirectory(${FDLIB_DIR}/util/rtplot rtplot)
set(MIDDLEWARE_SRC    
    "${FDLIB_DIR}/middleware/Daq/DaqDecoder.cpp"
    "${FDLIB_DIR}/middleware/generated/Daq.npb.c"
    "${THIRDPARTY_DIR}/nanopb/pb_common.c"
    "${THIRDPARTY_DIR}/nanopb/pb_encode.c"
    "${THIRDPARTY_DIR}/nanopb/pb_decode.c"
    ${FDLIB_DIR}/middleware/Abf.c
    ${FDLIB_DIR}/middleware/generated/Fdrpc.pb.cc
)

# Add executable
set_source_files_properties(Mcp.cpp PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Debug>:-g1>")
add_executable(${PROJECT_NAME}
    ${CMAKE_SOURCE_DIR}/ForgeTool.cpp
    DaqTool.cpp
    DaqToolSession.cpp
    Mcp.cpp
    Comm.cpp
    ToolRegistration.cpp
    McpArguments.cpp
    CommMcp.cpp
    FdrpcMcp.cpp
    FdrpcSession.cpp
    FdrpcConnection.cpp
    LaunchablesMcp.cpp
    ${FDLIB_DIR}/host/comm/Usbxch.cpp
    ${CMAKE_SOURCE_DIR}/ConnectionPage.cpp
    ${CMAKE_SOURCE_DIR}/LaunchablesPage.cpp
    ${CMAKE_SOURCE_DIR}/FdrpcTool.cpp
    ${CMAKE_SOURCE_DIR}/Fdmc/Fdmc.cpp
    ${CMAKE_SOURCE_DIR}/DaqReceiver.cpp
    ${MIDDLEWARE_SRC}
    ${IMGUI_SRC}
    ${CORE_SRC}
)

option(FD_TOOL_ASAN "Enable AddressSanitizer for ForgeTool Debug builds" OFF)
if(FD_TOOL_ASAN)
    if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
        message(FATAL_ERROR "FD_TOOL_ASAN requires a Debug build")
    endif()
    target_compile_options(${PROJECT_NAME} PRIVATE -fsanitize=address -fno-omit-frame-pointer)
    target_link_options(${PROJECT_NAME} PRIVATE -fsanitize=address)
endif()

# Link libusb and threads
target_link_libraries(${PROJECT_NAME}
    rtplot_imgui hdfUtil
    ${LIBUSB_LIBRARIES}
    Threads::Threads
    OpenGL::GL 
    glfw
    etl::etl
    ZLIB::ZLIB
    protobuf::libprotobuf
    protobuf::libprotoc
)

# Include directories for libusb
target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE "${FDLIB_DIR}/driver")
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Fdmc
    ${LIBUSB_INCLUDE_DIRS}
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${ASIO_INCLUDE_DIR}
    ${THIRDPARTY_DIR}/glaze/include
    ${FDLIB_DIR}/middleware
    ${FDLIB_DIR}/middleware/Fdrpc
    ${FDLIB_DIR}/middleware/generated
    ${THIRDPARTY_DIR}/nanopb
    ${FDLIB_DIR}/fd
    ${FDLIB_DIR}/host/comm
    ${FDLIB_DIR}
    ${FDMC_DIR}
    ${THIRDPARTY_DIR}/fonts/FontAwesome7
    ${IMGUI_INCLUDES}
)

# Compiler flags (optional - remove if not needed)
target_compile_options(${PROJECT_NAME} PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -finput-charset=UTF-8
    -fexec-charset=UTF-8
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    ETL_THROW_EXCEPTIONS
    FONTS_DIR="${THIRDPARTY_DIR}/fonts"
    FDMC_DIR="${FDMC_DIR}"
    MIDDLEWARE_DIR="${FDLIB_DIR}/middleware"
    $<$<CONFIG:Debug>:ETL_VERBOSE_ERRORS>
    $<$<CONFIG:Debug>:ETL_CHECK_PUSH_POP>
)

# Install (optional - remove if not needed)
install(TARGETS ${PROJECT_NAME} DESTINATION bin)