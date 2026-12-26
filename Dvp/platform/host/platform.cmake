# fd_drv exports the host runtime dependencies.
target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_LIST_DIR}")
if(DVP_PROCEDURE STREQUAL "Mc3p")
    target_sources(${target} PRIVATE "${CMAKE_CURRENT_LIST_DIR}/Mc3p.cpp")
endif()
