#pragma once
#include <vector>
#include <cmath>
struct Vec3 {
    double x, y, z;
    Vec3(double x = 0, double y = 0, double z = 0) : x(x), y(y), z(z) {}
    Vec3 operator+(const Vec3& v) const { return Vec3(x + v.x, y + v.y, z + v.z); }
    Vec3 operator-(const Vec3& v) const { return Vec3(x - v.x, y - v.y, z - v.z); }
    Vec3 operator-() const { return Vec3(-x, -y, -z); } // Add this line
    Vec3 operator*(double d) const { return Vec3(x * d, y * d, z * d); }
    Vec3 operator*(const Vec3& v) const { return Vec3(x * v.x, y * v.y, z * v.z); }
    Vec3 normalize() const {
        double mg = sqrt(x * x + y * y + z * z);
        return Vec3(x / mg, y / mg, z / mg);
    }
    double dot(const Vec3& v) const { return x * v.x + y * v.y + z * v.z; }
    Vec3 cross(const Vec3& v) const {
        return Vec3(y * v.z - z * v.y, z * v.x - x * v.z, x * v.y - y * v.x);
    }
};
struct Ray {
    Vec3 origin, direction;
    Ray(const Vec3& origin, const Vec3& direction) : origin(origin), direction(direction) {}
};

struct Light {
    Vec3 position;
    Vec3 color;
    double intensity;
    double radius;  // For soft shadows
};

class Material {
public:
    Vec3 color;
    double reflectivity;
    double specularity;
    Material(const Vec3& c, double r, double s) : color(c), reflectivity(r), specularity(s) {}
};

struct Sphere {
    Vec3 center;
    double radius;
    Material material;
    Sphere(const Vec3& c, double r, const Material& m) : center(c), radius(r), material(m) {}
    bool intersect(const Ray& ray, double& t) const {
        Vec3 oc = ray.origin - center;
        double b = oc.dot(ray.direction);
        double c = oc.dot(oc) - radius * radius;
        double discriminant = b * b - c;
        if (discriminant < 0) return false;
        double sqrtd = sqrt(discriminant);
        double root = (-b - sqrtd);
        if (root < 0) {
            root = (-b + sqrtd);
            if (root < 0) return false;
        }
        t = root;
        return true;
    }
};

Vec3 sky_color(const Ray&);
bool check_ground_intersection(const Ray&, double&);
Vec3 soft_shadow(const Vec3&, const Vec3&, const Light&, const std::vector<Sphere>&, int);
Vec3 calculate_lighting(const Vec3&,const Vec3&,const Vec3&,const Material&,const std::vector<Light>&,const std::vector<Sphere>&);
Vec3 get_color(const Ray&,const std::vector<Sphere>&,const std::vector<Light>&,int);
