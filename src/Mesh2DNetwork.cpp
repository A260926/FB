#include "Mesh2DNetwork.h"
#include "Mesh2DNetworkInternal.h"
#include "Delay.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace stk {

// ---- Graph state helpers ----------------------------------------------------

void networkResetState( MeshNetworkState &state )
{
  for ( unsigned int i=0; i<state.delays.size(); ++i )
    state.delays[i].clear();
  state.lastLoss = 0.0;
  state.lastResidual = 0.0;
}

void networkResetDiagnostics( MeshNetworkState &state )
{
  state.lastLoss = 0.0;
  state.lastResidual = 0.0;
}

bool networkGraphEmpty( const MeshNetworkState &state )
{
  return state.empty;
}

void networkDestroy( MeshNetworkState *state )
{
  delete state;
}

// ---- Dense LU ----------------------------------------------------------------

static bool factorLU( const std::vector<double> &a, int n,
                      std::vector<double> &lu, std::vector<int> &pivot )
{
  lu = a;
  pivot.resize( n );
  for ( int i=0; i<n; ++i ) pivot[i] = i;

  for ( int k=0; k<n; ++k ) {
    int p = k;
    double best = std::abs( lu[(size_t)k*n+k] );
    for ( int r=k+1; r<n; ++r ) {
      double v = std::abs( lu[(size_t)r*n+k] );
      if ( v > best ) { best = v; p = r; }
    }
    if ( best == 0.0 ) return false;
    if ( p != k ) {
      for ( int c=0; c<n; ++c )
        std::swap( lu[(size_t)k*n+c], lu[(size_t)p*n+c] );
      std::swap( pivot[k], pivot[p] );
    }
    double piv = lu[(size_t)k*n+k];
    for ( int r=k+1; r<n; ++r ) {
      double f = lu[(size_t)r*n+k] / piv;
      lu[(size_t)r*n+k] = f;
      for ( int c=k+1; c<n; ++c )
        lu[(size_t)r*n+c] -= f * lu[(size_t)k*n+c];
    }
  }
  return true;
}

static void solveLU( const std::vector<double> &lu, const std::vector<int> &pivot,
                     int n, const std::vector<double> &b, std::vector<double> &x )
{
  for ( int i=0; i<n; ++i ) x[i] = b[pivot[i]];
  for ( int i=0; i<n; ++i ) {
    double s = x[i];
    for ( int c=0; c<i; ++c ) s -= lu[(size_t)i*n+c] * x[c];
    x[i] = s;
  }
  for ( int i=n-1; i>=0; --i ) {
    double s = x[i];
    for ( int c=i+1; c<n; ++c ) s -= lu[(size_t)i*n+c] * x[c];
    x[i] = s / lu[(size_t)i*n+i];
  }
}

// ---- System assembly --------------------------------------------------------

// Condense the zero-delay port waves out of the junction system:
//   sum_std + sum_pos sqrt(Y)u + sum_zero sqrt(Y)u = (sumY/2) V
// with u_i = (g sqrt(Y_other) V_other - g^2 sqrt(Y_i) V_i)/(1-g^2).
// After elimination: diag += g^2 Y_i/(1-g^2); off += -g sqrt(Y_i Y_j)/(1-g^2).
static void buildSystem( MeshNetworkState &s )
{
  const int n = s.nNodes;
  s.sumY.assign( n, 4.0 );
  s.zeroLinks.clear();

  for ( unsigned int li=0; li<s.links.size(); ++li ) {
    const MeshLinkRecord &L = s.links[li];
    s.sumY[L.nodeA] += L.ya;
    s.sumY[L.nodeB] += L.yb;
    if ( L.zero ) s.zeroLinks.push_back( (int) li );
  }

  s.mat.assign( (size_t)n * n, 0.0 );
  for ( int i=0; i<n; ++i )
    s.mat[(size_t)i*n+i] = 0.5 * s.sumY[i];

  for ( unsigned int z=0; z<s.zeroLinks.size(); ++z ) {
    const MeshLinkRecord &L = s.links[ s.zeroLinks[z] ];
    double denom = 1.0 - L.g*L.g;          // zero-delay g <= 0.95, so > 0
    double gg = L.g*L.g / denom;
    double off = L.g / denom;
    s.mat[(size_t)L.nodeA*n + L.nodeA] += gg * L.ya;
    s.mat[(size_t)L.nodeB*n + L.nodeB] += gg * L.yb;
    s.mat[(size_t)L.nodeA*n + L.nodeB] -= off * L.sa * L.sb;
    s.mat[(size_t)L.nodeB*n + L.nodeA] -= off * L.sa * L.sb;
  }

  s.factored = false;
  s.lu.assign( (size_t)n * n, 0.0 );
  s.pivot.assign( n, 0 );
  s.rhs.assign( n, 0.0 );
  s.sol.assign( n, 0.0 );
}

