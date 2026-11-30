#define _USE_MATH_DEFINES
#include <cmath>
#include <algorithm>
#include <limits>
#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <exception>

#include "fire_media.hpp"
#include "preview_bridge.hpp"

int main(int argc, char** argv) {
    // Optionally render a volumetric transport preview instead of the implicit
    // surface: --transport OUTPUT.ppm. With no arguments the original
    // surface renderer runs and writes ./out.ppm.
    if (argc == 3 && std::string(argv[1]) == "--transport") {
        // Reached through a C++17 inline function pointer so that the original
        // single-file baseline build (which does not link transport.cpp)
        // still produces the surface image; there the pointer stays null.
        if (transport::write_transport_preview_ptr == nullptr) {
            std::cerr << "transport preview support is not linked in this build\n";
            return 2;
        }
        try {
            transport::write_transport_preview_ptr(argv[2], 0.85);
        } catch (const std::exception& e) {
            std::cerr << "transport preview failed: " << e.what() << "\n";
            return 1;
        }
        return 0;
    }
    const int   width    = 640;     // image width
    const int   height   = 480;     // image height
    const float fov      = M_PI/3.; // field of view angle
    std::vector<Vec3f> framebuffer(width*height);

#pragma omp parallel for
    for (size_t j = 0; j<height; j++) { // actual rendering loop
        for (size_t i = 0; i<width; i++) {
            float dir_x =  (i + 0.5) -  width/2.;
            float dir_y = -(j + 0.5) + height/2.;    // this flips the image at the same time
            float dir_z = -height/(2.*tan(fov/2.));
            Vec3f hit;
            if (sphere_trace(Vec3f(0, 0, 3), Vec3f(dir_x, dir_y, dir_z).normalize(), hit)) { // the camera is placed to (0,0,3) and it looks along the -z axis
                float noise_level = (sphere_radius-hit.norm())/noise_amplitude;
                Vec3f light_dir = (Vec3f(10, 10, 10) - hit).normalize();                     // one light is placed to (10,10,10)
                float light_intensity  = std::max(0.4f, light_dir*distance_field_normal(hit));
                framebuffer[i+j*width] = palette_fire((-.2 + noise_level)*2)*light_intensity;
            } else {
                framebuffer[i+j*width] = Vec3f(0.2, 0.7, 0.8); // background color
            }
        }
    }

    std::ofstream ofs("./out.ppm", std::ios::binary); // save the framebuffer to file
    ofs << "P6\n" << width << " " << height << "\n255\n";
    for (size_t i = 0; i < height*width; ++i) {
        for (size_t j = 0; j<3; j++) {
            ofs << (char)(std::max(0, std::min(255, static_cast<int>(255*framebuffer[i][j]))));
        }
    }
    ofs.close();

    return 0;
}

