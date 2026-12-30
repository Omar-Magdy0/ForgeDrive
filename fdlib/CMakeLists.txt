cmake_minimum_required(VERSION 3.16)
project(ForgeDriveTests LANGUAGES C CXX)
enable_testing()

option(FD_TEST_ASAN "Enable AddressSanitizer for host tests" OFF)
set(FDLIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

include(FetchContent)
FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.8.1
)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
FetchContent_MakeAvailable(Catch2)
include(Catch)
add_subdirectory(../thirdparty/etl etl EXCLUDE_FROM_ALL)

function(add_fd_test target)
    add_executable(${target} ${ARGN})
    set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_link_libraries(${target} PRIVATE Catch2::Catch2WithMain)

    if(FD_TEST_ASAN)
        target_compile_options(${target} PRIVATE -fsanitize=address -fno-omit-frame-pointer)
        target_link_options(${target} PRIVATE -fsanitize=address)
    endif()

    catch_discover_tests(${target} PROPERTIES TIMEOUT 10)
endfunction()

find_package(Threads REQUIRED)
add_fd_test(tick_tests test/driver/test_tick.cpp
    "${FDLIB_DIR}/driver/host/Drv.cpp"
    "${FDLIB_DIR}/driver/host/AdcCommon.cpp"
    "${FDLIB_DIR}/driver/host/Systick.cpp"
)
target_include_directories(tick_tests PRIVATE "${FDLIB_DIR}/fd")
target_include_directories(tick_tests SYSTEM PRIVATE "${FDLIB_DIR}/driver")
target_link_libraries(tick_tests PRIVATE Threads::Threads)

add_fd_test(ring_tests test/fd/test_ring.cpp test/fd/test_cring.cpp)
target_include_directories(ring_tests SYSTEM PRIVATE "${FDLIB_DIR}/driver")
target_include_directories(ring_tests PRIVATE "${FDLIB_DIR}")
target_link_libraries(ring_tests PRIVATE etl::etl Threads::Threads)

add_fd_test(abf_tests
    test/middleware/test_ABFStream.cpp
    test/middleware/test_abf.c
    "${FDLIB_DIR}/middleware/Abf.c"
)
target_compile_features(abf_tests PRIVATE c_std_99)
target_include_directories(abf_tests PRIVATE "${FDLIB_DIR}/middleware")

set(NANOPB_TEST_SOURCES
    "${FDLIB_DIR}/middleware/generated/Daq.npb.c"
    "${FDLIB_DIR}/../thirdparty/nanopb/pb_common.c"
    "${FDLIB_DIR}/../thirdparty/nanopb/pb_encode.c"
    "${FDLIB_DIR}/../thirdparty/nanopb/pb_decode.c"
)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
# Exercise FDGEN output with deterministic socket input and no listening port.
set(USB_TEST_DIR "${CMAKE_CURRENT_BINARY_DIR}/usbxch")
set(USB_GENERATED "${USB_TEST_DIR}/generated")
set(FDGEN_SHARED_DEPENDS
    driver/Gen/Gen.py driver/Gen/Api.j2 driver/Gen/Config.py driver/Gen/Drv.py driver/Gen/Field.py driver/Gen/Render.py
    driver/Gen/AdcCommon.py driver/Gen/Adc.py driver/Gen/Gpio.py driver/Gen/Hall.py driver/Gen/Encoder.py
    driver/Gen/Timer.py driver/Gen/Uart.py driver/Gen/Usbxch.py driver/Gen/Mc3p.py
)
add_custom_command(
    OUTPUT "${USB_TEST_DIR}/Usbxch.cpp" "${USB_GENERATED}/Usbxch.h"
    COMMAND "${Python3_EXECUTABLE}" "${FDLIB_DIR}/driver/Gen/Gen.py"
            "${FDLIB_DIR}/test/driver/UsbxchCfg.py" -d host -o "${USB_GENERATED}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${USB_GENERATED}/Usbxch.cpp" "${USB_TEST_DIR}/Usbxch.cpp"
    DEPENDS test/driver/UsbxchCfg.py ${FDGEN_SHARED_DEPENDS}
            driver/host/Gen/Dev.py driver/host/Gen/Gen.py driver/host/Gen/Adc.py
            driver/host/Gen/Gpio.py driver/host/Gen/Uart.py driver/host/Gen/Usbxch.py
            driver/Usbxch.h driver/host/Usbxch.cpp driver/Drv.h
    VERBATIM
)
add_fd_test(usbxch_tests test/driver/test_usbxch.cpp
    "${USB_TEST_DIR}/Usbxch.cpp" "${FDLIB_DIR}/middleware/Abf.c")
target_include_directories(usbxch_tests PRIVATE test/driver/usbxch
    "${USB_GENERATED}" fd middleware)

