cmake_minimum_required(VERSION 3.20)
set(THIRDPARTY_DIR ${CMAKE_SOURCE_DIR}/../thirdparty)
set(FDMC_DIR ${CMAKE_SOURCE_DIR}/Fdmc)
set(FDLIB_DIR ${CMAKE_SOURCE_DIR}/../fdlib)
set(PMSMCONTROL_DIR ${CMAKE_SOURCE_DIR}/PmsmControl)
set(CMSIS_DSP_DIR ${THIRDPARTY_DIR}/CMSIS-DSP)
set(CMSIS_CORE_DIR ${THIRDPARTY_DIR}/CMSIS)
set(FREERTOS_DIR "${THIRDPARTY_DIR}/FreeRTOS/FreeRTOS-Kernel")
set(FDDRV_DIR "${CMAKE_CURRENT_BINARY_DIR}/FdDrv")
set(FDMC_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/Fdmc")
set(NANOPB_DIR ${THIRDPARTY_DIR}/nanopb)
set(DAQ_DIR ${FDLIB_DIR}/middleware/Daq)

include("${FDDRV_DIR}/device.cmake")
set(CMAKE_TOOLCHAIN_FILE "${FDDRV_DIR}/toolchain.cmake")
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
project(ForgeDriveMC LANGUAGES C CXX ASM)
add_library(fd_freertos STATIC
    ${FREERTOS_DIR}/tasks.c
    ${FREERTOS_DIR}/queue.c
    ${FREERTOS_DIR}/list.c
)
target_compile_definitions(fd_freertos PRIVATE _GNU_SOURCE)
target_include_directories(fd_freertos PUBLIC ${FREERTOS_DIR}/include)
add_compile_definitions($<$<CONFIG:Debug>:FD_DEBUG>)
add_subdirectory("${FDDRV_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/FdDrv")
string(TOLOWER "${DEVICE_PLATFORM}" DEVICE_PLATFORM)
set(FDMC_POSITION "Hall" CACHE STRING "Position source for motor 1 (Hall, Encoder, OpenLoop or Model)")
if(NOT FDMC_POSITION MATCHES "^(Hall|Encoder|OpenLoop|Model)$")
    message(FATAL_ERROR "FDMC_POSITION must be Hall, Encoder, OpenLoop or Model")
endif()

if(FDMC_POSITION STREQUAL "Model")
    if(NOT DEVICE_PLATFORM STREQUAL "host")
        message(FATAL_ERROR "Model position feedback requires Host SIL")
    endif()
else()
    set(POSITION_SRC ${CMAKE_SOURCE_DIR}/PosDriver/Pos${FDMC_POSITION}.cpp)
endif()
include("platform/${DEVICE_PLATFORM}/platform.cmake")

# Include directories
include_directories(
    ${FDMC_GENERATED_DIR}
    ${CMAKE_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/platform
    ${CMAKE_SOURCE_DIR}/PosDriver
    ${FDLIB_DIR}
    ${FDLIB_DIR}/math
    ${FDLIB_DIR}/middleware
    ${FDLIB_DIR}/middleware/Fdrpc
    ${FDLIB_DIR}/middleware/Daq
    ${FDLIB_DIR}/middleware/generated
    ${FDDRV_DIR}
    ${FDMC_DIR}
    ${PMSMCONTROL_DIR}
    ${CMSIS_DSP_DIR}/Include
    ${CMSIS_CORE_DIR}/Include
    ${PLATFORM_DIR}
    ${NANOPB_DIR}
    ${THIRDPARTY_DIR}/fonts/FontAwesome7
)
target_compile_definitions(fd_drv PUBLIC SILSERVER_IP_ADDRESS="127.0.0.1")
target_include_directories(fd_drv PRIVATE ${PLATFORM_DIR})
add_subdirectory(${THIRDPARTY_DIR}/etl etl)
add_subdirectory(${CMSIS_DSP_DIR}/Source ${CMAKE_CURRENT_BINARY_DIR}/cmsis_dsp)

set(APPLICATION_SRC
    ${PMSMCONTROL_DIR}/PmsmControl.cpp
    ${PMSMCONTROL_DIR}/PmsmControlApi.cpp
    ${PMSMCONTROL_DIR}/PmsmControlFoc.cpp
    ${PMSMCONTROL_DIR}/PmsmControlScomm.cpp
    ${PMSMCONTROL_DIR}/Sys.cpp
    ${PMSMCONTROL_DIR}/FdmcRpcDef.cpp
    PosDriver/PosDriver.cpp
    ${POSITION_SRC}
    ${PLATFORM_SRC}
    ${CMAKE_SOURCE_DIR}/main.cpp
)

string(TOLOWER "${DEVICE_NAME}" FDMC_TARGET)
target_compile_definitions(fd_drv PUBLIC FDMC_TARGET="${FDMC_TARGET}")
set(MIDDLEWARE_SRC
    ${FDLIB_DIR}/middleware/FdDev/FdDev.cpp
    ${FDLIB_DIR}/middleware/generated/FdDev.npb.c
    ${FDLIB_DIR}/middleware/Abf.c
    ${DAQ_DIR}/Daq.cpp
    ${FDLIB_DIR}/middleware/generated/Daq.npb.c
    ${FDLIB_DIR}/middleware/generated/Fdrpc.npb.c
    ${FDMC_GENERATED_DIR}/Fdmc.npb.c
    ${NANOPB_DIR}/pb_common.c
    ${NANOPB_DIR}/pb_decode.c
    ${NANOPB_DIR}/pb_encode.c
)

target_link_libraries(fd_freertos PUBLIC fd_drv)
add_executable(${PROJECT_NAME} ${APPLICATION_SRC} ${CORE_SRC} ${MIDDLEWARE_SRC})
target_link_libraries(${PROJECT_NAME} PRIVATE
    fd_drv
    fd_freertos
    ${PLATFORM_LIBRARIES}
    CMSISDSP
    etl::etl
)
target_compile_definitions(${PROJECT_NAME} PRIVATE
    ${PLATFORM_DEFINITIONS}
    FDMC_POSITION_${FDMC_POSITION}
    PB_NO_ERRMSG
    PB_BUFFER_ONLY
    FONTS_DIR="${THIRDPARTY_DIR}/fonts"
    SILSERVER_IP_ADDRESS="127.0.0.1"
)
