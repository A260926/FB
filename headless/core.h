#pragma once
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <new>
#include <vector>

static bool track_heap;
static std::size_t requested_heap;

void *count_malloc(std::size_t count) {
  if (track_heap)
    requested_heap += count;
  return std::malloc(count);
}

void *count_realloc(void *value, std::size_t count) {
  if (track_heap)
    requested_heap += count;
  return std::realloc(value, count);
}

#include <Eigen/Core>
#include <Eigen/LU>
#include <Eigen/SparseCore>
#include <Eigen/IterativeLinearSolvers>

void *operator new(std::size_t count) {
  if (void *p = count_malloc(count == 0 ? 1 : count))
    return p;
  throw std::bad_alloc();
}

void *operator new[](std::size_t count) { return ::operator new(count); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }

#include <glm/vec2.hpp>
#include <glm/common.hpp>
int SIZE=1;
#include "include/src/algebra.h"
#include "include/src/space.h"
#include "include/src/time.h"
