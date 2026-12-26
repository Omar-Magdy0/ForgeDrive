# fd_drv supplies CMSIS startup, system initialization and interrupt vectors.
target_sources(${target} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../syscalls.c"
    "${CMAKE_CURRENT_LIST_DIR}/../sysmem.c"
    ${CMAKE_CURRENT_LIST_DIR}/../arm/arm_it.c
)
target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_LIST_DIR}")
target_link_libraries(${target} PRIVATE ${TOOLCHAIN_LINK_LIBRARIES})
add_custom_command(TARGET ${target} POST_BUILD
    COMMAND "${CMAKE_OBJCOPY}" -O binary "$<TARGET_FILE:${target}>" "${target}.bin"
    BYPRODUCTS "${target}.bin" VERBATIM)
