# Optional only while the requested implementation is absent. The target
# wrapper requires all four files, and the executable links their real symbols.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/integrators/replica_exchange.cpp")
 target_sources(pbrt PRIVATE src/integrators/replica_exchange.cpp)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/replica_exchange_cases.cpp" AND
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/examples/replica_exchange.cpp")
 add_executable(task_cases task_support/driver.c tests/replica_exchange_cases.cpp)
 set_source_files_properties(task_support/driver.c PROPERTIES LANGUAGE CXX)
 target_link_libraries(task_cases ${ALL_PBRT_LIBS})
 target_include_directories(task_cases PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
 add_executable(task_replica task_support/replica_consumer.cpp examples/replica_exchange.cpp)
 target_link_libraries(task_replica ${ALL_PBRT_LIBS})
 target_include_directories(task_replica PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
add_executable(task_pfm repro/pfm_check.cpp)
