#include "Config.h"
#include "Test.h"
#include "Maths.h"
#include "FlightMedium.h"
#include <algorithm>
#include <cstring>
#if CPU_CAN_DO_THREADS
#include "enkiTS/TaskScheduler_c.h"
#endif
#include <atomic>

// 46 spheres (2 emissive) when enabled; 9 spheres (1 emissive) when disabled
#define DO_BIG_SCENE 1

static Sphere s_Spheres[] =
{
    {float3(0,-100.5,-1), 100},
    {float3(2,0,-1), 0.5f},
    {float3(0,0,-1), 0.5f},
    {float3(-2,0,-1), 0.5f},
    {float3(2,0,1), 0.5f},
    {float3(0,0,1), 0.5f},
    {float3(-2,0,1), 0.5f},
    {float3(0.5f,1,0.5f), 0.5f},
    {float3(-1.5f,1.5f,0.f), 0.3f},
#if DO_BIG_SCENE
    {float3(4,0,-3), 0.5f}, {float3(3,0,-3), 0.5f}, {float3(2,0,-3), 0.5f}, {float3(1,0,-3), 0.5f}, {float3(0,0,-3), 0.5f}, {float3(-1,0,-3), 0.5f}, {float3(-2,0,-3), 0.5f}, {float3(-3,0,-3), 0.5f}, {float3(-4,0,-3), 0.5f},
    {float3(4,0,-4), 0.5f}, {float3(3,0,-4), 0.5f}, {float3(2,0,-4), 0.5f}, {float3(1,0,-4), 0.5f}, {float3(0,0,-4), 0.5f}, {float3(-1,0,-4), 0.5f}, {float3(-2,0,-4), 0.5f}, {float3(-3,0,-4), 0.5f}, {float3(-4,0,-4), 0.5f},
    {float3(4,0,-5), 0.5f}, {float3(3,0,-5), 0.5f}, {float3(2,0,-5), 0.5f}, {float3(1,0,-5), 0.5f}, {float3(0,0,-5), 0.5f}, {float3(-1,0,-5), 0.5f}, {float3(-2,0,-5), 0.5f}, {float3(-3,0,-5), 0.5f}, {float3(-4,0,-5), 0.5f},
    {float3(4,0,-6), 0.5f}, {float3(3,0,-6), 0.5f}, {float3(2,0,-6), 0.5f}, {float3(1,0,-6), 0.5f}, {float3(0,0,-6), 0.5f}, {float3(-1,0,-6), 0.5f}, {float3(-2,0,-6), 0.5f}, {float3(-3,0,-6), 0.5f}, {float3(-4,0,-6), 0.5f},
    {float3(1.5f,1.5f,-2), 0.3f},
#endif // #if DO_BIG_SCENE
};
const int kSphereCount = sizeof(s_Spheres) / sizeof(s_Spheres[0]);

static SpheresSoA s_SpheresSoA(kSphereCount);

struct Material
{
    enum Type { Lambert, Metal, Dielectric };
    Type type;
    float3pack albedo;
    float3pack emissive;
    float roughness;
    float ri;
};

