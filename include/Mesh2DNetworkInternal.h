#pragma once

// Production-side representation of the optional inter-junction network.
// Not part of the public contract (include/Mesh2DNetwork.h); this header is
// shared only by src/Mesh2D.cpp and src/Mesh2DNetwork.cpp.

#include "Mesh2DNetwork.h"
#include "Delay.h"
#include <vector>

namespace stk {

// One attached port at a scattering junction.  Positive-delay ports read
// their incident wave from inDelay and write their outgoing wave into
// outDelay (the two directed lines of the same connection).
struct MeshPosPort {
  int node;
  double y;
  double s;          // sqrt(y)
  int link;
  int side;          // 0 -> A end, 1 -> B end
  int inDelay;       // -1 for a zero-delay port
  int outDelay;
  double u;          // this tick's incident wave (positive-delay ports)
};

struct MeshLinkRecord {
  int nodeA;
  int nodeB;
  double ya, yb;
  double sa, sb;
  double g;
  unsigned int delay;
  bool zero;
  int portA, portB;
  int lineA, lineB;  // lineA carries g*v_A (read at B), lineB carries g*v_B
};

struct MeshNetworkState {
  MeshNetworkState()
    : empty(true), locked(false), NX(0), NY(0), nNodes(0), factored(false),
      lastLoss(0.0), lastResidual(0.0) {}

  bool empty;
  bool locked;
  int NX, NY;
  int nNodes;

  std::vector<int> nodeX, nodeY;   // node index -> scattering coordinate
  std::vector<double> sumY;        // total admittance per junction
  std::vector<MeshPosPort> ports;
  std::vector<MeshLinkRecord> links;
  std::vector<Delay> delays;       // two directed lines per positive link
  std::vector<int> zeroLinks;

  // Dense junction system after elimination of the zero-delay port waves.
  std::vector<double> mat;         // row-major nNodes x nNodes
  std::vector<double> lu;          // packed LU factors
  std::vector<int> pivot;
  bool factored;

  // Per-tick workspace; sized once at configure time.
  std::vector<double> rhs;
  std::vector<double> sol;

  double lastLoss;
  double lastResidual;
};

void networkDestroy( MeshNetworkState *state );
void networkResetState( MeshNetworkState &state );
void networkResetDiagnostics( MeshNetworkState &state );
bool networkGraphEmpty( const MeshNetworkState &state );

} // stk namespace
