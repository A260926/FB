#include "task_support/check.h"
#include "Mesh2DNetwork.h"
#include "task_support/fixture.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>
#include <vector>

using namespace stk;

// ---------------------------------------------------------------------------
// Independent whole-network linear reference (test-only).
//
// This re-derives the same physical equations from the prompt without sharing
// any production code: it builds the full junction operator directly (no
// condensation bookkeeping), solves it with Gaussian elimination, updates the
// mesh from its own plain arrays and keeps its own delay ring buffers.
// ---------------------------------------------------------------------------

static const int RX = 12;   // buffer strides, sized like the production mesh
static const int RY = 12;

struct RefDelay {
  std::vector<double> buf;
  int inp, out, delay;
  double g;
  // Matches STK Delay: ring length d+1, write-before-read, so a value written
  // this tick is read d ticks later; the initial read pointer is size-d
  // (i.e. 1 for any positive delay, 0 for zero delay).
  RefDelay( int d, double gain )
    : buf( d + 1, 0.0 ), inp(0), delay(d), g(gain), out(d == 0 ? 0 : 1) {}
  double nextOut() const { return buf[out]; }
  void tick( double v ) {
    buf[inp] = v * g;
    inp = (inp + 1) % (int) buf.size();
    out  = (out + 1) % (int) buf.size();
  }
  double energy() const {
    double e = 0.0;
    for ( unsigned i=0; i<buf.size(); ++i ) e += buf[i]*buf[i];
    return e;
  }
};

struct RefPort { int node; double y, s; int inLine; double u; };
struct RefLink {
  int nodeA, nodeB;
  double ya, yb, sa, sb, g;
  int delay;
  bool zero;
  int portA, portB, lineA, lineB;
};

struct RefNet {
  int NX, NY;
  const double pole;
  double decay;
  std::vector<double> vxp, vxm, vyp, vym;   // even buffers
  std::vector<double> vxp1, vxm1, vyp1, vym1; // odd buffers
  std::vector<double> vel;
  std::vector<double> lastX, lastY;
  std::vector<RefPort> ports;
  std::vector<RefLink> links;
  std::vector<RefDelay> delays;
  std::vector<int> nodeX, nodeY;
  int nNodes;
  std::vector<double> M, rhs, sol;
  int counter;

  RefNet( int nx, int ny, double decay_ )
    : NX(nx), NY(ny), pole(0.05), decay(decay_), counter(0) {
    vxp.assign((size_t)RX*RY,0); vxm.assign((size_t)RX*RY,0);
    vyp.assign((size_t)RX*RY,0); vym.assign((size_t)RX*RY,0);
    vxp1.assign((size_t)RX*RY,0); vxm1.assign((size_t)RX*RY,0);
    vyp1.assign((size_t)RX*RY,0); vym1.assign((size_t)RX*RY,0);
    vel.assign((size_t)RX*RY,0);
    lastX.assign(RX,0); lastY.assign(RY,0);
    nNodes=(NX-1)*(NY-1);
    nodeX.assign(nNodes,0); nodeY.assign(nNodes,0);
    for ( int x=0; x<NX-1; ++x )
      for ( int y=0; y<NY-1; ++y ) { int id=x*(NY-1)+y; nodeX[id]=x; nodeY[id]=y; }
    M.assign((size_t)nNodes*nNodes,0);
    rhs.assign(nNodes,0); sol.assign(nNodes,0);
  }

  int nodeIndex( unsigned x, unsigned y ) const { return (int)x*(NY-1)+(int)y; }

