#include <cassert>
#include <cmath>
#include <cstdio>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtc/color_space.hpp>
#include <glm/gtx/color_encoding.hpp>

int main() {
    glm::dvec3 neutral = glm::convertD65XYZToD50XYZ(glm::dvec3(0.95047,1.0,1.08883));
    assert(0.96 < neutral.x && neutral.x < 0.98);
    assert(std::abs(neutral.y - 1.0) < 0.005);
    assert(std::abs(neutral.z - 0.825) < 0.005);
    const glm::dvec3 mid(0.5);
    auto linear = glm::convertSRGBToLinear(mid);
    assert(std::abs(linear.x - 0.21404) < 0.0001);
    assert(glm::length(glm::convertLinearToSRGB(linear) - mid) < 3e-5);
    std::printf("glm color legacy_xyz=%.3f,%.3f,%.3f srgb_roundtrip=pass\n", neutral.x, neutral.y, neutral.z);
}
