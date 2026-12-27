find_package(Threads REQUIRED)
add_library(rtplot RtPlot.cpp)
target_compile_features(rtplot PUBLIC cxx_std_17)
target_include_directories(rtplot PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/../..")
target_link_libraries(rtplot PUBLIC Threads::Threads)

option(FD_RTPLOT_IMGUI "Build the Dear ImGui and ImPlot frontend" OFF)
if(FD_RTPLOT_IMGUI)
    set(RTPLOT_THIRDPARTY "${CMAKE_CURRENT_SOURCE_DIR}/../../../thirdparty")
    add_library(rtplot_imgui RtPlotImGui.cpp)
    target_link_libraries(rtplot_imgui PUBLIC rtplot)
    target_include_directories(rtplot_imgui PUBLIC
        "${RTPLOT_THIRDPARTY}/imgui"
        "${RTPLOT_THIRDPARTY}/implot")
endif()
