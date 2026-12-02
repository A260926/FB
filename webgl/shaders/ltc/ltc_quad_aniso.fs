// Anisotropic GGX LTC area light shading.
//
// Table convention (identical to fit/aniso_table.h and fit/results/aniso.js):
//   axes [alphaX, alphaY, mu=V.z, phi(first quadrant)], 4 knots each;
//   cell id = (((ia*n+iy)*n+imu)*n+iphi), 10 floats per cell:
//   the 9 entries of M in column-major order (GLSL mat3 column order), then
//   the hemisphere-integrated target magnitude.
//
// The full-circle azimuth is folded into the first quadrant by a discrete
// reflection. The interpolated folded matrix is converted to the
// positive-determinant physical matrix at use time and inverted there.
//
// bind ax          {label:"Width alpha_x", default:0.2, min:0.2, max:1, step:0.01}
// bind ay          {label:"Width alpha_y", default:0.8, min:0.2, max:1, step:0.01}
// bind tangentRot  {label:"Tangent Rotation", default:0.0, min:0.0, max:1.0, step:0.001}
// bind dcolor      {label:"Diffuse Color",  r:1.0, g:1.0, b:1.0}
// bind scolor      {label:"Specular Color", r:0.23, g:0.23, b:0.23}
// bind intensity   {label:"Light Intensity", default:4, min:0, max:10}
// bind width       {label:"Width",  default: 8, min:0.1, max:15, step:0.1}
// bind height      {label:"Height", default: 8, min:0.1, max:15, step:0.1}
// bind roty        {label:"Rotation Y", default: 0, min:0, max:1, step:0.001}
// bind rotz        {label:"Rotation Z", default: 0, min:0, max:1, step:0.001}
// bind twoSided    {label:"Two-sided", default:false}

uniform float ax;
uniform float ay;
uniform float tangentRot;
uniform vec3  dcolor;
uniform vec3  scolor;
uniform float intensity;
uniform float width;
uniform float height;
uniform float roty;
uniform float rotz;
uniform bool  twoSided;

uniform sampler2D anisoTable; // RGBA32F, 640x1, flat g_aniso.cells upload
uniform mat4  view;
uniform vec2  resolution;
uniform int   sampleCount;

const float pi = 3.14159265;
const int   TBL_N = 4;
const int   CELL = 10;

// table knots mirror the C++ export
const float ALPHA_KNOT[4] = float[](0.2, 0.34199519, 0.58480355, 1.0);
const float MU_KNOT[4]    = float[](0.25, 0.5, 0.75, 1.0);
const float PHI_KNOT[4]   = float[](0.0, 0.52359879, 1.04719758, 1.57079637);

struct Fold { mat3 F; mat3 H; float phi; int quadrant; };

vec3 mul3(mat3 m, vec3 v) { return m * v; }

// ---------------------------------------------------------------------------
// LTC polygon edge integration (same polynomial as the C++ runtime)
// ---------------------------------------------------------------------------
vec3 IntegrateEdgeVec(vec3 v1, vec3 v2)
{
    float x = dot(v1, v2);
    float y = abs(x);
    float a = 0.8543985 + (0.4965155 + 0.0145206*y)*y;
    float b = 3.4175940 + (4.1616724 + y)*y;
    float v = a / b;
    float thetaSintheta = (x > 0.0) ? v
        : 0.5*inversesqrt(max(1.0 - x*x, 1e-7)) - v;
    return cross(v1, v2)*thetaSintheta;
}
float IntegrateEdge(vec3 v1, vec3 v2) { return IntegrateEdgeVec(v1, v2).z; }

