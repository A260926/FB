#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

using mapbox::SphereMesh;
using mapbox::SpherePoint;
using mapbox::SphereRings;
using P3 = SpherePoint;

static const double PI = 3.14159265358979323846;

static P3 sub(P3 a, P3 b) { return {a[0]-b[0], a[1]-b[1], a[2]-b[2]}; }
static P3 add(P3 a, P3 b) { return {a[0]+b[0], a[1]+b[1], a[2]+b[2]}; }
static P3 cross(P3 a, P3 b) { return {a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]}; }
static double dot(P3 a, P3 b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
static double len(P3 a) { return std::sqrt(dot(a,a)); }
static P3 norm(P3 a) { double l=len(a); return {a[0]/l,a[1]/l,a[2]/l}; }
static P3 slerp(P3 a, P3 b, double t) {
    double c = std::max(-1.0,std::min(1.0,dot(a,b)));
    double th = std::acos(c);
    if (th < 1e-14) return norm(add(a,b));
    double s = std::sin(th);
    return norm(add({a[0]*std::sin((1-t)*th)/s, a[1]*std::sin((1-t)*th)/s, a[2]*std::sin((1-t)*th)/s},
                    {b[0]*std::sin(t*th)/s, b[1]*std::sin(t*th)/s, b[2]*std::sin(t*th)/s}));
}
static P3 ll(double lonDeg, double latDeg) {
    double lo = lonDeg*PI/180, la = latDeg*PI/180;
    return {std::cos(la)*std::cos(lo), std::cos(la)*std::sin(lo), std::sin(la)};
}

static int failures = 0;
#define CHECK(cond) do { if(!(cond)){ std::printf("FAIL %s:%d  %s\n",__FILE__,__LINE__,#cond); ++failures; } } while(0)

static bool approx(double a, double b, double eps=1e-9){ return std::abs(a-b) <= eps; }

// ---------- independent gap metric ----------
static double segMinR(P3 a, P3 b){
    P3 d = sub(b,a); double dd=dot(d,d);
    if (dd < 1e-24) return len(a);
    double u = std::max(0.0,std::min(1.0,-dot(a,d)/dd));
    return len(add(a,{d[0]*u,d[1]*u,d[2]*u}));
}
static double triMinR(P3 a, P3 b, P3 c){
    P3 ab=sub(b,a), ac=sub(c,a), n=cross(ab,ac); double nn=dot(n,n);
    double best = std::min({len(a),len(b),len(c),segMinR(a,b),segMinR(b,c),segMinR(c,a)});
    if (nn < 1e-24) return best;
    double t = dot(a,n)/nn;
    P3 p = {n[0]*t,n[1]*t,n[2]*t};
    double wa = dot(cross(sub(c,b),sub(p,b)),n)/nn;
    double wb = dot(cross(sub(a,c),sub(p,c)),n)/nn;
    double wc = 1-wa-wb;
    if (wa>=-1e-10 && wb>=-1e-10 && wc>=-1e-10) best = std::min(best,len(p));
    return best;
}

// ---------- spherical polygon area (signed solid angles, Van Oosterom-Strackee) ----------
static double solidAngle(P3 a, P3 b, P3 c){
    a=norm(a); b=norm(b); c=norm(c);
    return 2.0 * std::atan2(dot(a, cross(b,c)),
                            1.0 + dot(a,b) + dot(b,c) + dot(c,a));
}
static double ringArea(const std::vector<P3>& ring){
    double a = 0;
    for (std::size_t i=1; i+1<ring.size(); ++i)
        a += solidAngle(ring[0], ring[i], ring[i+1]);
    return a;
}
static double polygonArea(const SphereRings& rings){
    double a = std::abs(ringArea(rings[0]));
    for (std::size_t r=1;r<rings.size();++r) a -= std::abs(ringArea(rings[r]));
    return a;
}
static double meshArea(const SphereMesh& m){
    double a=0;
    for (std::size_t i=0;i<m.indices.size();i+=3){
        P3 A=m.positions[m.indices[i]], B=m.positions[m.indices[i+1]], C=m.positions[m.indices[i+2]];
        a += solidAngle(A,B,C);
    }
    return a;
}

struct Stats {
    bool manifold;
    bool outward;
    bool noTJunction;
    bool gapOK;
    bool unitOK;
    std::size_t boundaryEdges;
};

// Is point p on the short great-circle arc a-b?
static bool onArc(P3 p, P3 a, P3 b){
    if (len(sub(p,a))<1e-10 || len(sub(p,b))<1e-10) return true;
    P3 n = cross(a,b);
    if (std::abs(dot(p,n)) > 1e-8) return false;
    double th = std::acos(std::max(-1.0,std::min(1.0,dot(a,b))));
    double ta = std::acos(std::max(-1.0,std::min(1.0,dot(a,p))));
    double tb = std::acos(std::max(-1.0,std::min(1.0,dot(p,b))));
    return std::abs(ta+tb-th) < 1e-8;
}

static Stats validate(const SphereMesh& m, double maxGap, const SphereRings& rings){
    Stats st{true,true,true,true,true,0};
    for (auto p: m.positions){
        if (!std::isfinite(len(p)) || std::abs(len(p)-1.0) > 1e-10) st.unitOK=false;
    }
    for (auto i: m.indices) if (i>=m.positions.size()) st.manifold=false;
    struct E { std::size_t face; int dir; };
    std::unordered_map<unsigned long long, std::vector<E>> emap;
    auto key=[](uint32_t a,uint32_t b){ if(a>b)std::swap(a,b); return ((unsigned long long)a<<32)|b; };
    std::vector<std::pair<uint32_t,uint32_t>> singles;
    int nonman=0;
    for (std::size_t f=0;f<m.indices.size()/3;++f){
        for (int k=0;k<3;++k){
            uint32_t a=m.indices[3*f+k], b=m.indices[3*f+(k+1)%3];
            emap[key(a,b)].push_back({f, a<b?1:-1});
        }
        P3 A=m.positions[m.indices[3*f]], B=m.positions[m.indices[3*f+1]], C=m.positions[m.indices[3*f+2]];
        if (m.indices[3*f]==m.indices[3*f+1] || m.indices[3*f+1]==m.indices[3*f+2] || m.indices[3*f+2]==m.indices[3*f]){
            if(nonman++<5) std::printf("  degenerate face %zu\n", f);
            st.manifold=false;
        }
        P3 n = cross(sub(B,A),sub(C,A));
        P3 cen = { (A[0]+B[0]+C[0])/3,(A[1]+B[1]+C[1])/3,(A[2]+B[2]+C[2])/3 };
        if (dot(n,cen) <= 0) st.outward=false;
        if (1.0-triMinR(A,B,C) > maxGap+1e-10) st.gapOK=false;
    }
    for (auto& kv: emap){
        if (kv.second.size()==1){
            ++st.boundaryEdges;
            singles.push_back({(uint32_t)(kv.first>>32),(uint32_t)(kv.first&0xffffffffu)});
        } else if (kv.second.size()!=2) {
            st.manifold=false;
            if(nonman++<3){
                std::printf("  edge %llu has %zu faces\n",(unsigned long long)kv.first,kv.second.size());
                for (auto& ee : kv.second){
                    const auto& ff=m.indices;
                    std::printf("    face %zu: %u %u %u\n",ee.face,ff[3*ee.face],ff[3*ee.face+1],ff[3*ee.face+2]);
                }
            }
        }
        else if (kv.second[0].dir == kv.second[1].dir) {
            st.manifold=false;
            if(nonman++<3){
                std::printf("  edge %llu same direction faces=%zu,%zu\n",(unsigned long long)kv.first,kv.second[0].face,kv.second[1].face);
                for (auto& ee : kv.second){
                    const auto& ff=m.indices;
                    std::printf("    face %zu: %u %u %u\n",ee.face,ff[3*ee.face],ff[3*ee.face+1],ff[3*ee.face+2]);
                }
                // planar (e1,e2) coords are not available here; use spherical normal test
                for (auto& ee : kv.second){
                    P3 A=m.positions[m.indices[3*ee.face]], B=m.positions[m.indices[3*ee.face+1]], C=m.positions[m.indices[3*ee.face+2]];
                    P3 n=cross(sub(B,A),sub(C,A));
                    P3 cen={(A[0]+B[0]+C[0])/3,(A[1]+B[1]+C[1])/3,(A[2]+B[2]+C[2])/3};
                    std::printf("      n.cen=%g\n", dot(n,cen));
                }
            }
        }
    }
    // Every single-use edge must lie on a ring arc; an interior edge with one incident
    // face (the signature of a T-junction) fails this test.
    SphereRings nrings;
    for (const auto& ring : rings){
        std::vector<P3> nr;
        for (const auto& p : ring) nr.push_back(norm(p));
        nrings.push_back(nr);
    }
    int uncovered=0;
    for (auto& e : singles){
        P3 mid = slerp(m.positions[e.first], m.positions[e.second], 0.5);
        bool covered=false;
        for (const auto& ring : nrings){
            for (std::size_t i=0;i<ring.size();++i){
                P3 a=ring[i], b=ring[(i+1)%ring.size()];
                if (onArc(mid,a,b)){ covered=true; break; }
            }
            if (covered) break;
        }
        if (!covered){
            st.noTJunction=false;
            if (uncovered++<2){
                P3 A=m.positions[e.first], B=m.positions[e.second];
                std::printf("  uncovered v%u=(%.6f,%.6f,%.6f) v%u=(%.6f,%.6f,%.6f)\n",
                    e.first,A[0],A[1],A[2],e.second,B[0],B[1],B[2]);
                for (const auto& ring : nrings){
                    for (std::size_t i=0;i<ring.size();++i){
                        P3 a=ring[i], b=ring[(i+1)%ring.size()];
                        P3 n=cross(a,b);
                        std::printf("    ringedge (%.4f,%.4f,%.4f)->(%.4f,%.4f,%.4f) dotpn=%.2e\n",
                            a[0],a[1],a[2],b[0],b[1],b[2],dot(mid,n));
                    }
                }
            }
        }
    }
    return st;
}

// UV checks; returns false on failure
static bool validateUV(const SphereMesh& m, bool expectSeamBothSides){
    for (auto uv: m.corner_uv){
        if (uv[0] < -1e-12 || uv[0] > 1+1e-12 || uv[1] < -1e-12 || uv[1] > 1+1e-12) return false;
    }
    for (std::size_t f=0; f<m.indices.size()/3; ++f){
        double lo=1, hi=0;
        for (int k=0;k<3;++k){ lo=std::min(lo,m.corner_uv[3*f+k][0]); hi=std::max(hi,m.corner_uv[3*f+k][0]); }
        if (hi-lo > 0.5+1e-12) return false;
    }
    int poleCorners=0;
    for (std::size_t c=0;c<m.indices.size();++c){
        P3 p = m.positions[m.indices[c]];
        double u=m.corner_uv[c][0], v=m.corner_uv[c][1];
        bool pole = std::abs(p[2]) >= 1-1e-9 && std::abs(p[0])<=1e-9 && std::abs(p[1])<=1e-9;
        double lam = 2*PI*u-PI, phi=PI*v;
        P3 q = {std::sin(phi)*std::cos(lam), std::sin(phi)*std::sin(lam), std::cos(phi)};
        if (pole){
            ++poleCorners;
            if (std::abs(q[2]-p[2]) > 1e-8){ std::printf("  UVFAIL pole-z corner %zu\n",c); return false; }
            // u must equal mean of the two non-pole corners of this face
            std::size_t f=c/3; int k=c%3; (void)k;
            double usum=0; int cnt=0;
            for (int j=0;j<3;++j){
                P3 pj=m.positions[m.indices[3*f+j]];
                if (std::abs(pj[2]) < 1-1e-9){ usum += m.corner_uv[3*f+j][0]; ++cnt; }
            }
            if (cnt==2 && std::abs(u-usum/2) > 1e-9){ std::printf("  UVFAIL pole-mean corner %zu u=%.4f mean=%.4f\n",c,u,usum/2); return false; }
        } else {
            if (len(sub(q,p)) > 1e-8){ std::printf("  UVFAIL recon corner %zu\n",c); return false; }
        }
    }
    if (expectSeamBothSides){
        // seam vertices must be referenced with both u~0 and u~1
        std::unordered_map<uint32_t,std::pair<bool,bool>> sides;
        for (std::size_t c=0;c<m.indices.size();++c){
            P3 p=m.positions[m.indices[c]];
            if (p[0] < 0 && std::abs(p[1]) < 1e-7){
                double u=m.corner_uv[c][0];
                auto& sd=sides[m.indices[c]];
                if (u < 0.25) sd.first=true;
                if (u > 0.75) sd.second=true;
            }
        }
        bool any=false;
        for (auto& kv: sides){ if(kv.second.first && kv.second.second){ any=true; break; } }
        if (!any) return false;
    }
    return true;
}

// seam must be mesh edges: no arc interior crosses the antimeridian unless edge lies on it
static bool seamIsEdges(const SphereMesh& m){
    for (std::size_t f=0;f<m.indices.size()/3;++f){
        for (int k=0;k<3;++k){
            P3 a=m.positions[m.indices[3*f+k]], b=m.positions[m.indices[3*f+(k+1)%3]];
            bool aOn = a[0]<-1e-9 && std::abs(a[1])<1e-9;
            bool bOn = b[0]<-1e-9 && std::abs(b[1])<1e-9;
            if (aOn && bOn) continue;
            // bisection for y=0 crossing in arc interior
            auto ys=[&](double t){ P3 q=slerp(a,b,t); return q[1]; };
            double y0=ys(1e-9), y1=ys(1-1e-9);
            if (y0*y1 < 0){
                double lo=1e-9, hi=1-1e-9;
                for (int it=0;it<60;++it){ double mid=(lo+hi)/2; if(ys(mid)*ys(lo)<0) hi=mid; else lo=mid; }
                P3 q=slerp(a,b,(lo+hi)/2);
                if (q[0] < 0) return false; // antimeridian crossing in edge interior
            }
        }
    }
    return true;
}

static void runCase(const std::string& name, const SphereRings& rings, P3 H,
                    double gap, std::size_t budget, double areaTol=1e-6){
    if (const char* sel = std::getenv("CASE")) if (name != sel) return;
    SphereMesh m;
    try {
        mapbox::triangulate_spherical(rings, H, gap, budget, m);
    } catch (std::exception& e){
        std::printf("CASE %-18s EXCEPTION %s\n", name.c_str(), e.what());
        ++failures; return;
    }
    if (name=="pole_seam") std::printf("  [runCase] pole_seam raw tris=%zu verts=%zu\n", m.indices.size()/3, m.positions.size());
    Stats st = validate(m, gap, rings);
    double aa = polygonArea(rings), ma = meshArea(m);
    // Does any ring edge's short great-circle arc cross the antimeridian (y=0, x<0)?
    // The meridian plane has normal n=(0,1,0); an edge a->b meets it at direction
    // d = cross(n, cross(a,b)). Check d lies on the short arc and points to x<0.
    bool crossesSeam = false;
    for (const auto& ring : rings){
        for (std::size_t i=0;i<ring.size();++i){
            P3 a=norm(ring[i]), b=norm(ring[(i+1)%ring.size()]);
            P3 n{0,1,0};
            P3 d = cross(n, cross(a,b));
            double dl=len(d);
            if (dl < 1e-12) continue;
            d={d[0]/dl,d[1]/dl,d[2]/dl};
            for (P3 cand : {d, P3{-d[0],-d[1],-d[2]}}) {
                if (cand[0] >= 0) continue;
                double ta=std::acos(std::max(-1.0,std::min(1.0,dot(cand,a))));
                double tb=std::acos(std::max(-1.0,std::min(1.0,dot(cand,b))));
                double th=std::acos(std::max(-1.0,std::min(1.0,dot(a,b))));
                if (std::abs(ta+tb-th) < 1e-8) crossesSeam=true;
            }
        }
    }
    bool uv = validateUV(m, crossesSeam);
    bool seam = seamIsEdges(m);
    bool uvSize = m.corner_uv.size()==m.indices.size();
    std::printf("CASE %-18s tris=%5zu area=%.8f mesh=%.8f d=%.2e man=%d out=%d T=%d gap=%d unit=%d uv=%d seam=%d sz=%d\n",
        name.c_str(), m.indices.size()/3, aa, ma, std::abs(aa-ma),
        st.manifold, st.outward, st.noTJunction, st.gapOK, st.unitOK, uv, seam, uvSize);
    CHECK(st.manifold); CHECK(st.outward); CHECK(st.noTJunction); CHECK(st.gapOK); CHECK(st.unitOK);
    CHECK(uv); CHECK(seam); CHECK(uvSize);
    CHECK(std::abs(aa-ma) < areaTol);
    CHECK(m.indices.size()/3 <= budget);
}

int main(){
    // A. simple small triangle
    runCase("small_tri", {{{{1,0,0},{1,0.1,0},{1,0,0.1}}}}, {1,0,0}, 0.02, 100000);

    // B. polygon with hole
    {
        SphereRings r;
        std::vector<P3> outer={ll(0,0),ll(40,0),ll(40,40),ll(0,40)};
        std::vector<P3> hole ={ll(15,15),ll(25,15),ll(25,25),ll(15,25)};
        r.push_back(outer); r.push_back(hole);
        runCase("hole", r, {1,0,0}, 0.01, 200000);
    }

    // C. seam-spanning quad near antimeridian
    {
        SphereRings r;
        r.push_back({ll(160,-25), ll(-160,-25), ll(-160,25), ll(160,25)});
        runCase("seam_quad", r, {-1,0,0}, 0.01, 200000);
    }

    // C2. seam-spanning with a hole
    {
        SphereRings r;
        r.push_back({ll(155,-30), ll(-155,-30), ll(-155,30), ll(155,30)});
        r.push_back({ll(175,-5), ll(-175,-5), ll(-175,5), ll(175,5)});
        runCase("seam_hole", r, {-1,0,0}, 0.02, 300000);
    }

    // D. north pole cap
    {
        SphereRings r;
        r.push_back({ll(0,60), ll(90,60), ll(180,60), ll(-90,60)});
        runCase("north_pole", r, {0,0,1}, 0.01, 200000);
    }

    // D2. north pole cap spanning the seam
    {
        SphereRings r;
        r.push_back({ll(120,55), ll(-120,55), ll(-60,70), ll(60,70)});
        runCase("pole_seam", r, {0,0,1}, 0.02, 300000);
    }

    // E. mixed sizes: big region with a tiny hole
    {
        SphereRings r;
        r.push_back({ll(-50,-50),ll(50,-50),ll(50,50),ll(-50,50)});
        r.push_back({ll(2,2),ll(4,2),ll(4,4),ll(2,4)});
        runCase("mixed", r, {1,0,0}, 0.005, 500000, 2e-6);
    }

    // F. reversed winding still works
    {
        SphereRings r;
        std::vector<P3> outer={ll(0,0),ll(0,40),ll(40,40),ll(40,0)}; // CW-ish
        r.push_back(outer);
        runCase("reversed", r, {1,0,0}, 0.02, 200000);
    }

    // G. tight gap on large face -> many triangles, but within big budget
    {
        SphereRings r;
        r.push_back({ll(-30,-30),ll(30,-30),ll(30,30),ll(-30,30)});
        runCase("fine_gap", r, {1,0,0}, 0.001, 2000000, 2e-6);
    }

    // ---------- limits ----------
    if (!std::getenv("CASE") || std::string(std::getenv("CASE"))=="limits") {
    auto expectThrow=[&](const std::string& name, const SphereRings& rings, P3 H,
                         double gap, std::size_t budget, const char* kind){
        SphereMesh m;
        bool threw=false, wrong=false;
        try { mapbox::triangulate_spherical(rings,H,gap,budget,m); }
        catch (const std::invalid_argument&){ threw=true; if(std::string(kind)!="inv") wrong=true; }
        catch (const std::length_error&){ threw=true; if(std::string(kind)!="len") wrong=true; }
        std::printf("CASE %-18s threw=%d wrong=%s\n", name.c_str(), threw, wrong?"YES":"no");
        CHECK(threw); CHECK(!wrong);
    };
    {
        SphereRings r={{{{1,0,0},{1,0.1,0},{1,0,0.1}}}};
        expectThrow("gap_low", r, {1,0,0}, 1e-7, 1000, "inv");
        expectThrow("gap_high", r, {1,0,0}, 0.5, 1000, "inv");
        expectThrow("gap_nan", r, {1,0,0}, std::nan(""), 1000, "inv");
        expectThrow("budget0", r, {1,0,0}, 0.02, 0, "inv");
        SphereRings bad1={{{{0,0,0},{1,0,0},{0,1,0}}}};
        expectThrow("zero_vec", bad1, {1,0,0}, 0.02, 1000, "inv");
        SphereRings bad2={{{{1,0,0},{std::nan(""),0},{0,1,0}}}};
        expectThrow("nan_coord", bad2, {1,0,0}, 0.02, 1000, "inv");
        SphereRings bad3={{{{1,0,0},{1,1,0}}}};
        expectThrow("short_ring", bad3, {1,0,0}, 0.02, 1000, "inv");
        expectThrow("hemi_violation", r, {0,1,0}, 0.02, 1000, "inv");
        expectThrow("hemi_short", r, {0,0,0}, 0.02, 1000, "inv");
        // budget failure (legal input, too small)
        expectThrow("over_budget", r, {1,0,0}, 0.001, 2, "len");
    }

    // out preserved on failure; empty rings -> empty success
    {
        SphereMesh m;
        mapbox::triangulate_spherical({{{{1,0,0},{1,0.1,0},{1,0,0.1}}}},{1,0,0},0.02,10000,m);
        std::size_t pv=m.positions.size(), pi=m.indices.size(), puv=m.corner_uv.size();
        bool threw=false;
        try { mapbox::triangulate_spherical({{{{1,0,0},{1,0.1,0},{1,0,0.1}}}},{1,0,0},0.001,1,m); }
        catch (const std::length_error&){ threw=true; }
        CHECK(threw);
        CHECK(m.positions.size()==pv && m.indices.size()==pi && m.corner_uv.size()==puv);
        SphereMesh e;
        e.positions.push_back({1,2,3});
        mapbox::triangulate_spherical({}, {1,0,0}, 0.02, 100, e);
        CHECK(e.positions.empty() && e.indices.empty() && e.corner_uv.empty());
        std::printf("CASE limits-extra       ok (preserve=%zu/%zu/%zu empty=ok)\n", pv, pi, puv);
    }
    }

    std::printf(failures? "\nSCRATCH FAILURES=%d\n":"\nALL SCRATCH CHECKS PASSED\n", failures);
    return failures?1:0;
}
