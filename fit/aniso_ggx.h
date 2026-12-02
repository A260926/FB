// Anisotropic GGX target for LTC fitting.
//
// Material frame is right-handed (T, B, N) with N = T x B. V and L are unit
// directions pointing away from the surface. alpha_x, alpha_y are the GGX
// widths directly (no roughness squaring). The fitted target is F = 1 with the
// height-correlated Smith G2 term, multiplied by the incident cosine:
//
//   f(V, L) = D(H) * G2(V, L) / (4 * V.z)   for V.z > 0 and L.z > 0
//             0                              otherwise
//
// Reference:
//   D(H)     = 1 / (pi * ax * ay * ((H.x/ax)^2 + (H.y/ay)^2 + H.z^2)^2)
//   Lambda(W)= (sqrt(1 + ((ax W.x)^2 + (ay W.y)^2) / W.z^2) - 1) / 2
//   G2       = 1 / (1 + Lambda(V) + Lambda(L))
//
#ifndef ANISO_GGX_H
#define ANISO_GGX_H

#include <glm/glm.hpp>
#include <cmath>

namespace aniso {

static const float PI = 3.14159265358979323846f;

inline float clampf(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }

// Smith Lambda for an anisotropic GGX. W.z must be strictly positive.
inline float smithLambda(float ax, float ay, const glm::vec3& W)
{
    const float sx = ax * W.x;
    const float sy = ay * W.y;
    const float invz = 1.0f / W.z;
    const float inside = 1.0f + (sx * sx + sy * sy) * invz * invz;
    return 0.5f * (std::sqrt(inside) - 1.0f);
}

// GGX normal distribution.
inline float ggxD(float ax, float ay, const glm::vec3& H)
{
    const float x = H.x / ax;
    const float y = H.y / ay;
    const float denom = x * x + y * y + H.z * H.z;
    return 1.0f / (PI * ax * ay * denom * denom);
}

// Cosine-weighted anisotropic GGX target (F = 1, height-correlated Smith).
inline float targetEval(float ax, float ay, const glm::vec3& V, const glm::vec3& L)
{
    if (V.z <= 0.0f || L.z <= 0.0f)
        return 0.0f;

    const glm::vec3 H = glm::normalize(V + L);
    const float D = ggxD(ax, ay, H);
    const float G2 = 1.0f / (1.0f + smithLambda(ax, ay, V) + smithLambda(ax, ay, L));
    return D * G2 / (4.0f * V.z);
}

// PDF of targetSample(): microfacet distribution sampling of the anisotropic
// GGX lobe, reflected about the (visible) microfacet normal.
inline float targetPdf(float ax, float ay, const glm::vec3& V, const glm::vec3& L)
{
    if (V.z <= 0.0f || L.z <= 0.0f)
        return 0.0f;
    const glm::vec3 H = glm::normalize(V + L);
    const float VdotH = glm::dot(V, H);
    if (VdotH <= 0.0f)
        return 0.0f;
    return ggxD(ax, ay, H) * H.z / (4.0f * VdotH);
}

// Deterministic anisotropic GGX microfacet sample. u1, u2 in [0, 1).
inline glm::vec3 targetSample(float ax, float ay, const glm::vec3& V, float u1, float u2)
{
    const float phi = 2.0f * PI * u1;
    const float r = std::sqrt(u2 / (1.0f - u2));
    const glm::vec3 m = glm::normalize(glm::vec3(
        ax * r * std::cos(phi),
        ay * r * std::sin(phi),
        1.0f));
    return 2.0f * m * glm::dot(m, V) - V;
}

// Deterministic stratified hemisphere integration of the target.
// n*n cosine-weighted samples; returns the projected (hemisphere) integral,
// i.e. the lobe magnitude. Same fixed grid is used everywhere, so comparisons
// between fits use an independent, reproducible quadrature.
inline float targetMagnitude(float ax, float ay, const glm::vec3& V, int n)
{
    double sum = 0.0;
    for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i)
    {
        const float u1 = (i + 0.5f) / n;
        const float u2 = (j + 0.5f) / n;
        const float r = std::sqrt(u1);
        const float phi = 2.0f * PI * u2;
        const glm::vec3 L(r * std::cos(phi), r * std::sin(phi), std::sqrt(1.0f - u1));
        sum += targetEval(ax, ay, V, L) / (L.z / PI); // divide by cosine pdf
    }
    return float(sum / double(n * n));
}

} // namespace aniso

#endif