static Material s_SphereMats[kSphereCount] =
{
    { Material::Lambert, float3(0.8f, 0.8f, 0.8f), float3(0,0,0), 0, 0, },
    { Material::Lambert, float3(0.8f, 0.4f, 0.4f), float3(0,0,0), 0, 0, },
    { Material::Lambert, float3(0.4f, 0.8f, 0.4f), float3(0,0,0), 0, 0, },
    { Material::Metal, float3(0.4f, 0.4f, 0.8f), float3(0,0,0), 0, 0 },
    { Material::Metal, float3(0.4f, 0.8f, 0.4f), float3(0,0,0), 0, 0 },
    { Material::Metal, float3(0.4f, 0.8f, 0.4f), float3(0,0,0), 0.2f, 0 },
    { Material::Metal, float3(0.4f, 0.8f, 0.4f), float3(0,0,0), 0.6f, 0 },
    { Material::Dielectric, float3(0.4f, 0.4f, 0.4f), float3(0,0,0), 0, 1.5f },
    { Material::Lambert, float3(0.8f, 0.6f, 0.2f), float3(30,25,15), 0, 0 },
#if DO_BIG_SCENE
    { Material::Lambert, float3(0.1f, 0.1f, 0.1f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.2f, 0.2f, 0.2f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.3f, 0.3f, 0.3f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.4f, 0.4f, 0.4f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.5f, 0.5f, 0.5f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.6f, 0.6f, 0.6f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.7f, 0.7f, 0.7f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.8f, 0.8f, 0.8f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.9f, 0.9f, 0.9f), float3(0,0,0), 0, 0, },
    { Material::Metal, float3(0.1f, 0.1f, 0.1f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.2f, 0.2f, 0.2f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.3f, 0.3f, 0.3f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.4f, 0.4f, 0.4f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.5f, 0.5f, 0.5f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.6f, 0.6f, 0.6f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.7f, 0.7f, 0.7f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.8f, 0.8f, 0.8f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.9f, 0.9f, 0.9f), float3(0,0,0), 0, 0, },
    { Material::Metal, float3(0.8f, 0.1f, 0.1f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.8f, 0.5f, 0.1f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.8f, 0.8f, 0.1f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.4f, 0.8f, 0.1f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.1f, 0.8f, 0.1f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.1f, 0.8f, 0.5f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.1f, 0.8f, 0.8f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.1f, 0.1f, 0.8f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.5f, 0.1f, 0.8f), float3(0,0,0), 0, 0, },
    { Material::Lambert, float3(0.8f, 0.1f, 0.1f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.8f, 0.5f, 0.1f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.8f, 0.8f, 0.1f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.4f, 0.8f, 0.1f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.1f, 0.8f, 0.1f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.1f, 0.8f, 0.5f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.1f, 0.8f, 0.8f), float3(0,0,0), 0, 0, }, { Material::Lambert, float3(0.1f, 0.1f, 0.8f), float3(0,0,0), 0, 0, }, { Material::Metal, float3(0.5f, 0.1f, 0.8f), float3(0,0,0), 0, 0, },
    { Material::Lambert, float3(0.1f, 0.2f, 0.5f), float3(3,10,20), 0, 0 },
#endif
};

static int s_EmissiveSpheres[kSphereCount];
static int s_EmissiveSphereCount;

static Camera s_Cam;

const float kMinT = 0.001f;
const float kMaxT = 1.0e7f;
const int kMaxDepth = 10;


bool HitWorld(const Ray& r, float tMin, float tMax, Hit& outHit, int& outID)
{
    outID = HitSpheres(r, s_SpheresSoA, tMin, tMax, outHit);
    return outID != -1;
}