void ClipQuadToHorizon(inout vec3 L[5], out int n)
{
    int config = 0;
    if (L[0].z > 0.0) config += 1;
    if (L[1].z > 0.0) config += 2;
    if (L[2].z > 0.0) config += 4;
    if (L[3].z > 0.0) config += 8;
    n = 0;
    if (config == 0) {}
    else if (config == 1) { n=3; L[1]=-L[1].z*L[0]+L[0].z*L[1]; L[2]=-L[3].z*L[0]+L[0].z*L[3]; }
    else if (config == 2) { n=3; L[0]=-L[0].z*L[1]+L[1].z*L[0]; L[2]=-L[2].z*L[1]+L[1].z*L[2]; }
    else if (config == 3) { n=4; L[2]=-L[2].z*L[1]+L[1].z*L[2]; L[3]=-L[3].z*L[0]+L[0].z*L[3]; }
    else if (config == 4) { n=3; L[0]=-L[3].z*L[2]+L[2].z*L[3]; L[1]=-L[1].z*L[2]+L[2].z*L[1]; }
    else if (config == 5) { n=0; }
    else if (config == 6) { n=4; L[0]=-L[0].z*L[1]+L[1].z*L[0]; L[3]=-L[3].z*L[2]+L[2].z*L[3]; }
    else if (config == 7) { n=5; L[4]=-L[3].z*L[0]+L[0].z*L[3]; L[3]=-L[3].z*L[2]+L[2].z*L[3]; }
    else if (config == 8) { n=3; L[0]=-L[0].z*L[3]+L[3].z*L[0]; L[1]=-L[2].z*L[3]+L[3].z*L[2]; L[2]=L[3]; }
    else if (config == 9) { n=4; L[1]=-L[1].z*L[0]+L[0].z*L[1]; L[2]=-L[2].z*L[3]+L[3].z*L[2]; }
    else if (config == 10) { n=0; }
    else if (config == 11) { n=5; L[4]=L[3]; L[3]=-L[2].z*L[3]+L[3].z*L[2]; L[2]=-L[2].z*L[1]+L[1].z*L[2]; }
    else if (config == 12) { n=4; L[1]=-L[1].z*L[2]+L[2].z*L[1]; L[0]=-L[0].z*L[3]+L[3].z*L[0]; }
    else if (config == 13) { n=5; L[4]=L[3]; L[3]=L[2]; L[2]=-L[1].z*L[2]+L[2].z*L[1]; L[1]=-L[1].z*L[0]+L[0].z*L[1]; }
    else if (config == 14) { n=5; L[4]=-L[0].z*L[3]+L[3].z*L[0]; L[0]=-L[0].z*L[1]+L[1].z*L[0]; }
    else if (config == 15) { n=4; }
    if (n == 3) L[3] = L[0];
    if (n == 4) L[4] = L[0];
}

// ---------------------------------------------------------------------------
// table lookup shared with the C++ side (g_aniso is loaded from aniso.js)
// ---------------------------------------------------------------------------
int cellId(int ia, int iy, int imu, int ip)
{
    return (((ia*TBL_N + iy)*TBL_N + imu)*TBL_N + ip) * CELL;
}

// Each cell is 10 floats = 2.5 RGBA texels; fetch the flat upload by index.
float tableFloat(int index)
{
    int t = index / 4;
    int r = index - 4*t;
    vec4 e = texelFetch(anisoTable, ivec2(t, 0), 0);
    if (r == 0) return e.x;
    if (r == 1) return e.y;
    if (r == 2) return e.z;
    return e.w;
}

mat3 cellMatrix(int id)
{
    return mat3(
        vec3(tableFloat(id+0), tableFloat(id+1), tableFloat(id+2)),
        vec3(tableFloat(id+3), tableFloat(id+4), tableFloat(id+5)),
        vec3(tableFloat(id+6), tableFloat(id+7), tableFloat(id+8)));
}

float cellMagnitude(int id) { return tableFloat(id+9); }

vec2 locate(const float knots[4], float x)
{
    x = clamp(x, knots[0], knots[3]);
    for (int i = 0; i < 3; ++i)
        if (x <= knots[i+1])
            return vec2(float(i), (x - knots[i]) / (knots[i+1] - knots[i]));
    return vec2(2.0, 1.0);
}

