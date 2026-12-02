#include "aniso_iso_ref.h"
#include <cmath>
#include <glm/glm.hpp>
using namespace glm;

#define main upstream_fit_main
#include "fitLTC.cpp"
#undef main

static const float g_pi = 3.14159265358979323846f;

static float anisoTarget(float ax, float ay, const vec3& V, const vec3& L)
{
    if (V.z <= 0.0f || L.z <= 0.0f)
        return 0.0f;
    const vec3 H = normalize(V + L);
    const float hx = H.x / ax, hy = H.y / ay;
    const float D = 1.0f / (g_pi * ax * ay *
        std::pow(hx*hx + hy*hy + H.z*H.z, 2.0f));
    auto lambda = [&](const vec3& W) {
        const float s = ((ax*W.x)*(ax*W.x) + (ay*W.y)*(ay*W.y))/(W.z*W.z);
        return 0.5f*(std::sqrt(1.0f + s) - 1.0f);
    };
    const float G2 = 1.0f/(1.0f + lambda(V) + lambda(L));
    return D*G2/(4.0f*V.z);
}

float isoReferenceL1(float ax, float ay, const float Vv[3], int n)
{
    const float alpha = std::sqrt(ax * ay); // isotropic compromise width
    BrdfGGX brdf;
    LTC ltc;
    vec3 average;
    const vec3 V(Vv[0], Vv[1], Vv[2]);
    computeAvgTerms(brdf, V, alpha, ltc.magnitude, ltc.fresnel, average);
    fit(ltc, brdf, V, alpha, 0.05f, true);

    // independently integrate the (unnormalized) anisotropic target magnitude
    double mag = 0.0;
    for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i)
    {
        const float u1 = (i + 0.5f) / n;
        const float u2 = (j + 0.5f) / n;
        const float r = std::sqrt(u1), phi = 2.0f * g_pi * u2;
        const vec3 L(r * std::cos(phi), r * std::sin(phi), std::sqrt(1.0f - u1));
        mag += anisoTarget(ax, ay, V, L) / (L.z / g_pi);
    }
    mag /= double(n * n);

    double num = 0.0, den = 0.0;
    for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i)
    {
        const float u1 = (i + 0.5f) / n;
        const float u2 = (j + 0.5f) / n;
        const float r = std::sqrt(u1), phi = 2.0f * g_pi * u2;
        const vec3 L(r * std::cos(phi), r * std::sin(phi), std::sqrt(1.0f - u1));
        // compare two unit-integral normalized densities
        const float f = anisoTarget(ax, ay, V, L) / float(mag);
        const float p = ltc.eval(L) / ltc.magnitude;
        num += std::fabs(double(f) - p);
        den += f;
    }
    return float(num / den);
}