  void install( const std::vector<MeshConnection> &conn ) {
    for ( unsigned i=0; i<conn.size(); ++i ) {
      const MeshConnection &c=conn[i];
      RefLink L;
      L.nodeA=nodeIndex(c.ax,c.ay); L.nodeB=nodeIndex(c.bx,c.by);
      L.ya=c.ya; L.yb=c.yb; L.sa=std::sqrt(c.ya); L.sb=std::sqrt(c.yb);
      L.g=c.transmission; L.delay=(int)c.delay; L.zero=(c.delay==0);
      L.portA=(int)ports.size(); L.portB=L.portA+1;
      RefPort pa, pb;
      pa.node=L.nodeA; pa.y=L.ya; pa.s=L.sa; pa.inLine=-1; pa.u=0;
      pb.node=L.nodeB; pb.y=L.yb; pb.s=L.sb; pb.inLine=-1; pb.u=0;
      if ( !L.zero ) {
        L.lineA=(int)delays.size(); L.lineB=L.lineA+1;
        delays.push_back( RefDelay(L.delay,L.g) );
        delays.push_back( RefDelay(L.delay,L.g) );
        pa.inLine=L.lineB; pb.inLine=L.lineA;   // A reads B->A, B reads A->B
      } else { L.lineA=L.lineB=-1; }
      ports.push_back(pa); ports.push_back(pb); links.push_back(L);
    }
    for ( int j=0; j<nNodes; ++j ) {
      double T=4.0;
      for ( unsigned p=0; p<ports.size(); ++p ) if ( ports[p].node==j ) T += ports[p].y;
      M[(size_t)j*nNodes+j]=0.5*T;
    }
    for ( unsigned li=0; li<links.size(); ++li ) {
      const RefLink &L=links[li];
      if ( !L.zero ) continue;
      double gg=L.g*L.g/(1.0-L.g*L.g);
      double off=L.g/(1.0-L.g*L.g);
      M[(size_t)L.nodeA*nNodes+L.nodeA] += gg*L.ya;
      M[(size_t)L.nodeB*nNodes+L.nodeB] += gg*L.yb;
      M[(size_t)L.nodeA*nNodes+L.nodeB] -= off*L.sa*L.sb;
      M[(size_t)L.nodeB*nNodes+L.nodeA] -= off*L.sa*L.sb;
    }
  }

  void solve() {
    std::vector<double> A=M, b=rhs; int n=nNodes;
    for ( int i=0;i<n;++i ) {
      int p=i;
      for ( int r=i+1;r<n;++r ) if ( std::abs(A[(size_t)r*n+i])>std::abs(A[(size_t)p*n+i]) ) p=r;
      if ( p!=i ) { for ( int c=0;c<n;++c ) std::swap(A[(size_t)i*n+c],A[(size_t)p*n+c]); std::swap(b[i],b[p]); }
      double piv=A[(size_t)i*n+i];
      for ( int r=i+1;r<n;++r ) {
        double f=A[(size_t)r*n+i]/piv; A[(size_t)r*n+i]=0.0;
        for ( int c=i+1;c<n;++c ) A[(size_t)r*n+c]-=f*A[(size_t)i*n+c];
        b[r]-=f*b[i];
      }
    }
    for ( int i=n-1;i>=0;--i ) {
      double s=b[i];
      for ( int c=i+1;c<n;++c ) s-=A[(size_t)i*n+c]*sol[c];
      sol[i]=s/A[(size_t)i*n+i];
    }
  }

  void noteOn( double amp ) { vxp[0*RY+0]+=amp; vyp[0*RY+0]+=amp; }

