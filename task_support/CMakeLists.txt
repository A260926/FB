cmake_minimum_required(VERSION 3.14)
project(Support LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_FLAGS_RELEASE "-O1 -DNDEBUG")
set(SUITESPARSE OFF CACHE BOOL "Use bundled Eigen only" FORCE)
add_library(Eigen3::Eigen INTERFACE IMPORTED GLOBAL)
set_target_properties(Eigen3::Eigen PROPERTIES
  INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/../deps/eigen")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/.." gc)
# Build the real production closure used by this CPU task, retaining the full
# upstream tree on disk. Avoid unrelated parameterizers, I/O, and point clouds.
get_target_property(all_production_sources geometry-central SOURCES)
set(closure_names
  surface_mesh.cpp manifold_surface_mesh.cpp halfedge_factories.cpp
  surface_mesh_factories.cpp base_geometry_interface.cpp
  intrinsic_geometry_interface.cpp extrinsic_geometry_interface.cpp
  embedded_geometry_interface.cpp vertex_position_geometry.cpp
  edge_length_geometry.cpp marching_triangles.cpp exact_geodesics.cpp
  exact_geodesic_helpers.cpp surface_point.cpp barycentric_vector.cpp
  mesh_graph_algorithms.cpp linear_algebra_utilities.cpp utilities.cpp
  quaternion.cpp disjoint_sets.cpp elementary_geometry.cpp tri_tri_intersect.cpp
  geodesic_contours.cpp)
set(closure_sources "")
foreach(source IN LISTS all_production_sources)
  get_filename_component(source_name "${source}" NAME)
  if(source_name IN_LIST closure_names)
    list(APPEND closure_sources "${source}")
  endif()
endforeach()
set_property(TARGET geometry-central PROPERTY SOURCES "${closure_sources}")
add_executable(baseline_probe baseline.cpp)
target_link_libraries(baseline_probe PRIVATE geometry-central)
option(TASK_TARGET "Build the implementation's new tests and example" OFF)
if(TASK_TARGET)
  foreach(required IN ITEMS src/surface/geodesic_contours.cpp
      task_tests/geodesic_contours.cpp examples/geodesic_contours.cpp)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../${required}")
      message(FATAL_ERROR "Missing required implementation file: ${required}")
    endif()
  endforeach()
  get_target_property(production_sources geometry-central SOURCES)
  set(contours_in_library OFF)
  foreach(source IN LISTS production_sources)
    get_filename_component(source_name "${source}" NAME)
    if(source_name STREQUAL "geodesic_contours.cpp")
      set(contours_in_library ON)
    endif()
  endforeach()
  if(NOT contours_in_library)
    message(FATAL_ERROR "geodesic_contours.cpp must be in the production library")
  endif()
  set_source_files_properties(driver.c PROPERTIES LANGUAGE CXX)
  add_executable(target ../task_tests/geodesic_contours.cpp driver.c)
  target_include_directories(target PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
  target_link_libraries(target PRIVATE geometry-central)
  add_executable(contour_example ../examples/geodesic_contours.cpp)
  target_link_libraries(contour_example PRIVATE geometry-central)
endif()
