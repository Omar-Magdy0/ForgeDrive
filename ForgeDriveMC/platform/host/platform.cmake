cmake_minimum_required(VERSION 3.20)

# Host platform module used by top-level CMake via add_subdirectory(platform/host).
set(IMGUI_DIR ${THIRDPARTY_DIR}/imgui)
set(IMPLOT_DIR ${THIRDPARTY_DIR}/implot)
set(IMGUIFD_DIR ${THIRDPARTY_DIR}/ImGuiFileDialog)

set(HOST_COMMON_INCLUDES
    ${CMAKE_CURRENT_LIST_DIR}
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
    ${IMPLOT_DIR}
    ${IMGUIFD_DIR}
    ${FDLIB_DIR}/fd
    ${FDLIB_DIR}/middleware
    ${FDDRV_DIR}
)

set(IMGUI_SRC
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/imgui.cpp
    ${IMPLOT_DIR}/implot_items.cpp
    ${IMPLOT_DIR}/implot.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
    ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp
    ${IMGUIFD_DIR}/ImGuiFileDialog.cpp
)

set(platform_src
    ${CMAKE_CURRENT_LIST_DIR}/platform.cpp
    ${CMAKE_CURRENT_LIST_DIR}/Mc3p.cpp
    ${CMAKE_CURRENT_LIST_DIR}/SilScope.cpp
    ${CMAKE_CURRENT_LIST_DIR}/SilGui.cpp
)

find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
find_package(OpenGL REQUIRED)
find_package(glfw3 REQUIRED)
find_package(HDF5 REQUIRED COMPONENTS C CXX)

target_sources(fd_freertos PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/port.cpp
    ${FREERTOS_DIR}/portable/ThirdParty/GCC/Posix/utils/wait_for_event.c
)

target_include_directories(fd_freertos PUBLIC
    ${FREERTOS_DIR}/portable/ThirdParty/GCC/Posix
    ${FREERTOS_DIR}/portable/ThirdParty/GCC/Posix/utils
)

set(FD_RTPLOT_IMGUI ON)
add_subdirectory(${FDLIB_DIR}/util/rtplot ${CMAKE_CURRENT_BINARY_DIR}/rtplot)
add_library(imgui STATIC ${IMGUI_SRC})
target_include_directories(imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends) 

set(PLATFORM_SRC ${platform_src} )
set(PLATFORM_DIR  
    ${HOST_COMMON_INCLUDES}
    ${HDF5_INCLUDE_DIRS}
    ${CMSISCORE}/Include
)
set(PLATFORM_DEFINITIONS
    projCOVERAGE_TEST=0
    projENABLE_TRACING=0
    ETL_THROW_EXCEPTIONS
    ETL_VERBOSE_ERRORS
    ETL_CHECK_PUSH_POP
)
set(PLATFORM_LIBRARIES
    ${HDF5_LIBRARIES}
    ${HDF5_CXX_LIBRARIES}
    Threads::Threads
    OpenGL::GL
    glfw
    rtplot_imgui
    imgui
)



add_executable(SilScopeTests EXCLUDE_FROM_ALL
    ${CMAKE_CURRENT_LIST_DIR}/test_SilScope.cpp
    ${CMAKE_CURRENT_LIST_DIR}/SilScope.cpp)
target_include_directories(SilScopeTests PRIVATE ${HDF5_INCLUDE_DIRS})
target_link_libraries(SilScopeTests PRIVATE rtplot_imgui imgui ${HDF5_CXX_LIBRARIES})