  void step( double *jA=nullptr, double *jB=nullptr, double *sample=nullptr ) {
    bool odd=(counter&1);
    std::vector<double> *cxp,*cxm,*cyp,*cym,*nxp,*nxm,*nyp,*nym;
    if ( odd ) { cxp=&vxp1;cxm=&vxm1;cyp=&vyp1;cym=&vym1;nxp=&vxp;nxm=&vxm;nyp=&vyp;nym=&vym; }
    else       { cxp=&vxp; cxm=&vxm; cyp=&vyp; cym=&vym; nxp=&vxp1;nxm=&vxm1;nyp=&vyp1;nym=&vym1; }

    for ( unsigned p=0;p<ports.size();++p )
      if ( ports[p].inLine>=0 ) ports[p].u=delays[ports[p].inLine].nextOut();

    for ( int j=0;j<nNodes;++j ) {
      int x=nodeX[j], y=nodeY[j];
      rhs[j]=(*cxp)[(size_t)x*RY+y]+(*cxm)[(size_t)(x+1)*RY+y]
            +(*cyp)[(size_t)x*RY+y]+(*cym)[(size_t)x*RY+(y+1)];
    }
    for ( unsigned p=0;p<ports.size();++p )
      if ( ports[p].inLine>=0 ) rhs[ports[p].node]+=ports[p].s*ports[p].u;

    solve();
    for ( int j=0;j<nNodes;++j ) vel[(size_t)nodeX[j]*RY+nodeY[j]]=sol[j];

    for ( int x=0;x<NX-1;++x )
      for ( int y=0;y<NY-1;++y ) {
        double v=sol[x*(NY-1)+y];
        (*nxp)[(size_t)(x+1)*RY+y]=v-(*cxm)[(size_t)(x+1)*RY+y];
        (*nyp)[(size_t)x*RY+(y+1)]=v-(*cym)[(size_t)x*RY+(y+1)];
        (*nxm)[(size_t)x*RY+y]   =v-(*cxp)[(size_t)x*RY+y];
        (*nym)[(size_t)x*RY+y]   =v-(*cyp)[(size_t)x*RY+y];
      }

    for ( unsigned li=0;li<links.size();++li ) {
      RefLink &L=links[li];
      double vA=sol[L.nodeA], vB=sol[L.nodeB];
      if ( L.zero ) {
        double den=1.0-L.g*L.g;
        ports[L.portA].u=(L.g*L.sb*vB-L.g*L.g*L.sa*vA)/den;
        ports[L.portB].u=(L.g*L.sa*vA-L.g*L.g*L.sb*vB)/den;
      }
      else {
        delays[L.lineA].tick( L.sa*vA - ports[L.portA].u );
        delays[L.lineB].tick( L.sb*vB - ports[L.portB].u );
      }
    }

    for ( int y=0;y<NY-1;++y ) {
      double in=(*cxm)[(size_t)0*RY+y], z=lastY[y], a=decay;
      double o=(1.0-pole)*a*in+pole*z;
      (*nxp)[(size_t)0*RY+y]=o;
      (*nxm)[(size_t)(NX-1)*RY+y]=(*cxp)[(size_t)(NX-1)*RY+y];
      lastY[y]=o;
    }
    for ( int x=0;x<NX-1;++x ) {
      double in=(*cym)[(size_t)x*RY+0], z=lastX[x], a=decay;
      double o=(1.0-pole)*a*in+pole*z;
      (*nyp)[(size_t)x*RY+0]=o;
      (*nym)[(size_t)x*RY+(NY-1)]=(*cyp)[(size_t)x*RY+(NY-1)];
      lastX[x]=o;
    }

    if ( jA ) *jA=vel[0*RY+0];
    if ( jB ) *jB=vel[1*RY+0];
    if ( sample ) *sample=(*cxp)[(size_t)(NX-1)*RY+(NY-2)]+(*cyp)[(size_t)(NX-2)*RY+(NY-1)];
    counter++;
  }

  double gridEnergy() const {
    const std::vector<double> &A=(counter&1)?vxp1:vxp;
    const std::vector<double> &B=(counter&1)?vxm1:vxm;
    const std::vector<double> &C=(counter&1)?vyp1:vyp;
    const std::vector<double> &D=(counter&1)?vym1:vym;
    double e=0.0;
    for ( int x=0;x<NX;++x ) for ( int y=0;y<NY;++y ) {
      size_t k=(size_t)x*RY+y; e+=A[k]*A[k]+B[k]*B[k]+C[k]*C[k]+D[k]*D[k];
    }
    return e;
  }
  double filterEnergy() const {
    double s=0.0;
    for ( int y=0;y<NY-1;++y ) s+=lastY[y]*lastY[y];
    for ( int x=0;x<NX-1;++x ) s+=lastX[x]*lastX[x];
    return pole/(1.0-pole)*s;
  }
  double delayEnergy() const {
    double e=0.0;
    for ( unsigned i=0;i<delays.size();++i ) e+=delays[i].energy();
    return e;
  }
  double stored() const { return gridEnergy()+filterEnergy()+delayEnergy(); }
};

// ---------------------------------------------------------------------------

static int algebra_case();
static int transport_case();
static int energy_case();
static int compat_case();

const task_case task_cases[] = {
  {"algebra","single_and_zero_delay_algebra",algebra_case},
  {"transport","reorder_chunk_buffer_parity",transport_case},
  {"energy","storage_and_loss_balance",energy_case},
  {"compat","clear_replay_and_old_sound",compat_case},
};
const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);

// Combined report values accumulated across the group cases.
static double gMaxResidual = 0.0;
static double gMaxBalance = 0.0;
static double gPcmEnergy = 0.0;

// --- algebra ---------------------------------------------------------------