set(GPIO_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/generated/gpio")
add_custom_command(
    OUTPUT "${GPIO_GENERATED}/Gpio.cpp" "${GPIO_GENERATED}/Drv.cpp"
    COMMAND "${Python3_EXECUTABLE}" "${FDLIB_DIR}/driver/Gen/Gen.py"
            "${FDLIB_DIR}/test/driver/GpioCfg.py" -d host -o "${GPIO_GENERATED}"
    DEPENDS test/driver/GpioCfg.py ${FDGEN_SHARED_DEPENDS}
            driver/host/Gen/Dev.py driver/host/Gen/Gen.py driver/host/Gen/Adc.py
            driver/host/Gen/Gpio.py driver/host/Gen/Uart.py driver/host/Gen/Usbxch.py driver/host/Gen/Input.j2 driver/host/SilTick.h
            driver/Gpio.h driver/Drv.h driver/DrvAtomic.h driver/host/Gpio.cpp driver/host/Drv.cpp
    VERBATIM
)
add_fd_test(gpio_tests test/driver/test_gpio.cpp "${GPIO_GENERATED}/Gpio.cpp" "${GPIO_GENERATED}/Drv.cpp")
target_include_directories(gpio_tests PRIVATE "${GPIO_GENERATED}" fd)
target_link_libraries(gpio_tests PRIVATE Threads::Threads)

set(POSITION_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/generated/position")
add_custom_command(
    OUTPUT "${POSITION_GENERATED}/Hall.cpp" "${POSITION_GENERATED}/Encoder.cpp" "${POSITION_GENERATED}/Drv.cpp"
    COMMAND "${Python3_EXECUTABLE}" "${FDLIB_DIR}/driver/Gen/Gen.py"
            "${FDLIB_DIR}/test/driver/PositionCfg.py" -d host -o "${POSITION_GENERATED}"
    DEPENDS test/driver/PositionCfg.py ${FDGEN_SHARED_DEPENDS}
            driver/host/Gen/Dev.py driver/host/Gen/Gen.py driver/host/Gen/Adc.py
            driver/host/Gen/Gpio.py driver/host/Gen/Uart.py driver/host/Gen/Usbxch.py driver/host/Gen/Input.j2 driver/host/SilTick.h
            driver/Hall.h driver/Encoder.h driver/Drv.h driver/DrvAtomic.h
            driver/host/Hall.cpp driver/host/Encoder.cpp driver/host/Drv.cpp
    VERBATIM
)
add_fd_test(position_tests test/driver/test_position.cpp
    "${POSITION_GENERATED}/Hall.cpp" "${POSITION_GENERATED}/Encoder.cpp" "${POSITION_GENERATED}/Drv.cpp")
target_include_directories(position_tests PRIVATE "${POSITION_GENERATED}" fd)
target_link_libraries(position_tests PRIVATE Threads::Threads)

set(RPC_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/generated/rpc")
set(RPC_SCHEMA "${CMAKE_CURRENT_SOURCE_DIR}/test/middleware/TestRpc.proto")
set(RPC_TOOLS "${CMAKE_CURRENT_SOURCE_DIR}/../tools")
add_custom_command(
    OUTPUT "${RPC_GENERATED}/TestRpc.npb.c" "${RPC_GENERATED}/TestRpc.npb.h"
           "${RPC_GENERATED}/TestRpc.rpc.h"
    COMMAND "${Python3_EXECUTABLE}" "${RPC_TOOLS}/Middleware.py" --generate-rpc
            "${RPC_SCHEMA}" "${RPC_GENERATED}"
    DEPENDS "${RPC_SCHEMA}" "${RPC_TOOLS}/Middleware.py"
            "${FDLIB_DIR}/middleware/Fdrpc/Fdrpc.proto"
            "${FDLIB_DIR}/middleware/Fdrpc/protoc-gen-fdrpc.py"
            "${FDLIB_DIR}/middleware/generated/Fdrpc_pb2.py"
    VERBATIM
)

add_fd_test(rpc_tests
    "${RPC_GENERATED}/TestRpc.npb.c"
    test/middleware/test_rpc.cpp
    "${FDLIB_DIR}/driver/host/Drv.cpp"
    "${FDLIB_DIR}/driver/host/AdcCommon.cpp"
    "${FDLIB_DIR}/middleware/FdDev/FdDev.cpp"
    "${FDLIB_DIR}/middleware/generated/FdDev.npb.c"
    "${FDLIB_DIR}/middleware/generated/Fdrpc.npb.c"
    ${NANOPB_TEST_SOURCES}
)
target_include_directories(rpc_tests SYSTEM PRIVATE "${FDLIB_DIR}/driver")
target_include_directories(rpc_tests PRIVATE
    "${FDLIB_DIR}/fd"
    "${FDLIB_DIR}/middleware" "${FDLIB_DIR}/middleware/Fdrpc" "${FDLIB_DIR}/middleware/generated" ../thirdparty/nanopb "${RPC_GENERATED}"
)
target_link_libraries(rpc_tests PRIVATE etl::etl Threads::Threads)

add_fd_test(daq_tests
    "${FDLIB_DIR}/driver/host/Drv.cpp"
    "${FDLIB_DIR}/driver/host/AdcCommon.cpp"
    "${FDLIB_DIR}/middleware/Daq/DaqDecoder.cpp"
    ${NANOPB_TEST_SOURCES}
    "${FDLIB_DIR}/../ForgeTool/DaqReceiver.cpp"
    test/middleware/test_daq.cpp
    "${FDLIB_DIR}/middleware/Daq/Daq.cpp"
    "${FDLIB_DIR}/middleware/Abf.c"
)
target_include_directories(daq_tests SYSTEM PRIVATE "${FDLIB_DIR}/driver")
target_include_directories(daq_tests PRIVATE
    "${FDLIB_DIR}/fd" "${FDLIB_DIR}/middleware"
    "${FDLIB_DIR}/middleware/Daq" "${FDLIB_DIR}/middleware/generated"
    ../thirdparty/nanopb ../ForgeTool ../ForgeDriveMC/PmsmControl
)
target_link_libraries(daq_tests PRIVATE etl::etl Threads::Threads)
foreach(target atomic_tests atomic_fallback_tests)
    add_fd_test(${target} test/fd/test_atomic.cpp test/fd/test_atomic.c)
    target_compile_features(${target} PRIVATE c_std_99)
    target_include_directories(${target} PRIVATE "${FDLIB_DIR}" "${FDLIB_DIR}/fd")
    # The driver header contains device macros expanded by the firmware generator.
    target_include_directories(${target} SYSTEM PRIVATE "${FDLIB_DIR}/driver")
endforeach()
target_compile_definitions(atomic_fallback_tests PRIVATE FD_USE_NATIVE_ATOMICS=0 FD_HAS_STD_ATOMIC=0)

add_subdirectory(util/rtplot)
add_fd_test(rtplot_tests test/util/test_rtplot.cpp)
target_link_libraries(rtplot_tests PRIVATE rtplot)
if(FD_RTPLOT_IMGUI)
    set(RTPLOT_GUI_DIR "${FDLIB_DIR}/../thirdparty")
    add_fd_test(rtplot_imgui_tests
        test/util/test_rtplot_imgui.cpp
        ${RTPLOT_GUI_DIR}/imgui/imgui.cpp
        ${RTPLOT_GUI_DIR}/imgui/imgui_draw.cpp
        ${RTPLOT_GUI_DIR}/imgui/imgui_tables.cpp
        ${RTPLOT_GUI_DIR}/imgui/imgui_widgets.cpp
        ${RTPLOT_GUI_DIR}/implot/implot.cpp
        ${RTPLOT_GUI_DIR}/implot/implot_items.cpp)
    target_link_libraries(rtplot_imgui_tests PRIVATE rtplot_imgui)
    if(FD_RTPLOT_HDF)
        find_package(HDF5 REQUIRED COMPONENTS CXX)
        target_include_directories(rtplot_imgui_tests PRIVATE ${HDF5_INCLUDE_DIRS})
        target_link_libraries(rtplot_imgui_tests PRIVATE ${HDF5_CXX_LIBRARIES})
    endif()
endif()

option(FD_TEST_HDF "Enable HDF5 recording tests when HDF5 is available" ON)
if(FD_TEST_HDF)
    find_package(HDF5 QUIET COMPONENTS CXX)
    if(HDF5_FOUND)
        if(NOT TARGET hdfUtil)
            add_subdirectory(util/HdfUtil)
        endif()
        target_sources(daq_tests PRIVATE ../ForgeTool/DaqTool.cpp)
        target_compile_features(daq_tests PRIVATE cxx_std_20)
        target_compile_definitions(daq_tests PRIVATE TEST_DAQ_TOOL)
        target_include_directories(daq_tests PRIVATE ../ForgeTool ${HDF5_INCLUDE_DIRS})
        target_link_libraries(daq_tests PRIVATE rtplot hdfUtil ${HDF5_CXX_LIBRARIES})
        add_executable(hdf_benchmark EXCLUDE_FROM_ALL test/util/bench_hdf.cpp)
        target_link_libraries(hdf_benchmark PRIVATE hdfUtil)
        add_fd_test(hdf_tests test/util/test_hdf.cpp)
        target_include_directories(hdf_tests PRIVATE ${HDF5_INCLUDE_DIRS})
        target_link_libraries(hdf_tests PRIVATE hdfUtil ${HDF5_CXX_LIBRARIES})
    endif()
endif()
