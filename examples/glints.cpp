// Renders the same glint field with a narrow and a wide filter window.
//
// Usage: example <output-directory>
//
// Produces narrow.ppm / wide.ppm (binary PPM, gamma-compressed for display)
// and narrow.csv / wide.csv (headerless linear RGB, three values per pixel).

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

#include "source/camera/camera.hpp"
#include "source/common/option.hpp"
#include "source/scene/scene.hpp"

namespace
{
    nlohmann::json makeScene(double filter_width)
    {
        nlohmann::json glints = {
            { "flakes", 220 },
            { "depth", 5 },
            { "seed", 0x9e3779b97f4a7c15ull },
            { "origin", { -0.5, -0.5, 0.0 } },
            { "axis_u", { 1.0, 0.0, 0.0 } },
            { "axis_v", { 0.0, 1.0, 0.0 } },
            { "filter", { filter_width, filter_width } }
        };

        nlohmann::json j = {
            { "num_render_threads", 4 },
            { "materials", {
                { "flake_metal", {
                    { "perfect_mirror", true },
                    { "specular_roughness", 0.55 },
                    { "specular_reflectance", { 0.92, 0.9, 0.86 } },
                    { "glints", glints }
                } },
                { "emitter", {
                    { "reflectance", { 0.0, 0.0, 0.0 } },
                    { "emittance", { 16.0, 16.0, 16.0 } }
                } },
                { "frame", {
                    { "reflectance", { 0.0, 0.0, 0.0 } }
                } }
            } },
            { "surfaces", nlohmann::json::array() }
        };

        auto& surfaces = j["surfaces"];

        // Two coplanar triangles share one glint material and one world-space
        // material region, so the field is continuous across the diagonal.
        // The plate exactly covers the material region [0,1]^2 (unit axes).
        surfaces.push_back({
            { "type", "triangle" }, { "material", "flake_metal" },
            { "vertices", { { -0.5, -0.5, 0.0 }, { 0.5, -0.5, 0.0 }, { 0.5, 0.5, 0.0 } } }
        });
        surfaces.push_back({
            { "type", "triangle" }, { "material", "flake_metal" },
            { "vertices", { { -0.5, -0.5, 0.0 }, { 0.5, 0.5, 0.0 }, { -0.5, 0.5, 0.0 } } }
        });

        // A bright emitter in front of and above the plate, angled toward it so
        // its reflection appears as a crisp glint band across the metal.  The
        // camera sees the plate directly; the emitter itself is out of frame.
        surfaces.push_back({
            { "type", "triangle" }, { "material", "emitter" },
            { "vertices", { { -0.35, 0.45, 0.8 }, { 0.35, 0.45, 0.8 }, { 0.0, 0.15, 0.95 } } }
        });

        // Watertight black enclosure: the camera view is filled by the plate,
        // and any ray that leaves it is absorbed instead of picking up sky.
        surfaces.push_back({
            { "type", "sphere" }, { "material", "frame" }, { "radius", 40.0 }
        });

        j["cameras"] = nlohmann::json::array({
            {
                { "eye", { 0.0, 0.0, 1.15 } },
                { "look_at", { 0.0, 0.0, 0.0 } },
                { "focal_length", 50.0 },
                { "sensor_width", 36.0 },
                { "sqrtspp", 10 },
                { "savename", "unused" },
                { "image", { { "width", 128 }, { "height", 128 }, { "plain", true } } }
            }
        });

        return j;
    }

    void savePPM(Image& image, const std::filesystem::path& path)
    {
        std::ofstream out(path, std::ios::binary);
        if (!out) throw std::runtime_error("cannot open " + path.string());
        out << "P6\n" << image.width << " " << image.height << "\n255\n";
        for (size_t y = 0; y < image.height; ++y)
        {
            for (size_t x = 0; x < image.width; ++x)
            {
                glm::dvec3 c = image(x, y);
                for (int k = 0; k < 3; ++k)
                {
                    double v = std::clamp(c[k], 0.0, 1.0);
                    // Simple gamma compression for a viewable preview.
                    uint8_t byte = static_cast<uint8_t>(std::lround(std::pow(v, 1.0 / 2.2) * 255.0));
                    out.put(static_cast<char>(byte));
                }
            }
        }
    }

    void saveCSV(Image& image, const std::filesystem::path& path)
    {
        std::ofstream out(path);
        if (!out) throw std::runtime_error("cannot open " + path.string());
        for (size_t y = 0; y < image.height; ++y)
        {
            for (size_t x = 0; x < image.width; ++x)
            {
                glm::dvec3 c = image(x, y);
                out << c.x << ',' << c.y << ',' << c.z;
                if (!(x + 1 == image.width && y + 1 == image.height)) out << '\n';
            }
        }
    }

    void render(const nlohmann::json& scene_json, const std::filesystem::path& stem)
    {
        Option option(std::filesystem::path(""), "glints", 0, false);
        Camera camera(scene_json, option);
        camera.sampleImage();
        savePPM(camera.image, stem.string() + ".ppm");
        saveCSV(camera.image, stem.string() + ".csv");
        std::cout << "wrote " << stem.string() << ".ppm/.csv\n";
    }
}

int main(int argc, char* argv[])
{
    if (argc != 2)
    {
        std::cerr << "usage: example <output-directory>\n";
        return 2;
    }

    std::filesystem::path out(argv[1]);
    std::filesystem::create_directories(out);

    // Remove old outputs before generating.
    for (const char* name : { "narrow.ppm", "wide.ppm", "narrow.csv", "wide.csv" })
    {
        std::error_code ec;
        std::filesystem::remove(out / name, ec);
    }

    render(makeScene(0.006), out / "narrow");
    render(makeScene(0.20), out / "wide");

    return 0;
}