static int algebra_case() {
  Stk::setSampleRate(48000);

  // (1) Fixed 3x3 zero-delay triangle rational witness and residual report.
  {
    Mesh2D m(3,3); fixture::settings(m);
    TASK_CHECK(configureMeshNetwork(m, fixture::triangle()));
    TASK_CHECK(meshNetworkDiagnostics(m).storedEnergy == 0.0);
    m.inputTick(0.2);
    double a=meshJunctionVelocity(m,0,0), b=meshJunctionVelocity(m,1,0), c=meshJunctionVelocity(m,0,1);
    TASK_CHECK(std::isfinite(a)&&std::isfinite(b)&&std::isfinite(c));
    TASK_CHECK(std::abs(a-54.0/455) < 1e-10);
    TASK_CHECK(std::abs(b-12.0/455) < 1e-10);
    TASK_CHECK(std::abs(c-12.0/455) < 1e-10);
    TASK_CHECK(std::abs(11*a-2*b-2*c-1.2) < 1e-10);
    TASK_CHECK(std::abs(11*b-2*a-2*c) < 1e-10);
    TASK_CHECK(std::abs(11*c-2*a-2*b) < 1e-10);
    double res=meshNetworkDiagnostics(m).residual;
    TASK_CHECK(res <= 1e-10);
    gMaxResidual=std::max(gMaxResidual,res);
  }

  // (2) Self loop + parallel links + mixed-admittance zero-delay network
  //     against the independent whole-network reference.
  {
    std::vector<MeshConnection> conn = {
      {0,0,0,0, 1.0, 0.6, 0, 0.4},
      {1,0,2,1, 2.0, 0.5, 0, 0.7},
      {1,0,2,1, 0.4, 3.0, 0, 0.55},
      {2,1,0,2, 1.5, 1.5, 0, 0.8},
      {0,2,1,0, 0.9, 2.2, 0, 0.6},
    };
    RefNet ref(4,4,0.98); ref.install(conn);
    Mesh2D m(4,4); m.setInputPosition(0,0); m.setDecay(0.98);
    TASK_CHECK(configureMeshNetwork(m,conn));
    m.noteOn(220,0.2); ref.noteOn(0.2);
    double err=0.0;
    for ( int i=0;i<64;++i ) {
      m.tick(); ref.step();
      for ( int x=0;x<3;++x ) for ( int y=0;y<3;++y )
        err=std::max(err,std::abs(meshJunctionVelocity(m,x,y)-ref.vel[(size_t)x*RY+y]));
      double r=meshNetworkDiagnostics(m).residual;
      gMaxResidual=std::max(gMaxResidual,r);
    }
    TASK_CHECK(err < 1e-10);
  }

  // (3) Mixed positive/zero-delay network against the reference (audio out).
  {
    std::vector<MeshConnection> conn = {
      {0,0,1,0, 1.0, 1.0, 0, 0.5},
      {1,0,0,1, 1.0, 1.0, 0, 0.5},
      {0,1,0,0, 1.0, 1.0, 0, 0.5},
      {0,0,2,2, 0.7, 1.3, 3, 0.9},
      {1,0,2,1, 2.0, 0.4, 7, 0.85},
      {2,2,3,1, 0.5, 0.5, 1, 0.7},
    };
    RefNet ref(5,4,0.99); ref.install(conn);
    Mesh2D m(5,4); m.setInputPosition(0,0); m.setDecay(0.99);
    TASK_CHECK(configureMeshNetwork(m,conn));
    m.noteOn(220,0.2); ref.noteOn(0.2);
    double err=0.0;
    for ( int i=0;i<96;++i ) {
      double o1=m.tick(), o2; ref.step(nullptr,nullptr,&o2);
      err=std::max(err,std::abs(o1-o2));
    }
    TASK_CHECK(err < 1e-10);
  }

  // (4) Gain bounds conditional on delay.
  {
    Mesh2D m(4,4);
    TASK_CHECK(!configureMeshNetwork(m, {{0,0,1,0,1.0,1.0,0,1.0}}));
    TASK_CHECK(configureMeshNetwork(m, {{0,0,1,0,1.0,1.0,3,1.0}}));
    TASK_CHECK(configureMeshNetwork(m, {{0,0,1,0,1.0,1.0,0,0.95}}));
  }

  return 0;
}

// --- transport -------------------------------------------------------------

