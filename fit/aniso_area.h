// Rectangular area-light integration for the anisotropic LTC.
//
// Two independent numerical paths are provided against each other:
//   * ltcPolygonIntegral: the production spherical-edge integral of the
//     linearly transformed, horizon-clipped polygon (the same math the GLSL
//     shader runs);
//   * ltcAreaIntegral: a deterministic stratified integral directly over the
//     surface area of the rectangle. It never calls the edge code path, so it
//     is an independent check rather than a reformulation.
#ifndef ANISO_AREA_H
#define ANISO_AREA_H

#include <glm/glm.hpp>
#include <cmath>
#include "aniso_ltc.h"
#include "aniso_table.h"

namespace aniso {

// Edge integral of the base cosine lobe (Hill 2016 polynomial approximation).
inline vec3 integrateEdgeVec(const vec3& v1, const vec3& v2)
{
    const float x = glm::dot(v1, v2);
    const float y = std::fabs(x);
    const float a = 0.8543985f + (0.4965155f + 0.0145206f * y) * y;
    const float b = 3.4175940f + (4.1616724f + y) * y;
    const float v = a / b;
    const float thetaSintheta = (x > 0.0f)
        ? v
        : 0.5f / std::sqrt(std::max(1.0f - x * x, 1e-7f)) - v;
    return glm::cross(v1, v2) * thetaSintheta;
}

inline float integrateEdge(const vec3& v1, const vec3& v2)
{
    return integrateEdgeVec(v1, v2).z;
}

// Same horizon clipping table as the WebGL fragment shader.
inline void clipQuadToHorizon(vec3 L[5], int& n)
{
    int config = 0;
    if (L[0].z > 0.0f) config += 1;
    if (L[1].z > 0.0f) config += 2;
    if (L[2].z > 0.0f) config += 4;
    if (L[3].z > 0.0f) config += 8;
    n = 0;

    switch (config)
    {
    case 0: break;
    case 1: n = 3; L[1] = -L[1].z * L[0] + L[0].z * L[1];
            L[2] = -L[3].z * L[0] + L[0].z * L[3]; break;
    case 2: n = 3; L[0] = -L[0].z * L[1] + L[1].z * L[0];
            L[2] = -L[2].z * L[1] + L[1].z * L[2]; break;
    case 3: n = 4; L[2] = -L[2].z * L[1] + L[1].z * L[2];
            L[3] = -L[3].z * L[0] + L[0].z * L[3]; break;
    case 4: n = 3; L[0] = -L[3].z * L[2] + L[2].z * L[3];
            L[1] = -L[1].z * L[2] + L[2].z * L[1]; break;
    case 5: n = 0; break;
    case 6: n = 4; L[0] = -L[0].z * L[1] + L[1].z * L[0];
            L[3] = -L[3].z * L[2] + L[2].z * L[3]; break;
    case 7: n = 5; L[4] = -L[3].z * L[0] + L[0].z * L[3];
            L[3] = -L[3].z * L[2] + L[2].z * L[3]; break;
    case 8: n = 3; L[0] = -L[0].z * L[3] + L[3].z * L[0];
            L[1] = -L[2].z * L[3] + L[3].z * L[2];
            L[2] = L[3]; break;
    case 9: n = 4; L[1] = -L[1].z * L[0] + L[0].z * L[1];
            L[2] = -L[2].z * L[3] + L[3].z * L[2]; break;
    case 10: n = 0; break;
    case 11: n = 5; L[4] = L[3];
             L[3] = -L[2].z * L[3] + L[3].z * L[2];
             L[2] = -L[2].z * L[1] + L[1].z * L[2]; break;
    case 12: n = 4; L[1] = -L[1].z * L[2] + L[2].z * L[1];
             L[0] = -L[0].z * L[3] + L[3].z * L[0]; break;
    case 13: n = 5; L[4] = L[3]; L[3] = L[2];
             L[2] = -L[1].z * L[2] + L[2].z * L[1];
             L[1] = -L[1].z * L[0] + L[0].z * L[1]; break;
    case 14: n = 5; L[4] = -L[0].z * L[3] + L[3].z * L[0];
             L[0] = -L[0].z * L[1] + L[1].z * L[0]; break;
    case 15: n = 4; break;
    }
    if (n == 3) L[3] = L[0];
    if (n == 4) L[4] = L[0];
}

// Production spherical-polygon integral of the unit LTC density. Points are
// already expressed in the (folded) material frame.
inline float ltcPolygonIntegral(const mat3& Minv, const vec3& P,
                                const vec3 points[4])
{
    vec3 L[5];
    for (int i = 0; i < 4; ++i)
        L[i] = Minv * (points[i] - P);

    int n;
    clipQuadToHorizon(L, n);
    if (n == 0)
        return 0.0f;
    // all five slots are used by the (possibly closed) polygon loop
    for (int i = 0; i < 5; ++i)
        L[i] = glm::normalize(L[i]);

    float sum = 0.0f;
    sum += integrateEdge(L[0], L[1]);
    sum += integrateEdge(L[1], L[2]);
    sum += integrateEdge(L[2], L[3]);
    if (n >= 4) sum += integrateEdge(L[3], L[4]);
    if (n == 5) sum += integrateEdge(L[4], L[0]);
    return std::max(0.0f, sum);
}

// Independent deterministic integral over the rectangle area.
//   point x = center + u*ex + v*ey, u,v in [-1,1]
//   d = x - P; w = d/|d|
// The solid angle element of the light is d omega = (n.(-w)) / |d|^2 dA.
// Because the unit LTC density already contains the surface cosine (it
// represents the cosine-weighted BRDF shape), this computes
//   integral_rect p(w) d omega
// which is exactly the quantity the spherical-edge polygon integral returns.
// A single-sided front-facing light is assumed; the emitting normal is
// oriented toward the receiver and the integrand vanishes when it faces away.
inline float ltcAreaIntegral(const mat3& M, float magnitude,
                             const vec3& P, const vec3& N,
                             const vec3& center, const vec3& ex, const vec3& ey,
                             int n)
{
    vec3 rectN = glm::normalize(glm::cross(ex, ey));
    if (glm::dot(rectN, P - center) < 0.0f)
        rectN = -rectN;
    const float area = 4.0f * glm::length(ex) * glm::length(ey);
    double sum = 0.0;
    for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i)
    {
        const float u = -1.0f + 2.0f * (i + 0.5f) / n;
        const float v = -1.0f + 2.0f * (j + 0.5f) / n;
        const vec3 x = center + u * ex + v * ey;
        const vec3 d = x - P;
        const float dist2 = glm::dot(d, d);
        const vec3 w = d / std::sqrt(dist2);
        const float cosLight = glm::dot(rectN, -w);
        if (glm::dot(N, w) <= 0.0f || cosLight <= 0.0f)
            continue;
        const float p = magnitude * ltcDensity(M, w);
        sum += double(p) * cosLight / dist2;
    }
    return float(sum / double(n * n)) * area;
}