// ---- Public entry points ----------------------------------------------------

bool configureMeshNetwork( Mesh2D &m, const std::vector<MeshConnection> &links )
{
  const int NX = m.NX_, NY = m.NY_;
  const unsigned maxX = (NX > 2) ? (unsigned)(NX - 2) : 0u;
  const unsigned maxY = (NY > 2) ? (unsigned)(NY - 2) : 0u;

  // Validate the whole graph before touching any existing state.
  for ( unsigned int i=0; i<links.size(); ++i ) {
    const MeshConnection &c = links[i];
    if ( c.ax > maxX || c.ay > maxY || c.bx > maxX || c.by > maxY ) return false;
    if ( !(c.ya >= 0.1 && c.ya <= 10.0) || !(c.yb >= 0.1 && c.yb <= 10.0) ) return false;
    if ( c.delay > 512u ) return false;
    if ( !std::isfinite( c.transmission ) ) return false;
    if ( c.delay == 0 ) {
      if ( !(c.transmission > 0.0 && c.transmission <= 0.95) ) return false;
    }
    else {
      if ( !(c.transmission > 0.0 && c.transmission <= 1.0) ) return false;
    }
  }

  // An empty graph removes any installed graph and restores resizability.
  if ( links.empty() ) {
    if ( m.network_ != 0 ) {
      networkDestroy( m.network_ );
      m.network_ = 0;
    }
    // Keep an empty state so the original boundary dissipation is still
    // observable through diagnostics.
    m.network_ = new MeshNetworkState();
    m.network_->empty = true;
    m.network_->locked = false;
    m.clear();
    return true;
  }

  MeshNetworkState *st = new MeshNetworkState();
  st->empty = false;
  st->locked = true;
  st->NX = NX;
  st->NY = NY;
  st->nNodes = (NX - 1) * (NY - 1);
  st->nodeX.resize( st->nNodes );
  st->nodeY.resize( st->nNodes );
  for ( int x=0; x<NX-1; ++x )
    for ( int y=0; y<NY-1; ++y ) {
      int id = x * (NY-1) + y;
      st->nodeX[id] = x;
      st->nodeY[id] = y;
    }

  auto nodeIndex = [&]( unsigned x, unsigned y ) {
    return (int)x * (NY-1) + (int)y;
  };

  for ( unsigned int i=0; i<links.size(); ++i ) {
    const MeshConnection &c = links[i];
    MeshLinkRecord L;
    L.nodeA = nodeIndex( c.ax, c.ay );
    L.nodeB = nodeIndex( c.bx, c.by );
    L.ya = c.ya; L.yb = c.yb;
    L.sa = std::sqrt( c.ya );
    L.sb = std::sqrt( c.yb );
    L.g = c.transmission;
    L.delay = c.delay;
    L.zero = (c.delay == 0);
    L.portA = (int) st->ports.size();
    L.portB = L.portA + 1;

    MeshPosPort pa, pb;
    pa.node = L.nodeA; pa.y = L.ya; pa.s = L.sa; pa.link = (int)i; pa.side = 0;
    pb.node = L.nodeB; pb.y = L.yb; pb.s = L.sb; pb.link = (int)i; pb.side = 1;
    pa.u = pb.u = 0.0;

    if ( L.zero ) {
      L.lineA = L.lineB = -1;
      pa.inDelay = pa.outDelay = -1;
      pb.inDelay = pb.outDelay = -1;
    }
    else {
      // lineA carries g*v_A and is read at B; lineB carries g*v_B, read at A.
      L.lineA = (int) st->delays.size();
      L.lineB = L.lineA + 1;
      st->delays.push_back( Delay( L.delay, L.delay ) );
      st->delays.push_back( Delay( L.delay, L.delay ) );
      st->delays[L.lineA].setGain( L.g );
      st->delays[L.lineB].setGain( L.g );
      pa.inDelay = L.lineB; pa.outDelay = L.lineA;
      pb.inDelay = L.lineA; pb.outDelay = L.lineB;
    }

    st->ports.push_back( pa );
    st->ports.push_back( pb );
    st->links.push_back( L );
  }

  // Vector growth above can invalidate earlier copies; re-anchor indices.
  for ( unsigned int li=0; li<st->links.size(); ++li ) {
    MeshLinkRecord &L = st->links[li];
    if ( L.zero ) continue;
    st->ports[L.portA].inDelay = L.lineB; st->ports[L.portA].outDelay = L.lineA;
    st->ports[L.portB].inDelay = L.lineA; st->ports[L.portB].outDelay = L.lineB;
  }

  buildSystem( *st );

  // Factor the (dimension-independent) junction operator once.  Rendering
  // then only performs back-substitution, with no allocation or decomposition.
  st->factored = factorLU( st->mat, st->nNodes, st->lu, st->pivot );
  if ( !st->factored ) { delete st; return false; }

  // Atomic install, then start from rest (configure preserves the graph).
  if ( m.network_ != 0 ) networkDestroy( m.network_ );
  m.network_ = st;
  m.clear();

  return true;
}

