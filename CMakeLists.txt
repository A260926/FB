cmake_minimum_required(VERSION 3.5)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project (RenderHelp VERSION 1.0.0 LANGUAGES C CXX)

file(GLOB SAMPLE_HEAD_FILE ${CMAKE_CURRENT_SOURCE_DIR}/*.h)

# tone_map.cpp 是没有 main 的生产库，单独编译为静态库
add_library(tone_map STATIC tone_map.cpp)
target_include_directories(tone_map PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# 根目录其余 sample_*.cpp 各自是独立示例
file(GLOB SAMPLE_SOURCE_FILE ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
foreach(SAMPLE_MAIN_FILE IN LISTS SAMPLE_SOURCE_FILE)
	get_filename_component(SAMPLE_NAME ${SAMPLE_MAIN_FILE} NAME_WE)
	if(SAMPLE_NAME STREQUAL "tone_map")
		continue()
	endif()
	add_executable(${SAMPLE_NAME} ${SAMPLE_MAIN_FILE} ${SAMPLE_HEAD_FILE})
endforeach()

# 梯度域压缩示例：真实几何 + 材质，输出 capture.ppm / compressed.ppm
add_executable(tone_map_example examples/tone_map.cpp)
target_link_libraries(tone_map_example PRIVATE tone_map)

# 任务测试：main 由 task_support/driver.c 提供；该文件按 run.sh 的约定
# 用 C++ 编译器编译（其中符号是 C++ 链接），故显式指定语言为 CXX
add_executable(tone_target
	task_support/driver.c
	tests/tone_target.cpp)
set_source_files_properties(task_support/driver.c PROPERTIES LANGUAGE CXX)
target_link_libraries(tone_target PRIVATE tone_map)