Fold makeFold(float phi)
{
    float twoPi = 2.0*pi;
    if (phi < 0.0) phi += twoPi;
    if (phi >= twoPi) phi -= twoPi;
    Fold f;
    float sx = 1.0, sy = 1.0;
    if (phi <= 0.5*pi)       { f.quadrant=0; f.phi=phi; }
    else if (phi <= pi)     { f.quadrant=1; sx=-1.0;   f.phi=pi-phi; }
    else if (phi <= 1.5*pi) { f.quadrant=2; sx=sy=-1.0; f.phi=phi-pi; }
    else                    { f.quadrant=3; sy=-1.0;   f.phi=twoPi-phi; }
    f.F = mat3(sx,0,0, 0,sy,0, 0,0,1);
    float hx = (sx*sy < 0.0) ? sx : 1.0;
    float hy = (sx*sy < 0.0) ? sy : 1.0;
    f.H = mat3(hx,0,0, 0,hy,0, 0,0,1);
    return f;
}

struct LtcQuery { mat3 Mphys; float magnitude; };

LtcQuery lookupLtc(float alphaX, float alphaY, vec3 V)
{
    LtcQuery q;
    vec2 la = locate(ALPHA_KNOT, alphaX);
    vec2 ly = locate(ALPHA_KNOT, alphaY);
    vec2 lm = locate(MU_KNOT, clamp(V.z, 0.25, 1.0));
    Fold f = makeFold(atan(V.y, V.x));
    vec2 lp = locate(PHI_KNOT, f.phi);

    int ia = int(la.x), iy = int(ly.x), imu = int(lm.x), ip = int(lp.x);
    mat3 M = mat3(0.0);
    float mag = 0.0;
    for (int da=0; da<2; ++da)
    for (int dy=0; dy<2; ++dy)
    for (int dm=0; dm<2; ++dm)
    for (int dp=0; dp<2; ++dp)
    {
        float w = (da==1?la.y:1.0-la.y)
                * (dy==1?ly.y:1.0-ly.y)
                * (dm==1?lm.y:1.0-lm.y)
                * (dp==1?lp.y:1.0-lp.y);
        int id = cellId(ia+da, iy+dy, imu+dm, ip+dp);
        M += cellMatrix(id) * w;
        mag += cellMagnitude(id) * w;
    }
    // det-positive physical representative, inverted at use
    q.Mphys = f.F * M * f.H;
    q.magnitude = mag;
    return q;
}

float LtcPolygon(mat3 Minv, vec3 points[4])
{
    vec3 L[5];
    for (int i = 0; i < 4; ++i) L[i] = Minv * points[i];
    int n;
    ClipQuadToHorizon(L, n);
    if (n == 0) return 0.0;
    for (int i = 0; i < 5; ++i) L[i] = normalize(L[i]);
    float sum = IntegrateEdge(L[0], L[1]);
    sum += IntegrateEdge(L[1], L[2]);
    sum += IntegrateEdge(L[2], L[3]);
    if (n >= 4) sum += IntegrateEdge(L[3], L[4]);
    if (n == 5) sum += IntegrateEdge(L[4], L[0]);
    return twoSided ? abs(sum) : max(0.0, sum);
}

// ---------------------------------------------------------------------------
// scene
// ---------------------------------------------------------------------------
struct Ray { vec3 origin; vec3 dir; };
struct Rect { vec3 center; vec3 dirx; vec3 diry; float halfx; float halfy; vec4 plane; };

bool RayPlaneIntersect(Ray ray, vec4 plane, out float t)
{
    t = -dot(plane, vec4(ray.origin, 1.0))/dot(plane.xyz, ray.dir);
    return t > 0.0;
}
bool RayRectIntersect(Ray ray, Rect rect, out float t)
{
    bool hit = RayPlaneIntersect(ray, rect.plane, t);
    if (hit)
    {
        vec3 pos = ray.origin + ray.dir*t;
        vec3 lpos = pos - rect.center;
        if (abs(dot(lpos, rect.dirx)) > rect.halfx ||
            abs(dot(lpos, rect.diry)) > rect.halfy)
            hit = false;
    }
    return hit;
}

