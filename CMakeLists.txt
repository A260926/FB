cmake_minimum_required(VERSION 3.13)

project(basic_cfd CXX)

add_library(cfd
  INTERFACE
    include/ftcs_scheme_1d.hpp
    include/lax_scheme_1d.hpp
    include/lax_wendroff_scheme_1d.hpp
    include/first_order_upwind_scheme_1d.hpp
    include/second_order_upwind_scheme_1d.hpp
    include/harten_yee_tvd_scheme_1d.hpp
    include/muscl_tvd_scheme_1d.hpp
    include/advection_equation_solver_1d.hpp
    include/file_writer.hpp
  )
target_include_directories(cfd INTERFACE
  include/
  vendor/eigen/
  vendor/fmt/include/
)
target_compile_definitions(cfd INTERFACE FMT_HEADER_ONLY EIGEN_MPL2_ONLY)
target_compile_features(cfd INTERFACE cxx_std_17)
target_compile_options(cfd
  INTERFACE
    $<$<CXX_COMPILER_ID:GNU>:-Wall -Wextra -Wpedantic>
    $<$<CXX_COMPILER_ID:Clang>:-Wall -Wextra -Wpedantic>
    $<$<CXX_COMPILER_ID:MSVC>:/W3>
    $<$<CXX_COMPILER_ID:Intel>:$<IF:$<PLATFORM_ID:Windows>,/W3,-w3>>
    $<$<CXX_COMPILER_ID:IntelLLVM>:$<IF:$<PLATFORM_ID:Windows>,/W3,-w3>>
  )

add_executable(advection_1d src/advection_1d.cpp)
target_link_libraries(advection_1d
  PRIVATE
    cfd    
  )