#pragma once
#include "Mesh2D.h"
#include <vector>
namespace stk {
struct MeshConnection {
 unsigned short ax, ay, bx, by;
 double ya, yb;
 unsigned int delay;
 double transmission;
};
struct MeshNetworkDiagnostics {
 double storedEnergy;  // Current grid + both directed delay lines + boundary filters.
 double loss;          // Last tick's link + boundary dissipation, zero after clear/configure.
 double residual;      // Maximum absolute last-tick scattering/link equation residual.
};
// Define in src/Mesh2DNetwork.cpp; integrate with the original Mesh2D tick state.
bool configureMeshNetwork(Mesh2D &, const std::vector<MeshConnection> &);
double meshJunctionVelocity(const Mesh2D &, unsigned short x, unsigned short y);
MeshNetworkDiagnostics meshNetworkDiagnostics(const Mesh2D &);
}