vec3 rotationY(vec3 v, float a)
{
    return vec3(v.x*cos(a) + v.z*sin(a), v.y, -v.x*sin(a) + v.z*cos(a));
}
vec3 rotationZ(vec3 v, float a)
{
    return vec3(v.x*cos(a) - v.y*sin(a), v.x*sin(a) + v.y*cos(a), v.z);
}

Ray GenerateCameraRay()
{
    Ray ray;
    vec2 xy = 2.0*gl_FragCoord.xy/resolution - vec2(1.0);
    ray.dir = normalize(vec3(xy, 2.0));
    ray.origin = vec3(0);
    ray.origin = (view*vec4(ray.origin, 1)).xyz;
    ray.dir = (view*vec4(ray.dir, 0)).xyz;
    return ray;
}

void InitRect(out Rect rect)
{
    rect.dirx = rotationZ(rotationY(vec3(1,0,0), roty*2.0*pi), rotz*2.0*pi);
    rect.diry = rotationZ(rotationY(vec3(0,1,0), roty*2.0*pi), rotz*2.0*pi);
    rect.center = vec3(0, 6, 32);
    rect.halfx = 0.5*width;
    rect.halfy = 0.5*height;
    vec3 rectNormal = cross(rect.dirx, rect.diry);
    rect.plane = vec4(rectNormal, -dot(rectNormal, rect.center));
}

vec3 ToLinear(vec3 c) { return pow(c, vec3(2.2)); }
out vec4 FragColor;

void main()
{
    Rect rect;
    InitRect(rect);
    vec3 points[4];
    vec3 ex = rect.halfx*rect.dirx;
    vec3 ey = rect.halfy*rect.diry;
    points[0] = rect.center - ex - ey;
    points[1] = rect.center + ex - ey;
    points[2] = rect.center + ex + ey;
    points[3] = rect.center - ex + ey;

    vec4 floorPlane = vec4(0, 1, 0, 0);
    vec3 lcol = vec3(intensity);
    vec3 dcolL = ToLinear(dcolor);
    vec3 scolL = ToLinear(scolor);
    vec3 col = vec3(0);

    Ray ray = GenerateCameraRay();
    float distToFloor = 1e30;
    bool hitFloor = RayPlaneIntersect(ray, floorPlane, distToFloor);
    if (hitFloor)
    {
        vec3 pos = ray.origin + ray.dir*distToFloor;
        vec3 N = floorPlane.xyz;
        vec3 V = -ray.dir;

        // right-handed material frame: T x B = N = +y. With local basis
        // local-x = world x, local-y = world -z, this is the same rotZ(a)
        // convention as the C++ fitter and headless preview.
        float ca = cos(tangentRot*2.0*pi), sa = sin(tangentRot*2.0*pi);
        vec3 T = vec3( ca, 0.0, -sa);
        vec3 B = vec3(-sa, 0.0, -ca);
        vec3 Vm = vec3(dot(V, T), dot(V, B), dot(V, N));

        LtcQuery q = lookupLtc(ax, ay, Vm);
        mat3 Minv = inverse(q.Mphys);

        // light points in the material frame
        vec3 localPoints[4];
        for (int i = 0; i < 4; ++i)
        {
            vec3 d = points[i] - pos;
            localPoints[i] = vec3(dot(d, T), dot(d, B), dot(d, N));
        }
        float spec = q.magnitude * LtcPolygon(Minv, localPoints);
        float diff = LtcPolygon(mat3(1.0), localPoints);
        col = lcol * (scolL*spec + dcolL*diff);
    }

    float distToRect;
    if (RayRectIntersect(ray, rect, distToRect))
        if (!hitFloor || distToRect < distToFloor)
            col = lcol;

    FragColor = vec4(col, 1.0);
}
