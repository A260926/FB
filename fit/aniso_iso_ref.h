#ifndef ISO_REF_H
#define ISO_REF_H
// Isotropic reference comparison, isolated in its own translation unit so the
// upstream fitLTC translation unit keeps its original global using-directives.
//
// The old isotropic pipeline is fit with alpha = sqrt(alpha_x alpha_y) at the
// same view direction, then its normalized L1 error is measured against the
// anisotropic target itself -- the exact same target the new fit is scored on.
float isoReferenceL1(float ax, float ay, const float V[3], int n);
#endif
