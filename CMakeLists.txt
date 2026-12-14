cmake_minimum_required(VERSION 3.20)
project(firesim LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Tipo de build" FORCE)
endif()
# O CMake usa -O3 por padrão em Release; o projeto mede com -O2 (requisito da disciplina).
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")

find_package(OpenMP REQUIRED)

# ---------------------------------------------------------------------------
# fire_core: grade, regras, RNG, CLI e a simulação SERIAL.
# Compilada SEM -fopenmp de propósito: assim a versão serial é comprovadamente
# livre de OpenMP (um #pragma omp esquecido aqui vira só um warning de pragma
# desconhecido, nunca código paralelo escondido no baseline do speedup).
# ---------------------------------------------------------------------------
add_library(fire_core STATIC
  src/grid.cpp
  src/cli.cpp
  src/sim_serial.cpp
)
target_include_directories(fire_core PUBLIC src)
target_compile_options(fire_core PUBLIC -Wall -Wextra)

# ---------------------------------------------------------------------------
# fire_omp: tudo que usa OpenMP (a simulação paralela e a medição de tempo
# com omp_get_wtime).
# ---------------------------------------------------------------------------
add_library(fire_omp STATIC
  src/runner.cpp
  src/sim_omp.cpp
)
target_link_libraries(fire_omp PUBLIC fire_core OpenMP::OpenMP_CXX)

add_executable(firesim src/main.cpp src/demo.cpp)
target_link_libraries(firesim PRIVATE fire_omp)

enable_testing()
add_executable(test_serial tests/test_serial.cpp)
target_link_libraries(test_serial PRIVATE fire_omp)
add_test(NAME serial COMMAND test_serial)

add_executable(test_parallel tests/test_parallel.cpp)
target_link_libraries(test_parallel PRIVATE fire_omp)
add_test(NAME parallel_equals_serial COMMAND test_parallel)