// Direct sphere-light estimate shared by the original Lambert surface path and
// the new volume collision path.  The direction/solid-angle sampling of the
// real emissive spheres is used unchanged.
//   surface != nullptr : Lambert term with the surface cosine and the Su
//                        transmission law (shadow ray starts at a surface);
//   surface == nullptr : volume term with isotropic phase 1/(4*pi) and the Sc
//                        transmission law (shadow ray starts at a collision).
// When the flight medium is disabled no transmission factor is applied, so
// the original numerical term and RNG stream are preserved.
static float3 FlightSphereLightEstimate(const float3& pos,
                                         const float3* surfaceNormal,
                                         const float3* incomingDir,
                                         FlightOrigin transmissionOrigin,
                                         const float3& brdfAlbedo,
                                         const Material* selfMaterial,
                                         uint32_t& state, int& inoutRayCount)
{
    float3 lightE(0, 0, 0);
#if DO_LIGHT_SAMPLING
    const bool isSurface = (surfaceNormal != nullptr);
    for (int j = 0; j < s_EmissiveSphereCount; ++j)
    {
        int i = s_EmissiveSpheres[j];
        const Material& smat = s_SphereMats[i];
        if (selfMaterial != nullptr && &smat == selfMaterial)
            continue; // skip self
        const Sphere& s = s_Spheres[i];

        // create a random direction towards sphere
        // coord system for sampling: sw, su, sv
        float3 sc = s.center.toFloat3();
        float3 sw = normalize(sc - pos);
        float3 su = normalize(cross(fabs(sw.getX())>0.01f ? float3(0,1,0):float3(1,0,0), sw));
        float3 sv = cross(sw, su);
        // sample sphere by solid angle
        float cosAMax = sqrtf(1.0f - s.radius*s.radius / sqLength(pos-sc));
        float eps1 = RandomFloat01(state), eps2 = RandomFloat01(state);
        float cosA = 1.0f - eps1 + eps1 * cosAMax;
        float sinA = sqrtf(1.0f - cosA*cosA);
        float phi = 2 * kPI * eps2;
        float3 l = su * (cosf(phi) * sinA) + sv * (sinf(phi) * sinA) + sw * cosA;
        //l = normalize(l); // NOTE(fg): This is already normalized, by construction.

        // shoot shadow ray
        Hit lightHit;
        int hitID;
        ++inoutRayCount;
        if (HitWorld(Ray(pos, l), kMinT, kMaxT, lightHit, hitID) && hitID == i)
        {
            float omega = 2 * kPI * (1-cosAMax);
            float3 smatEmissive = smat.emissive.toFloat3();
            float3 lightTerm;
            if (isSurface)
            {
                float3 rdir = *incomingDir;
                AssertUnit(rdir);
                float3 nl = dot(*surfaceNormal, rdir) < 0 ? *surfaceNormal : -(*surfaceNormal);
                lightTerm = (brdfAlbedo * smatEmissive) * (std::max(0.0f, dot(l, nl)) * omega / kPI);
            }
            else
            {
                // Uniform-sphere phase p = 1/(4*pi); the cap sample has pdf
                // 1/omega, so the estimator weight is p * emissive * omega.
                lightTerm = (brdfAlbedo * smatEmissive) * (omega / (4.0f * kPI));
            }
            if (FlightConfigEnabled())
            {
                // Finite light segment transmission; d counts only the
                // box-union arc length.  A blocking entity already failed the
                // hitID == i test above.
                const double mediumD = FlightUnionLength(Ray(pos, l), (double)lightHit.t);
                const double trans = FlightSurvival(transmissionOrigin, FlightConfigSigma(), mediumD);
                lightTerm = lightTerm * (float)trans;
            }
            lightE += lightTerm;
        }
    }
#endif
    return lightE;
}


static bool Scatter(const Material& mat, const Ray& r_in, const Hit& rec, float3& attenuation, Ray& scattered, float3& outLightE, int& inoutRayCount, uint32_t& state)
{
    outLightE = float3(0,0,0);
    if (mat.type == Material::Lambert)
    {
        // random point on unit sphere that is tangent to the hit point
        float3 target = rec.pos + rec.normal + RandomUnitVector(state);
        scattered = Ray(rec.pos, normalize(target - rec.pos));
        float3 matAlbedo = mat.albedo.toFloat3();
        attenuation = matAlbedo;

        // sample lights (real sphere light direction/solid-angle sampling;
        // the flight medium adds the Su finite-segment transmission here)
#if DO_LIGHT_SAMPLING
        outLightE = FlightSphereLightEstimate(rec.pos, &rec.normal, &r_in.dir,
                                               SurfaceOrigin, matAlbedo, &mat,
                                               state, inoutRayCount);
#endif
        return true;
    }
    else if (mat.type == Material::Metal)
    {
        AssertUnit(r_in.dir); AssertUnit(rec.normal);
        float3 refl = reflect(r_in.dir, rec.normal);
        // reflected ray, and random inside of sphere based on roughness
        float roughness = mat.roughness;
#if DO_MITSUBA_COMPARE
        roughness = 0; // until we get better BRDF for metals
#endif
        scattered = Ray(rec.pos, normalize(refl + roughness*RandomInUnitSphere(state)));
        float3 matAlbedo = mat.albedo.toFloat3();
        attenuation = matAlbedo;
        return dot(scattered.dir, rec.normal) > 0;
    }
    else if (mat.type == Material::Dielectric)
    {
        AssertUnit(r_in.dir); AssertUnit(rec.normal);
        float3 outwardN;
        float3 rdir = r_in.dir;
        float3 refl = reflect(rdir, rec.normal);
        float nint;
        attenuation = float3(1,1,1);
        float3 refr;
        float reflProb;
        float cosine;
        if (dot(rdir, rec.normal) > 0)
        {
            outwardN = -rec.normal;
            nint = mat.ri;
            cosine = mat.ri * dot(rdir, rec.normal);
        }
        else
        {
            outwardN = rec.normal;
            nint = 1.0f / mat.ri;
            cosine = -dot(rdir, rec.normal);
        }
        if (refract(rdir, outwardN, nint, refr))
        {
            reflProb = schlick(cosine, mat.ri);
        }
        else
        {
            reflProb = 1;
        }
        if (RandomFloat01(state) < reflProb)
            scattered = Ray(rec.pos, normalize(refl));
        else
            scattered = Ray(rec.pos, normalize(refr));
    }
    else
    {
        attenuation = float3(1,0,1);
        return false;
    }
    return true;
}