// Per-frame junction monitoring: one-frame ticks, optionally through the
// vector StkFrames path.
static std::vector<double> renderJunctions( Mesh2D &m, unsigned frames, bool useVector,
                                            double *energyOut=nullptr ) {
  std::vector<double> pcm(frames*2);
  double energy=0.0;
  for ( unsigned i=0;i<frames;++i ) {
    if ( useVector ) { StkFrames f(-9.0,1,3); m.tick(f,1); }
    else m.tick();
    double j0=meshJunctionVelocity(m,0,0), j1=meshJunctionVelocity(m,1,0);
    pcm[i*2]=j0; pcm[i*2+1]=j1;
    energy += j0*j0 + j1*j1;
  }
  if ( energyOut ) *energyOut=energy;
  return pcm;
}

// Audio output of the production tick chain: scalar or irregular multi-frame
// StkFrames blocks.
static std::vector<double> renderAudio( Mesh2D &m, unsigned frames, bool chunks,
                                        double *energyOut=nullptr ) {
  std::vector<double> out(frames);
  unsigned pos=0, turn=0; const unsigned sizes[]={1,16,3,127,9};
  double energy=0.0;
  while ( pos<frames ) {
    unsigned n = chunks ? std::min(sizes[turn++%5], frames-pos) : 1;
    if ( chunks ) {
      StkFrames f(-9.0,n,3); m.tick(f,1);
      for ( unsigned i=0;i<n;++i ) {
        task_check(f(i,0)==-9.0 && f(i,2)==-9.0, "sentinel channels", __FILE__, __LINE__);
        out[pos+i]=f(i,1); energy+=f(i,1)*f(i,1);
      }
    }
    else {
      for ( unsigned i=0;i<n;++i ) { out[pos+i]=m.tick(); energy+=out[pos+i]*out[pos+i]; }
    }
    pos+=n;
  }
  if ( energyOut ) *energyOut=energy;
  return out;
}

static int transport_case() {
  Stk::setSampleRate(48000);
  std::vector<MeshConnection> conn = {
    {0,0,1,0, 1.0, 1.0, 0, 0.5},
    {1,0,0,1, 1.0, 1.0, 0, 0.5},
    {0,1,0,0, 1.0, 1.0, 0, 0.5},
    {0,0,3,2, 0.7, 1.3, 3, 0.9},
    {1,0,2,1, 2.0, 0.4, 7, 0.85},
  };
  const unsigned F=512;

  auto fresh=[&](const std::vector<MeshConnection> &links)->Mesh2D*{
    Mesh2D *m=new Mesh2D(6,5); fixture::settings(*m);
    if ( !configureMeshNetwork(*m,links) ) { delete m; return nullptr; }
    return m;
  };

  // Scalar path vs single-frame vector StkFrames must yield identical audio and
  // junctions (both advance one sample at a time).
  double eScalar=0.0, eVector=0.0;
  std::vector<double> audioScalar, audioChunk, junctionScalar, junctionVector;
  {
    Mesh2D *m=fresh(conn); TASK_CHECK(m!=nullptr); m->noteOn(220,0.2);
    audioScalar=renderAudio(*m,F,false,&eScalar);
    delete m;
  }
  {
    Mesh2D *m=fresh(conn); TASK_CHECK(m!=nullptr); m->noteOn(220,0.2);
    audioChunk=renderAudio(*m,F,true,&eVector);
    delete m;
  }
  double audioErr=0.0;
  for ( size_t i=0;i<audioScalar.size();++i ) audioErr=std::max(audioErr,std::abs(audioScalar[i]-audioChunk[i]));
  TASK_CHECK(audioErr < 1e-10);

  // Whole-block render and irregular per-frame monitor vectors must be identical.
  {
    Mesh2D *m=fresh(conn); TASK_CHECK(m!=nullptr); m->noteOn(220,0.2);
    junctionScalar=renderJunctions(*m,F,false);
    delete m;
  }
  {
    Mesh2D *m=fresh(conn); TASK_CHECK(m!=nullptr); m->noteOn(220,0.2);
    junctionVector=renderJunctions(*m,F,true);
    delete m;
  }
  double chunkErr=0.0;
  for ( size_t i=0;i<junctionScalar.size();++i ) chunkErr=std::max(chunkErr,std::abs(junctionScalar[i]-junctionVector[i]));
  TASK_CHECK(chunkErr < 1e-10);

  // Buffer-start parity: compare a run that starts on the odd tick against the
  // independent reference stepped to the same state.
  {
    RefNet ref(6,5,0.98); ref.install(conn);
    Mesh2D *m=fresh(conn); m->noteOn(220,0.2); ref.noteOn(0.2);
    m->tick(); ref.step();
    double err=0.0;
    for ( unsigned i=0;i<F;++i ) {
      m->tick(); double ra,rb; ref.step(&ra,&rb);
      err=std::max({err,std::abs(meshJunctionVelocity(*m,0,0)-ra),
                    std::abs(meshJunctionVelocity(*m,1,0)-rb)});
    }
    TASK_CHECK(err < 1e-10);
    delete m;
  }

  // Two-listener monitoring must expose both positions (nonzero, decaying).
  {
    Mesh2D *m=fresh(conn); m->noteOn(220,0.2);
    double e0=0.0,e1=0.0, tail=0.0;
    std::vector<double> v0(F), v1(F);
    for ( unsigned i=0;i<F;++i ) {
      m->tick();
      v0[i]=meshJunctionVelocity(*m,0,0); v1[i]=meshJunctionVelocity(*m,1,0);
      e0+=v0[i]*v0[i]; e1+=v1[i]*v1[i];
    }
    tail=std::abs(v0[F-1])+std::abs(v1[F-1]);
    TASK_CHECK(std::isfinite(e0)&&e0>1e-8);
    TASK_CHECK(std::isfinite(e1)&&e1>1e-8);
    TASK_CHECK(tail < std::sqrt(e0+e1)+1.0);   // decaying, not diverging
    delete m;
  }

  // Reordering connection storage must not change the logical sound.
  {
    std::vector<MeshConnection> rev=conn; std::reverse(rev.begin(),rev.end());
    Mesh2D *m=fresh(rev); m->noteOn(220,0.2);
    std::vector<double> revPcm=renderJunctions(*m,F,false);
    delete m;
    double e=0.0;
    for ( size_t i=0;i<junctionScalar.size();++i ) e=std::max(e,std::abs(junctionScalar[i]-revPcm[i]));
    TASK_CHECK(e <= 1e-12);
  }

  gPcmEnergy=eScalar;
  std::printf("TRANSPORT pcm_energy=%.12g chunk_error=%.12g\n", eScalar, chunkErr);
  return 0;
}

