/*
 * Async / generation lifecycle tests.
 *
 * Exercises HullAttributionRunner against the real asynchronous V-HACD
 * implementation: a table is published only together with same-generation
 * hulls, and Cancel()/Clean() retire previously published data.
 */
#define ENABLE_VHACD_IMPLEMENTATION 1
#include "VHACD.h"
#include "HullAttribution.h"
#include "HullAttributionAsync.h"

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

using namespace hullattr;

namespace {

int g_failures = 0;
int g_checks = 0;

void report(bool ok, const std::string& message)
{
    ++g_checks;
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", message.c_str());
    if (!ok)
    {
        ++g_failures;
    }
}

#define CHECK(cond) report((cond), std::string(#cond) + " @ " + \
                           std::to_string(__LINE__))

// Closed L-groove mesh (same geometry as the integration demo).
void buildGroove(std::vector<double>& points, std::vector<uint32_t>& indices)
{
    const double polygon[6][2] = {
        {0, 0}, {2, 0}, {2, 1}, {1, 1}, {1, 2}, {0, 2}
    };
    for (int z = 0; z < 2; ++z)
    {
        for (const auto& xy : polygon)
        {
            points.push_back(xy[0]);
            points.push_back(xy[1]);
            points.push_back(static_cast<double>(z));
        }
    }
    auto tri = [&](uint32_t a, uint32_t b, uint32_t c) {
        indices.push_back(a); indices.push_back(b); indices.push_back(c);
    };
    for (int i = 1; i < 5; ++i)
    {
        tri(0, i, i + 1);
        tri(6, 7 + i, 6 + i);
    }
    for (int i = 0; i < 6; ++i)
    {
        const int j = (i + 1) % 6;
        tri(i, j, 6 + j);
        tri(i, 6 + j, 6 + i);
    }
}

VHACD::IVHACD::Parameters params()
{
    VHACD::IVHACD::Parameters p;
    p.m_asyncACD = false;       // internal voxel parallelism off for determinism
    p.m_resolution = 27000;
    p.m_maxConvexHulls = 2;
    p.m_shrinkWrap = false;
    return p;
}

bool spinUntilReady(HullAttributionRunner& runner, int timeoutSeconds = 120)
{
    const auto deadline = std::chrono::steady_clock::now()
                          + std::chrono::seconds(timeoutSeconds);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (runner.poll())
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

void testAsyncPublishSameGeneration()
{
    std::printf("testAsyncPublishSameGeneration\n");
    HullAttributionRunner runner(VHACD::CreateVHACD_ASYNC());

    std::vector<double> points;
    std::vector<uint32_t> indices;
    buildGroove(points, indices);

    const uint64_t gen = runner.start(points.data(),
                                      static_cast<uint32_t>(points.size() / 3),
                                      indices.data(),
                                      static_cast<uint32_t>(indices.size() / 3),
                                      params());
    CHECK(gen == 1);
    CHECK(!runner.hasTable()); // not published until the run completes

    CHECK(spinUntilReady(runner));
    CHECK(runner.hasTable());
    uint64_t publishedGen = 0;
    auto table = runner.currentTable(&publishedGen);
    CHECK(table != nullptr);
    CHECK(publishedGen == gen);
    CHECK(table->generation() == gen);

    // Every input triangle is covered, and rows follow input triangle order.
    bool allCovered = table->size() == indices.size() / 3;
    for (const auto& row : table->rows())
    {
        if (row.triangleIndex >= table->size() ||
            row.status == TriangleStatus::Unattributed ||
            row.status == TriangleStatus::Degenerate)
        {
            allCovered = false;
        }
    }
    CHECK(allCovered);
}

void testCancelInvalidates()
{
    std::printf("testCancelInvalidates\n");
    HullAttributionRunner runner(VHACD::CreateVHACD_ASYNC());

    std::vector<double> points;
    std::vector<uint32_t> indices;
    buildGroove(points, indices);

    const uint64_t gen1 = runner.start(points.data(),
                                       (uint32_t)(points.size() / 3),
                                       indices.data(),
                                       (uint32_t)(indices.size() / 3),
                                       params());
    CHECK(spinUntilReady(runner));
    CHECK(runner.hasTable());
    auto oldTable = runner.currentTable();
    CHECK(oldTable != nullptr);

    // A second generation supersedes the first; cancel it immediately.
    const uint64_t gen2 = runner.start(points.data(),
                                       (uint32_t)(points.size() / 3),
                                       indices.data(),
                                       (uint32_t)(indices.size() / 3),
                                       params());
    CHECK(gen2 == gen1 + 1);
    runner.cancel();

    CHECK(!runner.hasTable());       // old data is invalid
    CHECK(runner.currentTable() == nullptr);
    CHECK(!runner.poll());           // a stale completion cannot republish

    // The snapshot handed out before cancellation stays a valid immutable copy.
    CHECK(oldTable != nullptr && oldTable->generation() == gen1);
}

void testCleanInvalidatesAndRestart()
{
    std::printf("testCleanInvalidatesAndRestart\n");
    HullAttributionRunner runner(VHACD::CreateVHACD_ASYNC());

    std::vector<double> points;
    std::vector<uint32_t> indices;
    buildGroove(points, indices);

    runner.start(points.data(), (uint32_t)(points.size() / 3),
                 indices.data(), (uint32_t)(indices.size() / 3), params());
    CHECK(spinUntilReady(runner));
    CHECK(runner.hasTable());

    runner.clean();                 // mirrors IVHACD::Clean()
    CHECK(!runner.hasTable());
    CHECK(runner.currentTable() == nullptr);

    // A fresh generation after Clean can publish again.
    const uint64_t gen3 = runner.start(points.data(),
                                       (uint32_t)(points.size() / 3),
                                       indices.data(),
                                       (uint32_t)(indices.size() / 3),
                                       params());
    CHECK(gen3 == 2);
    CHECK(spinUntilReady(runner));
    uint64_t seen = 0;
    auto table = runner.currentTable(&seen);
    CHECK(table != nullptr && seen == gen3);
}

void testSynchronousRunnerAlsoWorks()
{
    std::printf("testSynchronousRunnerAlsoWorks\n");
    HullAttributionRunner runner(VHACD::CreateVHACD()); // blocking solver

    std::vector<double> points;
    std::vector<uint32_t> indices;
    buildGroove(points, indices);

    const uint64_t gen = runner.start(points.data(),
                                      (uint32_t)(points.size() / 3),
                                      indices.data(),
                                      (uint32_t)(indices.size() / 3),
                                      params());
    CHECK(runner.poll());           // synchronous solver is immediately ready
    CHECK(runner.currentTable() != nullptr);
    CHECK(runner.generation() == gen);
}

} // namespace

int main()
{
    testAsyncPublishSameGeneration();
    testCancelInvalidates();
    testCleanInvalidatesAndRestart();
    testSynchronousRunnerAlsoWorks();

    std::printf("\n%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