static bool g_FlightConstantSky = false;

void FlightSetConstantSky(int enabled)
{
    g_FlightConstantSky = (enabled != 0);
}

// Sky color for the flight path.  Default reproduces the original gradient
// exactly; the optional constant sky is the Mitsuba-style environment color
// used by the regression reference.
static float3 FlightSkyColor(const float3& dir)
{
    if (g_FlightConstantSky)
        return float3(0.15f, 0.21f, 0.3f);
    float3 unitDir = dir;
    float t = 0.5f*(unitDir.getY() + 1.0f);
    return ((1.0f-t)*float3(1.0f, 1.0f, 1.0f) + t*float3(0.5f, 0.7f, 1.0f)) * 0.3f;
}

// Flight-aware production Trace.  Each call is one new start with the given
// free-path law; the shared FlightMedium step splits the finite ray into the
// merged box-union segments and carries the single sampled free-path budget.
// Volume collisions and entity events consume the same scattering depth.
static float3 FlightTrace(const Ray& r, int depth, int& inoutRayCount, uint32_t& state,
                          bool doMaterialE, FlightOrigin startOrigin, FlightTraceReport* rep)
{
    Hit rec;
    int id = 0;
    ++inoutRayCount;
    const bool hitEntity = HitWorld(r, kMinT, kMaxT, rec, id);
    const double tEnd = hitEntity ? (double)rec.t : (double)kMaxT;

    // Exactly one u per new start; segmentation/march keeps the remaining
    // medium distance across every box boundary (no resampling).
    const FlightStep step = FlightMakeStep(r, tEnd, startOrigin, state, rep);

    if (step.volumeCollision)
    {
        // Depth endpoint: only the accumulated endpoint contribution matters;
        // no scattering or direct-light estimate is performed here.
        if (depth >= kMaxDepth)
            return float3(0, 0, 0);

        const float3 p = r.pointAt((float)step.t);
        const float3 medAlbedo = FlightConfigAlbedo();

        // Volume direct light uses the real sphere-light sampling with the
        // CollisionOrigin Sc transmission on the finite light segment and the
        // isotropic phase 1/(4*pi) (the helper applies no surface cosine).
        const float3 volLight = FlightSphereLightEstimate(
            p, nullptr, nullptr, CollisionOrigin, medAlbedo, nullptr, state, inoutRayCount);

        // Albedo zero is pure absorption: throughput becomes zero and nothing
        // downstream can contribute.
        if (medAlbedo.getX() == 0.0f && medAlbedo.getY() == 0.0f && medAlbedo.getZ() == 0.0f)
            return volLight;

        // Isotropic direction on the unit sphere; the collision resets the
        // free-path law to CollisionOrigin for the next segment.
        const float3 newDir = RandomUnitVector(state);
        const Ray scattered(p, newDir);

        // The volume event already did the direct light estimate for every
        // sphere light, so an emissive hit reached by this continuation without
        // another scatter is attributed to that direct term.
        return volLight + medAlbedo *
            FlightTrace(scattered, depth + 1, inoutRayCount, state, false, CollisionOrigin, rep);
    }

    // The sampled free path survived the medium: reach the original entity or
    // sky with the original material logic and random stream structure.
    if (hitEntity)
    {
        Ray scattered;
        float3 attenuation;
        float3 lightE;
        const Material& mat = s_SphereMats[id];
        float3 matE = mat.emissive.toFloat3();
        if (depth < kMaxDepth && Scatter(mat, r, rec, attenuation, scattered, lightE, inoutRayCount, state))
        {
#if DO_LIGHT_SAMPLING
            if (!doMaterialE) matE = float3(0,0,0); // don't add material emission if told so
            // dor Lambert materials, we just did explicit light (emissive) sampling and already
            // for their contribution, so if next ray bounce hits the light again, don't add
            // emission
            doMaterialE = (mat.type != Material::Lambert);
#endif
            // A real surface scatter resets the free-path law to SurfaceOrigin.
            return matE + lightE + attenuation *
                FlightTrace(scattered, depth+1, inoutRayCount, state, doMaterialE, SurfaceOrigin, rep);
        }
        else
        {
            return matE;
        }
    }

    return FlightSkyColor(r.dir);
}