double meshJunctionVelocity( const Mesh2D &m, unsigned short x, unsigned short y )
{
  if ( (int)x >= m.NX_ - 1 || (int)y >= m.NY_ - 1 ) return 0.0;
  return m.v_[x][y];
}

MeshNetworkDiagnostics meshNetworkDiagnostics( const Mesh2D &m )
{
  MeshNetworkDiagnostics d;
  const double pole = 0.05;

  double e = 0.0;  // grid wave energy in the buffer ready for next tick
  {
    const int NX = m.NX_, NY = m.NY_;
    for ( int x=0; x<NX; ++x )
      for ( int y=0; y<NY; ++y ) {
        double a, b, c, d;
        if ( m.counter_ & 1 ) {
          a=m.vxp1_[x][y]; b=m.vxm1_[x][y]; c=m.vyp1_[x][y]; d=m.vym1_[x][y];
        }
        else {
          a=m.vxp_[x][y]; b=m.vxm_[x][y]; c=m.vyp_[x][y]; d=m.vym_[x][y];
        }
        e += a*a + b*b + c*c + d*d;
      }
  }

  // Boundary one-pole storage: p/(1-p) * z^2 for each filter's last output.
  double zsum = 0.0;
  const int fny = (m.NY_ > 1) ? m.NY_ - 1 : 0;
  const int fnx = (m.NX_ > 1) ? m.NX_ - 1 : 0;
  for ( int y=0; y<fny; ++y ) {
    double z = m.filterY_[y].lastOut();
    zsum += z*z;
  }
  for ( int x=0; x<fnx; ++x ) {
    double z = m.filterX_[x].lastOut();
    zsum += z*z;
  }
  if ( pole != 1.0 ) e += (pole/(1.0-pole)) * zsum;

  if ( m.network_ != 0 ) {
    for ( unsigned int i=0; i<m.network_->delays.size(); ++i )
      e += m.network_->delays[i].energy();
    d.loss = m.network_->lastLoss;
    d.residual = m.network_->lastResidual;
  }
  else {
    d.loss = 0.0;
    d.residual = 0.0;
  }

  d.storedEnergy = e;
  return d;
}

// ---- Tick -------------------------------------------------------------------