// Full runtime shading path in a material frame (T, B, N), right handed with
// N = T x B. All world inputs are unit directions / positions. Returns
// linear radiance for F = 1.
//
// The alpha swap is enforced by construction: when alpha_x < alpha_y the
// frame is rotated a quarter turn (T' = B, B' = -T) and the widths are
// exchanged, which is the exact same world-space material and always lands on
// the primary alpha_x >= alpha_y part of the table. Two swapped materials with
// quarter-turned tangents therefore follow an identical computation.
inline float ltcRectShade(const AnisoTable& t, float ax, float ay,
                          const vec3& T, const vec3& B, const vec3& N,
                          const vec3& P, const vec3& Vworld,
                          const vec3 worldPoints[4])
{
    vec3 Tf = T, Bf = B;
    if (ax < ay)
    {
        const float swap = ax;
        ax = ay;
        ay = swap;
        Tf = B;
        Bf = -T;
    }

    const vec3 Vm(glm::dot(Vworld, Tf), glm::dot(Vworld, Bf), glm::dot(Vworld, N));
    mat3 Mfold;
    float magnitude;
    Fold fold;
    if (!queryTable(t, ax, ay, Vm, Mfold, magnitude, fold))
        return 0.0f;
    const mat3 Mphys = physicalMatrix(Mfold, fold);
    const mat3 Minv = glm::inverse(Mphys);

    vec3 localPoints[4];
    for (int i = 0; i < 4; ++i)
    {
        const vec3 d = worldPoints[i] - P;
        const vec3 lm(glm::dot(d, Tf), glm::dot(d, Bf), glm::dot(d, N));
        localPoints[i] = lm;
    }
    return magnitude * ltcPolygonIntegral(Minv, vec3(0.0f), localPoints);
}

} // namespace aniso

#endif