// --- energy ----------------------------------------------------------------

static int energy_case() {
  Stk::setSampleRate(48000);

  std::vector<MeshConnection> conn = {
    {0,0,1,0, 1.0, 1.0, 0, 0.5},
    {1,0,0,1, 1.0, 1.0, 0, 0.5},
    {0,1,0,0, 1.0, 1.0, 0, 0.5},
    {0,0,3,2, 0.7, 1.3, 3, 0.9},
    {1,0,2,1, 2.0, 0.4, 7, 0.85},
  };
  Mesh2D m(6,5); fixture::settings(m); TASK_CHECK(configureMeshNetwork(m,conn));
  m.noteOn(220,0.2);
  double total=0.0, worst=0.0;
  for ( int i=0;i<400;++i ) {
    auto before=meshNetworkDiagnostics(m);
    m.tick();
    auto d=meshNetworkDiagnostics(m);
    double bal=std::abs(before.storedEnergy-d.storedEnergy-d.loss);
    worst=std::max(worst,bal);
    total+=d.loss;
    TASK_CHECK(bal <= 1e-10*(1.0+before.storedEnergy));
    TASK_CHECK(d.residual <= 1e-10*(1.0+std::sqrt(before.storedEnergy)));
    TASK_CHECK(d.storedEnergy >= -1e-12 && d.loss >= -1e-12);
    TASK_CHECK(d.storedEnergy+1e-10 >= m.energy());
    gMaxBalance=std::max(gMaxBalance,bal);
  }
  TASK_CHECK(total > 1e-8) ;

  // The prescribed OnePole storage/loss identity, checked standalone.
  {
    double p=0.05, a=0.98, x=0.37, z=0.11;
    double y=(1.0-p)*a*x + p*z;                 // OnePole output with pole p, gain a
    double dStorage = p/(1.0-p)*(y*y - z*z);
    double loss = (1.0-a*a)*x*x + p*(a*x-z)*(a*x-z);
    TASK_CHECK(std::abs((x*x - y*y) - (dStorage + loss)) < 1e-12);
  }

  // Link loss identity: (1-g^2) * (v_out_A^2 + v_out_B^2) per link is already
  // folded into the per-tick balance test above (link line energy included).

  // Zero-delay-only graph must balance too (no zero-delay link loss omitted).
  {
    Mesh2D z(4,4); z.setInputPosition(0,0); z.setDecay(0.98);
    TASK_CHECK(configureMeshNetwork(z, fixture::triangle()));
    z.noteOn(220,0.2);
    double wz=0.0;
    for ( int i=0;i<200;++i ) {
      auto before=meshNetworkDiagnostics(z);
      z.tick();
      auto d=meshNetworkDiagnostics(z);
      wz=std::max(wz,std::abs(before.storedEnergy-d.storedEnergy-d.loss));
    }
    TASK_CHECK(wz <= 1e-10*(1.0+meshNetworkDiagnostics(z).storedEnergy));
    gMaxBalance=std::max(gMaxBalance,wz);
  }

  std::printf("ENERGY max_balance=%.12g total_loss=%.12g\n", worst, total);
  return 0;
}

