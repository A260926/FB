#include "rasterizer/surface_lic.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

/*
 * Headless SurfaceLIC example: a folded band with a procedurally generated
 * line field and per-corner noise is rendered through the software rasterizer
 * and written out as a binary (P6) PPM. No windowing dependencies are used.
 *
 * Usage: surface_lic <output.ppm>
 */
namespace
{

double hash_noise(uint32_t i, uint32_t j)
{
    uint32_t h = i * 73856093u ^ j * 19349663u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return static_cast<double>(h) / 4294967295.0;
}

} // namespace

int main(int argc, char** argv)
{
    if(argc != 2)
    {
        std::fprintf(stderr, "usage: %s <output.ppm>\n", argv[0]);
        return 1;
    }

    using namespace surface_lic;

    /* A strip of quads in x; for x >= 0 the band is folded upwards. */
    constexpr int segments = 12;
    constexpr double width = 1.5;
    constexpr double kink = 0.6;

    Mesh mesh;
    auto surface_z = [](double x) { return x > 0.0 ? 0.6 * x : 0.0; };

    for(int i = 0; i <= segments; i++)
    {
        const double x = -3.0 + 6.0 * i / segments;
        const double z = surface_z(x);
        mesh.positions.emplace_back(float(x), 0.0f, float(z));
        mesh.positions.emplace_back(float(x), float(width), float(z));
    }

    const Vec3 tangent_flat(1, 0, 0);
    const Vec3 tangent_fold = [] {
        const double l = std::sqrt(1.0 + kink * kink);
        return Vec3(float(1.0 / l), 0.0f, float(kink / l));
    }();

    for(int i = 0; i < segments; i++)
    {
        const uint32_t a = static_cast<uint32_t>(2 * i);
        const uint32_t b = a + 1;
        const uint32_t c = a + 2;
        const uint32_t d = a + 3;

        mesh.triangles.push_back({a, c, b});
        mesh.triangles.push_back({b, c, d});

        const double x_mid = -3.0 + 6.0 * (i + 0.5) / segments;
        const Vec3 tangent = x_mid >= 0.0 ? tangent_fold : tangent_flat;
        for(int t = 0; t < 2; t++)
            mesh.directions.push_back({tangent, tangent, tangent});

        mesh.noise.push_back({hash_noise(i, 0), hash_noise(i, 1), hash_noise(i + 1, 0)});
        mesh.noise.push_back({hash_noise(i, 1), hash_noise(i + 1, 0), hash_noise(i + 1, 1)});
    }

    SurfaceLIC lic(mesh);

    /* Orthographic, looking down -z: clip = (x/3.2, (y-0.75)/1.2, 0, 1). */
    Mat4 world_to_clip;
    world_to_clip(0, 0) = 1.0f / 3.2f;
    world_to_clip(1, 1) = 1.0f / 1.2f;
    world_to_clip(1, 3) = -0.75f / 1.2f;
    world_to_clip(3, 3) = 1.0f;

    Renderer renderer(256, 128);
    renderer.options().culling = false;
    renderer.framebuffer().clear(Vec4(0, 0, 0, 1));
    lic.draw(renderer, world_to_clip, 0.8, 1.0e-7, Vec3(0, 0, 1));

    const int w = 256, h = 128;
    std::vector<std::uint8_t> pixels(static_cast<size_t>(w) * h * 3);
    for(int y = 0; y < h; y++)
    {
        for(int x = 0; x < w; x++)
        {
            const RGBA8 c = renderer.framebuffer().color()(x, y);
            const size_t o = static_cast<size_t>((h - 1 - y) * w + x) * 3;
            pixels[o + 0] = c.x;
            pixels[o + 1] = c.y;
            pixels[o + 2] = c.z;
        }
    }

    std::FILE* file = std::fopen(argv[1], "wb");
    if(!file)
    {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 1;
    }
    std::fprintf(file, "P6\n%d %d\n255\n", w, h);
    const size_t written = std::fwrite(pixels.data(), 1, pixels.size(), file);
    std::fclose(file);

    return written == pixels.size() ? 0 : 1;
}