static float3 Trace(const Ray& r, int depth, int& inoutRayCount, uint32_t& state,
                    bool doMaterialE = true, FlightOrigin startOrigin = SurfaceOrigin,
                    FlightTraceReport* rep = nullptr)
{
    if (FlightConfigEnabled())
        return FlightTrace(r, depth, inoutRayCount, state, doMaterialE, startOrigin, rep);

    Hit rec;
    int id = 0;
    ++inoutRayCount;
    if (HitWorld(r, kMinT, kMaxT, rec, id))
    {
        Ray scattered;
        float3 attenuation;
        float3 lightE;
        const Material& mat = s_SphereMats[id];
        float3 matE = mat.emissive.toFloat3();
        if (depth < kMaxDepth && Scatter(mat, r, rec, attenuation, scattered, lightE, inoutRayCount, state))
        {
#if DO_LIGHT_SAMPLING
            if (!doMaterialE) matE = float3(0,0,0); // don't add material emission if told so
            // dor Lambert materials, we just did explicit light (emissive) sampling and already
            // for their contribution, so if next ray bounce hits the light again, don't add
            // emission
            doMaterialE = (mat.type != Material::Lambert);
#endif
            return matE + lightE + attenuation * Trace(scattered, depth+1, inoutRayCount, state, doMaterialE);
        }
        else
        {
            return matE;
        }
    }
    else
    {
        // sky
#if DO_MITSUBA_COMPARE
        return float3(0.15f,0.21f,0.3f); // easier compare with Mitsuba's constant environment light
#else
        float3 unitDir = r.dir;
        float t = 0.5f*(unitDir.getY() + 1.0f);
        return ((1.0f-t)*float3(1.0f, 1.0f, 1.0f) + t*float3(0.5f, 0.7f, 1.0f)) * 0.3f;
#endif
    }
}

// Public single-ray production entry (declared in FlightMedium.h).
float3 FlightTraceEntry(const Ray& ray, FlightOrigin origin, uint32_t& state, int& rays,
                         FlightTraceReport* report)
{
    return Trace(ray, 0, rays, state, true, origin, report);
}

// Regression hooks into the real light sampling / intersection machinery.
float3 FlightTestSphereLight(const float3& pos, const float3& normal, const float3& incomingDir,
                             FlightOrigin transmissionOrigin, const float3& brdfAlbedo,
                             uint32_t& state, int& rays)
{
    return FlightSphereLightEstimate(pos, &normal, &incomingDir, transmissionOrigin,
                                      brdfAlbedo, nullptr, state, rays);
}

float3 FlightTestVolumeLight(const float3& pos, FlightOrigin origin,
                             uint32_t& state, int& rays)
{
    return FlightSphereLightEstimate(pos, nullptr, nullptr, origin,
                                      FlightConfigAlbedo(), nullptr, state, rays);
}

bool FlightTestHitWorld(const Ray& ray, float tMin, float tMax, Hit& outHit, int& outID)
{
    return HitWorld(ray, tMin, tMax, outHit, outID);
}

#if CPU_CAN_DO_THREADS
static enkiTaskScheduler* g_TS;
#endif

void InitializeTest()
{
    #if CPU_CAN_DO_THREADS
    g_TS = enkiNewTaskScheduler();
    enkiInitTaskScheduler(g_TS);
    #endif
}

void ShutdownTest()
{
    #if CPU_CAN_DO_THREADS
    enkiDeleteTaskScheduler(g_TS);
    #endif
}

struct JobData
{
    float time;
    int frameCount;
    int screenWidth, screenHeight;
    float* backbuffer;
    Camera* cam;
    std::atomic<int> rayCount;
    unsigned testFlags;
};