StkFloat Mesh2D :: tickNetwork( void )
{
  // Original behaviour is preserved bit-for-bit without an installed graph.
  if ( network_ == 0 || network_->empty )
    return ((counter_ & 1) ? this->tick1() : this->tick0());

  MeshNetworkState &s = *network_;
  const int NX = NX_, NY = NY_;
  const int n = s.nNodes;

  // Select the buffer set being consumed (cur) and the set being written (nxt).
  const bool odd = (counter_ & 1) != 0;
  StkFloat (*cxp)[NYMAX] = odd ? vxp1_ : vxp_;
  StkFloat (*cxm)[NYMAX] = odd ? vxm1_ : vxm_;
  StkFloat (*cyp)[NYMAX] = odd ? vyp1_ : vyp_;
  StkFloat (*cym)[NYMAX] = odd ? vym1_ : vym_;
  StkFloat (*nxp)[NYMAX] = odd ? vxp_ : vxp1_;
  StkFloat (*nxm)[NYMAX] = odd ? vxm_ : vxm1_;
  StkFloat (*nyp)[NYMAX] = odd ? vyp_ : vyp1_;
  StkFloat (*nym)[NYMAX] = odd ? vym_ : vym1_;

  // --- Read all positive-delay incident waves before solving. ---
  for ( unsigned int p=0; p<s.ports.size(); ++p ) {
    MeshPosPort &pp = s.ports[p];
    if ( pp.inDelay >= 0 ) pp.u = s.delays[pp.inDelay].nextOut();
  }

  // --- Assemble the junction right-hand side. ---
  for ( int j=0; j<n; ++j ) {
    const int x = s.nodeX[j], y = s.nodeY[j];
    s.rhs[j] = cxp[x][y] + cxm[x+1][y] + cyp[x][y] + cym[x][y+1];
  }
  for ( unsigned int p=0; p<s.ports.size(); ++p ) {
    const MeshPosPort &pp = s.ports[p];
    if ( pp.inDelay >= 0 ) s.rhs[pp.node] += pp.s * pp.u;
  }

  // --- Solve the same-sample junction system (factors prepared at configure). ---
  if ( s.factored ) solveLU( s.lu, s.pivot, n, s.rhs, s.sol );
  else s.sol.assign( n, 0.0 );

  // Publish junction velocities.
  for ( int j=0; j<n; ++j )
    v_[s.nodeX[j]][s.nodeY[j]] = s.sol[j];

  // --- Standard four-direction outgoing waves. ---
  for ( int x=0; x<NX-1; ++x )
    for ( int y=0; y<NY-1; ++y ) {
      StkFloat v = s.sol[x*(NY-1)+y];
      nxp[x+1][y] = v - cxm[x+1][y];
      nyp[x][y+1] = v - cym[x][y+1];
      nxm[x][y]   = v - cxp[x][y];
      nym[x][y]   = v - cyp[x][y];
    }

  // --- Link outgoing waves, delay writes and link loss. ---
  double linkLoss = 0.0;
  for ( unsigned int li=0; li<s.links.size(); ++li ) {
    MeshLinkRecord &L = s.links[li];
    const double vA = s.sol[L.nodeA];
    const double vB = s.sol[L.nodeB];
    double vkA, vkB;

    if ( L.zero ) {
      double denom = 1.0 - L.g*L.g;
      double uA = (L.g * L.sb * vB - L.g*L.g * L.sa * vA) / denom;
      double uB = (L.g * L.sa * vA - L.g*L.g * L.sb * vB) / denom;
      s.ports[L.portA].u = uA;
      s.ports[L.portB].u = uB;
      vkA = L.sa * vA - uA;
      vkB = L.sb * vB - uB;
    }
    else {
      vkA = L.sa * vA - s.ports[L.portA].u;
      vkB = L.sb * vB - s.ports[L.portB].u;
      s.delays[L.lineA].tick( vkA );
      s.delays[L.lineB].tick( vkB );
    }

    linkLoss += (1.0 - L.g*L.g) * (vkA*vkA + vkB*vkB);
  }

  // --- Residuals of the actual per-junction scattering equations and the
  // same-sample zero-delay connection equations. ---
  double residual = 0.0;
  for ( int j=0; j<n; ++j ) {
    const int x = s.nodeX[j], y = s.nodeY[j];
    double rhs = cxp[x][y] + cxm[x+1][y] + cyp[x][y] + cym[x][y+1];
    for ( unsigned int p=0; p<s.ports.size(); ++p )
      if ( s.ports[p].node == j ) rhs += s.ports[p].s * s.ports[p].u;
    double lhs = 0.5 * s.sumY[j] * s.sol[j];
    double r = std::abs( lhs - rhs );
    if ( r > residual ) residual = r;
  }
  for ( unsigned int z=0; z<s.zeroLinks.size(); ++z ) {
    const MeshLinkRecord &L = s.links[ s.zeroLinks[z] ];
    double vA = s.sol[L.nodeA], vB = s.sol[L.nodeB];
    double uA = s.ports[L.portA].u, uB = s.ports[L.portB].u;
    double rA = std::abs( uA - L.g * (L.sb * vB - uB) );
    double rB = std::abs( uB - L.g * (L.sa * vA - uA) );
    if ( rA > residual ) residual = rA;
    if ( rB > residual ) residual = rB;
  }

  // --- Boundary one-pole reflection, in the original update order. ---
  double boundaryLoss = 0.0;
  for ( int y=0; y<NY-1; ++y ) {
    StkFloat x = cxm[0][y], z = filterY_[y].lastOut(), a = filterY_[y].getGain();
    StkFloat out = filterY_[y].tick( x );
    nxp[0][y] = out;
    nxm[NX-1][y] = cxp[NX-1][y];
    boundaryLoss += (1.0-a*a)*x*x + 0.05*(a*x-z)*(a*x-z);
  }
  for ( int x=0; x<NX-1; ++x ) {
    StkFloat yv = cym[x][0], z = filterX_[x].lastOut(), a = filterX_[x].getGain();
    StkFloat out = filterX_[x].tick( yv );
    nyp[x][0] = out;
    nym[x][NY-1] = cyp[x][NY-1];
    boundaryLoss += (1.0-a*a)*yv*yv + 0.05*(a*yv-z)*(a*yv-z);
  }

  // --- Output at the far corner, matching the original path. ---
  StkFloat outsamp = cxp[NX-1][NY-2] + cyp[NX-2][NY-1];

  // Book-keeping: loss is what the prescribed formulas say was dissipated
  // this tick; diagnostics recompute stored energy directly.
  s.lastLoss = linkLoss + boundaryLoss;
  s.lastResidual = residual;

  return outsamp;
}

} // stk namespace
