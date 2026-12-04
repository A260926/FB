cmake_minimum_required(VERSION 3.1.3)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project (RenderHelp VERSION 1.0.0)

file(GLOB SAMPLE_HEAD_FILE ${CMAKE_CURRENT_SOURCE_DIR}/*.h)
file(GLOB SAMPLE_SOURCE_FILE ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)

# tone_map.cpp 是库实现，不是独立示例；链接进示例程序即可。
list(REMOVE_ITEM SAMPLE_SOURCE_FILE ${CMAKE_CURRENT_SOURCE_DIR}/tone_map.cpp)
add_library(tone_map STATIC tone_map.cpp)
target_include_directories(tone_map PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

foreach(SAMPLE_MAIN_FILE IN LISTS SAMPLE_SOURCE_FILE)
    get_filename_component(SAMPLE_NAME ${SAMPLE_MAIN_FILE} NAME_WE)
    add_executable(${SAMPLE_NAME} ${SAMPLE_MAIN_FILE} ${SAMPLE_HEAD_FILE})
    target_link_libraries(${SAMPLE_NAME} tone_map)
endforeach()

# 额外示例：HDR 捕获 + 梯度域压缩
add_executable(tone_map_example examples/tone_map.cpp ${SAMPLE_HEAD_FILE})
target_link_libraries(tone_map_example tone_map)
