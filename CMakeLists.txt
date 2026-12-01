cmake_minimum_required(VERSION 3.1.3)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project (RenderHelp VERSION 1.0.0)

file(GLOB SAMPLE_HEAD_FILE ${CMAKE_CURRENT_SOURCE_DIR}/*.h)
file(GLOB SAMPLE_SOURCE_FILE ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
# subsurface.cpp 是无 main 的生产实现，不能当作独立示例可执行文件
list(REMOVE_ITEM SAMPLE_SOURCE_FILE
     ${CMAKE_CURRENT_SOURCE_DIR}/subsurface.cpp)

foreach(SAMPLE_MAIN_FILE IN LISTS SAMPLE_SOURCE_FILE)
    get_filename_component(SAMPLE_NAME ${SAMPLE_MAIN_FILE} NAME_WE)
    add_executable(${SAMPLE_NAME} ${SAMPLE_MAIN_FILE} ${SAMPLE_HEAD_FILE})
endforeach()

# 屏幕空间次表面散射：例程与任务测试
add_executable(subsurface_example
    examples/subsurface.cpp subsurface.cpp subsurface.h RenderHelp.h)
add_executable(subsurface_target
    tests/subsurface_target.cpp subsurface.cpp task_support/driver.c
    subsurface.h RenderHelp.h task_support/check.h)
