#pragma once
#include "Mesh2DNetwork.h"
#include <cstddef>
#include <vector>
namespace fixture {
constexpr std::size_t frames=2048;
inline std::vector<stk::MeshConnection> triangle() {
 return {{0,0,1,0,1,1,0,0.5},{1,0,0,1,1,1,0,0.5},{0,1,0,0,1,1,0,0.5}};
}
inline std::vector<stk::MeshConnection> graph() {
 auto links=triangle();links.push_back({0,0,3,2,0.7,1.3,3,0.9});
 links.push_back({1,0,2,1,2.0,0.4,7,0.85});return links;
}
inline void settings(stk::Mesh2D &m) {m.setInputPosition(0,0);m.setDecay(0.98);}
}
// examples/mesh_network.cpp: two listeners (0,0),(1,0), frame-major doubles.
int meshNetworkExample(double *interleaved, std::size_t frames);