static void TraceRowJob(uint32_t start, uint32_t end, uint32_t threadnum, void* data_)
{
    JobData& data = *(JobData*)data_;
    float* backbuffer = data.backbuffer + start * data.screenWidth * 4;
    float invWidth = 1.0f / data.screenWidth;
    float invHeight = 1.0f / data.screenHeight;
    float lerpFac = float(data.frameCount) / float(data.frameCount+1);
    if (data.testFlags & kFlagAnimate)
        lerpFac *= DO_ANIMATE_SMOOTHING;
    if (!(data.testFlags & kFlagProgressive))
        lerpFac = 0;
    int rayCount = 0;
    for (uint32_t y = start; y < end; ++y)
    {
        uint32_t state = (y * 9781 + data.frameCount * 6271) | 1;
        for (int x = 0; x < data.screenWidth; ++x)
        {
            float3 col(0, 0, 0);
            for (int s = 0; s < DO_SAMPLES_PER_PIXEL; s++)
            {
                float u = float(x + RandomFloat01(state)) * invWidth;
                float v = float(y + RandomFloat01(state)) * invHeight;
                Ray r = data.cam->GetRay(u, v, state);
                col += Trace(r, 0, rayCount, state);
            }
            col *= 1.0f / float(DO_SAMPLES_PER_PIXEL);

            float3 prev(backbuffer[0], backbuffer[1], backbuffer[2]);
            col = prev * lerpFac + col * (1-lerpFac);
            col.store(backbuffer);
            backbuffer += 4;
        }
    }
    data.rayCount += rayCount;
}

// Rebuild the SoA sphere layout, the emissive-sphere list and the camera from
// the current s_Spheres / s_SphereMats.  Shared by UpdateTest and the explicit
// regression scene setup.
static void SyncCpuScene(int screenWidth, int screenHeight)
{
    float3 lookfrom(0, 2, 3);
    float3 lookat(0, 0, 0);
    float distToFocus = 3;
#if DO_MITSUBA_COMPARE
    float aperture = 0.0f;
#else
    float aperture = 0.1f;
#endif
#if DO_BIG_SCENE
    aperture *= 0.2f;
#endif

    s_EmissiveSphereCount = 0;
    for (int i = 0; i < kSphereCount; ++i)
    {
        Sphere& s = s_Spheres[i];
        s.UpdateDerivedData();
        s_SpheresSoA.centerX[i] = s.center.x;
        s_SpheresSoA.centerY[i] = s.center.y;
        s_SpheresSoA.centerZ[i] = s.center.z;
        s_SpheresSoA.sqRadius[i] = s.radius * s.radius;
        s_SpheresSoA.invRadius[i] = s.invRadius;

        // Remember IDs of emissive spheres (light sources)
        const Material& smat = s_SphereMats[i];
        if (smat.emissive.x > 0 || smat.emissive.y > 0 || smat.emissive.z > 0)
        {
            s_EmissiveSpheres[s_EmissiveSphereCount] = i;
            s_EmissiveSphereCount++;
        }
    }

    s_Cam = Camera(lookfrom, lookat, float3(0, 1, 0), 60, float(screenWidth) / float(screenHeight), aperture, distToFocus);
}

void UpdateTest(float time, int frameCount, int screenWidth, int screenHeight, unsigned testFlags)
{
    if (testFlags & kFlagAnimate)
    {
        s_Spheres[1].center.y = cosf(time) + 1.0f;
        s_Spheres[8].center.z = sinf(time) * 0.3f;
    }
    (void)frameCount;
    SyncCpuScene(screenWidth, screenHeight);
}

// ---------------------------------------------------------------------------
// Deterministic CPU scene setup/restore for the flight regression suite.
// The original production sphere/material/camera state is snapshotted on the
// first install and restored verbatim by FlightTestSceneRestore.
// ---------------------------------------------------------------------------
static Sphere s_FlightSavedSpheres[kSphereCount];
static Material s_FlightSavedMats[kSphereCount];
static Camera s_FlightSavedCam;
static int s_FlightSavedEmissives[kSphereCount];
static int s_FlightSavedEmissiveCount = 0;
static bool s_FlightSceneSaved = false;

