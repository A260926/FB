#!/bin/bash
set -euo pipefail
mkdir -p .task-build
for file in TriMesh_bounding.cc TriMesh_stats.cc TriMesh_connectivity.cc TriMesh_grid.cc TriMesh_io.cc TriMesh_normals.cc TriMesh_pointareas.cc TriMesh_tstrips.cc KDtree.cc remove.cc reorder_verts.cc subdiv.cc; do
  c++ -std=c++11 -O1 -Iinclude -c "libsrc/$file" -o ".task-build/${file%.cc}.o"
done
ar rcs .task-build/libtrimesh.a .task-build/TriMesh_bounding.o .task-build/TriMesh_stats.o .task-build/TriMesh_connectivity.o .task-build/TriMesh_grid.o .task-build/TriMesh_io.o .task-build/TriMesh_normals.o .task-build/TriMesh_pointareas.o .task-build/TriMesh_tstrips.o .task-build/KDtree.o .task-build/remove.o .task-build/reorder_verts.o .task-build/subdiv.o
