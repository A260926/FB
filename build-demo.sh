#!/bin/bash
set -eu
"${CXX:-clang++}" -std=c++17 -O0 -DEIGEN_DONT_PARALLELIZE -Ivendor/eigen \
  -Iheat2D/mesh -Iheat2D/bc -Iheat2D/solver -Iheat2D/solver/fdm \
  heat2D/mesh/StructuredMesh2D.cpp heat2D/solver/SpatialDiscretization2D.cpp \
  heat2D/solver/fdm/FiniteDifference2D.cpp "$1" -o "$2"