void FlightTestSceneInstall(const FlightTestSphereDesc* spheres, int count, int width, int height)
{
    if (!s_FlightSceneSaved)
    {
        std::memcpy(s_FlightSavedSpheres, s_Spheres, sizeof(s_Spheres));
        std::memcpy(s_FlightSavedMats, s_SphereMats, sizeof(s_SphereMats));
        s_FlightSavedCam = s_Cam;
        std::memcpy(s_FlightSavedEmissives, s_EmissiveSpheres, sizeof(s_EmissiveSpheres));
        s_FlightSavedEmissiveCount = s_EmissiveSphereCount;
        s_FlightSceneSaved = true;
    }

    // Neutralize every production slot first so the small explicit scene is
    // the only geometry the tracer can see.
    for (int i = 0; i < kSphereCount; ++i)
    {
        s_Spheres[i] = Sphere(float3(1.0e4f, 1.0e4f, 1.0e4f), 0.0f);
        s_Spheres[i].UpdateDerivedData();
        s_SphereMats[i] = Material{ Material::Lambert, float3(0, 0, 0), float3(0, 0, 0), 0.0f, 0.0f };
    }
    for (int i = 0; i < count; ++i)
    {
        const FlightTestSphereDesc& d = spheres[i];
        s_Spheres[i] = Sphere(float3(d.cx, d.cy, d.cz), d.radius);
        s_Spheres[i].UpdateDerivedData();
        Material m;
        m.type = (Material::Type)d.type;
        m.albedo = float3(d.ar, d.ag, d.ab);
        m.emissive = float3(d.er, d.eg, d.eb);
        m.roughness = d.roughness;
        m.ri = d.ri;
        s_SphereMats[i] = m;
    }
    SyncCpuScene(width, height);
}

void FlightTestSceneRestore(int width, int height)
{
    if (s_FlightSceneSaved)
    {
        std::memcpy(s_Spheres, s_FlightSavedSpheres, sizeof(s_Spheres));
        std::memcpy(s_SphereMats, s_FlightSavedMats, sizeof(s_SphereMats));
        s_Cam = s_FlightSavedCam;
        std::memcpy(s_EmissiveSpheres, s_FlightSavedEmissives, sizeof(s_EmissiveSpheres));
        s_EmissiveSphereCount = s_FlightSavedEmissiveCount;
        s_FlightSceneSaved = false; // next install re-snapshots the restored scene
    }
    UpdateTest(0, 0, width, height, 0);
}

void DrawTest(float time, int frameCount, int screenWidth, int screenHeight, float* backbuffer, int& outRayCount, unsigned testFlags)
{
    JobData args;
    args.time = time;
    args.frameCount = frameCount;
    args.screenWidth = screenWidth;
    args.screenHeight = screenHeight;
    args.backbuffer = backbuffer;
    args.cam = &s_Cam;
    args.testFlags = testFlags;
    args.rayCount = 0;

    #if CPU_CAN_DO_THREADS
    enkiTaskSet* task = enkiCreateTaskSet(g_TS, TraceRowJob);
    bool threaded = true;
    enkiAddTaskSetMinRange(g_TS, task, &args, screenHeight, threaded ? 4 : screenHeight);
    enkiWaitForTaskSet(g_TS, task);
    enkiDeleteTaskSet(g_TS, task);
    #else
    TraceRowJob(0, screenHeight, 0, &args);
    #endif

    outRayCount = args.rayCount;
}

void GetObjectCount(int& outCount, int& outObjectSize, int& outMaterialSize, int& outCamSize)
{
    outCount = kSphereCount;
    outObjectSize = sizeof(Sphere);
    outMaterialSize = sizeof(Material);
    outCamSize = sizeof(Camera);
}

void GetSceneDesc(void* outObjects, void* outMaterials, void* outCam, void* outEmissives, int* outEmissiveCount)
{
    memcpy(outObjects, s_Spheres, kSphereCount * sizeof(s_Spheres[0]));
    memcpy(outMaterials, s_SphereMats, kSphereCount * sizeof(s_SphereMats[0]));
    memcpy(outCam, &s_Cam, sizeof(s_Cam));
    memcpy(outEmissives, s_EmissiveSpheres, s_EmissiveSphereCount * sizeof(s_EmissiveSpheres[0]));
    *outEmissiveCount = s_EmissiveSphereCount;
}