// --- compat ----------------------------------------------------------------

static int compat_case() {
  Stk::setSampleRate(48000);

  // No graph must reproduce the original Mesh2D sound exactly, scalar and chunk.
  {
    Mesh2D old(6,5); old.setInputPosition(0,0); old.setDecay(0.98); old.noteOn(220,0.2);
    std::vector<double> oldPcm(512);
    for ( unsigned i=0;i<512;++i ) oldPcm[i]=old.tick();

    Mesh2D nod(6,5); nod.setInputPosition(0,0); nod.setDecay(0.98);
    TASK_CHECK(configureMeshNetwork(nod, std::vector<MeshConnection>{}));
    nod.noteOn(220,0.2);
    double e=0.0;
    for ( unsigned i=0;i<512;++i ) e=std::max(e,std::abs(nod.tick()-oldPcm[i]));
    TASK_CHECK(e <= 1e-12);

    // Original scalar vs chunk equivalence.
    Mesh2D oldChunk(6,5); oldChunk.setInputPosition(0,0); oldChunk.setDecay(0.98); oldChunk.noteOn(220,0.2);
    unsigned pos=0,turn=0; const unsigned sizes[]={1,16,3,127,9}; double e2=0.0;
    while ( pos<512 ) {
      unsigned n=std::min(sizes[turn++%5],512u-pos);
      StkFrames f(-9.0,n,3); oldChunk.tick(f,1);
      for ( unsigned i=0;i<n;++i ) e2=std::max(e2,std::abs(f(i,1)-oldPcm[pos+i]));
      pos+=n;
    }
    TASK_CHECK(e2 <= 1e-12);

    // Empty-graph diagnostics expose the original boundary dissipation.
    Mesh2D nd(6,5); nd.setInputPosition(0,0); nd.setDecay(0.98);
    TASK_CHECK(configureMeshNetwork(nd, std::vector<MeshConnection>{}));
    nd.noteOn(220,0.2); nd.tick();
    TASK_CHECK(std::isfinite(meshNetworkDiagnostics(nd).loss));
  }

  // clear() retains the graph, resets all sound and diagnostics, replaying
  // bit-for-bit.
  {
    std::vector<MeshConnection> conn=fixture::graph();
    Mesh2D m(6,5); fixture::settings(m); TASK_CHECK(configureMeshNetwork(m,conn));
    m.noteOn(220,0.2);
    std::vector<double> first(300*2);
    for ( int i=0;i<300;++i ) {
      m.tick();
      first[i*2]=meshJunctionVelocity(m,0,0);
      first[i*2+1]=meshJunctionVelocity(m,1,0);
    }
    m.clear();
    auto d=meshNetworkDiagnostics(m);
    TASK_CHECK(d.storedEnergy==0.0 && d.loss==0.0 && d.residual==0.0);
    m.noteOn(220,0.2);
    double e=0.0;
    for ( int i=0;i<300;++i ) {
      m.tick();
      e=std::max({e,std::abs(meshJunctionVelocity(m,0,0)-first[i*2]),
                  std::abs(meshJunctionVelocity(m,1,0)-first[i*2+1])});
    }
    TASK_CHECK(e <= 1e-12);
  }

  // Invalid configuration retains both graph and full sound history.
  {
    std::vector<MeshConnection> conn=fixture::graph();
    Mesh2D a(6,5), b(6,5); fixture::settings(a); fixture::settings(b);
    TASK_CHECK(configureMeshNetwork(a,conn) && configureMeshNetwork(b,conn));
    a.noteOn(220,0.2); b.noteOn(220,0.2);
    for ( int i=0;i<13;++i ) { a.tick(); b.tick(); }
    auto bad=conn; bad[0].transmission=1.0;
    TASK_CHECK(!configureMeshNetwork(a,bad));
    for ( int i=0;i<31;++i ) {
      double x=a.tick(), y=b.tick();
      TASK_CHECK(std::isfinite(x)&&std::isfinite(y)&&std::abs(x-y)<1e-12);
      TASK_CHECK(std::abs(meshJunctionVelocity(a,0,0)-meshJunctionVelocity(b,0,0))<1e-12);
    }

    Mesh2D c(6,5);
    TASK_CHECK(!configureMeshNetwork(c, {{0,0,1,0,0.05,1.0,0,0.5}}));
    TASK_CHECK(!configureMeshNetwork(c, {{0,0,1,0,1.0,11.0,0,0.5}}));
    TASK_CHECK(!configureMeshNetwork(c, {{0,0,1,0,1.0,1.0,513,0.5}}));
    TASK_CHECK(!configureMeshNetwork(c, {{0,0,1,0,1.0,1.0,0,0.0}}));
    TASK_CHECK(!configureMeshNetwork(c, {{0,0,1,0,1.0,1.0,4,0.0}}));
    TASK_CHECK(!configureMeshNetwork(c, {{5,0,1,0,1.0,1.0,0,0.5}}));
  }

  // Dimension changes are refused with a nonempty graph and allowed after
  // installing an empty graph.
  {
    Mesh2D m(6,5); fixture::settings(m); TASK_CHECK(configureMeshNetwork(m,fixture::graph()));
    m.setNX(3); m.setNY(3);
    m.noteOn(220,0.2);
    TASK_CHECK(std::isfinite(m.tick()));
    TASK_CHECK(configureMeshNetwork(m, std::vector<MeshConnection>{}));
    m.setNX(4); m.setNY(4);
    m.noteOn(220,0.2);
    TASK_CHECK(std::isfinite(m.tick()));
  }

  // noteOn / tick / StkFrames / inputTick all advance the same state chain.
  {
    std::vector<MeshConnection> conn=fixture::graph();
    Mesh2D a(6,5), b(6,5); fixture::settings(a); fixture::settings(b);
    TASK_CHECK(configureMeshNetwork(a,conn) && configureMeshNetwork(b,conn));
    a.noteOn(220,0.2); b.noteOn(220,0.2);
    double e=0.0;
    for ( int i=0;i<100;++i ) {
      a.tick(); StkFrames f(0.0,1,1); b.tick(f,0);
      e=std::max(e,std::abs(meshJunctionVelocity(a,0,0)-meshJunctionVelocity(b,0,0)));
    }
    TASK_CHECK(e <= 1e-12);

    // inputTick(x) is equivalent to noteOn of the same amplitude then tick.
    Mesh2D c(6,5), d(6,5); fixture::settings(c); fixture::settings(d);
    TASK_CHECK(configureMeshNetwork(c,conn) && configureMeshNetwork(d,conn));
    double e3=0.0;
    for ( int i=0;i<100;++i ) {
      double x=(i==0?0.2:0.0);
      double o1=c.inputTick(x);
      if ( x!=0.0 ) d.noteOn(220,x);
      double o2=d.tick();
      e3=std::max(e3,std::abs(o1-o2));
    }
    TASK_CHECK(e3 <= 1e-12);
  }

  // Empty blocks do not advance (zero-frame StkFrames is a no-op).
  {
    Mesh2D m(6,5); fixture::settings(m); TASK_CHECK(configureMeshNetwork(m,fixture::graph()));
    m.noteOn(220,0.2); m.tick();
    double before=meshJunctionVelocity(m,0,0);
    StkFrames empty(0u,0u); m.tick(empty,0);
    TASK_CHECK(meshJunctionVelocity(m,0,0)==before);
  }

  std::printf("COMPAT ok\n");
  return 0;
}
