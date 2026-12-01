// SnapshotTarget.cpp
//
// Tests for PagedVolume::snapshot(Region) and the resulting PagedVolumeReadView.
//
// This file is compiled together with task_support/driver.c and check.h. It does not
// define main(); it registers capture, ownership and render task cases through the
// task_cases[] / task_case_count symbols and uses TASK_CHECK for assertions.

#include "task_support/check.h"

#include "PolyVox/CubicSurfaceExtractor.h"
#include "PolyVox/Mesh.h"
#include "PolyVox/PagedVolume.h"
#include "PolyVox/RawVolume.h"

#include <atomic>
#include <cstdint>
#include <exception>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <vector>

using namespace PolyVox;

namespace
{
	// -----------------------------------------------------------------------------
	// A value-type voxel which records element copies. A zero delta across snapshot()
	// proves the resident voxels were shared, and a delta of at least one whole block
	// on the first write proves copy-on-write ran; later writes staying below a block
	// prove a shared version is only detached once.
	// -----------------------------------------------------------------------------
	struct CopyStats
	{
		CopyStats() : copies(0) {}
		std::atomic<uint64_t> copies;
	};

	CopyStats g_copyStats;

	struct TrackedVoxel
	{
		uint8_t value;

		TrackedVoxel() : value(0) {}
		explicit TrackedVoxel(uint8_t v) : value(v) {}

		TrackedVoxel(const TrackedVoxel& rhs) : value(rhs.value)
		{
			++g_copyStats.copies;
		}

		TrackedVoxel& operator=(const TrackedVoxel& rhs)
		{
			value = rhs.value;
			++g_copyStats.copies;
			return *this;
		}
	};

	inline bool operator>(const TrackedVoxel& lhs, const TrackedVoxel& rhs)
	{
		return lhs.value > rhs.value;
	}

	inline bool operator==(const TrackedVoxel& lhs, const TrackedVoxel& rhs)
	{
		return lhs.value == rhs.value;
	}

	uint64_t copyCount(void)
	{
		return g_copyStats.copies.load();
	}

	// Silence expected std::out_of_range / not_implemented logging during the tests,
	// without losing the ability to observe exceptions.
	class SilentLogger : public PolyVox::Logger
	{
	public:
		void logTraceMessage(const std::string&) override {}
		void logDebugMessage(const std::string&) override {}
		void logInfoMessage(const std::string&) override {}
		void logWarningMessage(const std::string&) override {}
		void logErrorMessage(const std::string&) override {}
		void logFatalMessage(const std::string&) override {}
	};

	struct LoggerInstaller
	{
		LoggerInstaller() { PolyVox::setLoggerInstance(&m_logger); }
		SilentLogger m_logger;
	};

	LoggerInstaller g_loggerInstaller;

	// -----------------------------------------------------------------------------
	// A memory pager which retains every paged-out chunk and counts page-in/out calls.
	// -----------------------------------------------------------------------------
	template <typename VoxelType>
	class MemoryPager : public PagedVolume<VoxelType>::Pager
	{
	public:
		typedef PagedVolume<VoxelType> Volume;
		typedef typename Volume::Chunk Chunk;
		typedef std::tuple<int32_t, int32_t, int32_t> Key;

		MemoryPager() : pageIns(0), pageOuts(0) {}

		void pageIn(const Region& region, Chunk* pChunk) override
		{
			++pageIns;
			const int32_t side = region.getWidthInVoxels();
			for (int32_t z = 0; z < side; ++z)
			{
				for (int32_t y = 0; y < side; ++y)
				{
					for (int32_t x = 0; x < side; ++x)
					{
						const Key key(region.getLowerX() + x, region.getLowerY() + y, region.getLowerZ() + z);
						auto iter = saved.find(key);
						pChunk->setVoxel(x, y, z, iter == saved.end() ? VoxelType() : iter->second);
					}
				}
			}
		}

		void pageOut(const Region& region, Chunk* pChunk) override
		{
			++pageOuts;
			const int32_t side = region.getWidthInVoxels();
			for (int32_t z = 0; z < side; ++z)
			{
				for (int32_t y = 0; y < side; ++y)
				{
					for (int32_t x = 0; x < side; ++x)
					{
						const Key key(region.getLowerX() + x, region.getLowerY() + y, region.getLowerZ() + z);
						saved[key] = pChunk->getVoxel(x, y, z);
					}
				}
			}
		}

		std::map<Key, VoxelType> saved;
		int pageIns;
		int pageOuts;
	};

	// -----------------------------------------------------------------------------
	// Scene helpers.
	// -----------------------------------------------------------------------------
	uint8_t sceneValue(int32_t x, int32_t y, int32_t z)
	{
		const int32_t d2 = x * x + y * y + z * z;
		if (d2 >= 3 && d2 <= 15)
		{
			return static_cast<uint8_t>(1 + ((static_cast<unsigned>(x * 7 + y * 11 + z * 13)) & 0x7f));
		}
		return 0;
	}

	void fillVolume(PagedVolume<uint8_t>* volume, const Region& region)
	{
		for (int32_t z = region.getLowerZ(); z <= region.getUpperZ(); ++z)
		{
			for (int32_t y = region.getLowerY(); y <= region.getUpperY(); ++y)
			{
				for (int32_t x = region.getLowerX(); x <= region.getUpperX(); ++x)
				{
					volume->setVoxel(x, y, z, sceneValue(x, y, z));
				}
			}
		}
	}

	void fillVolume(PagedVolume<TrackedVoxel>* volume, const Region& region)
	{
		for (int32_t z = region.getLowerZ(); z <= region.getUpperZ(); ++z)
		{
			for (int32_t y = region.getLowerY(); y <= region.getUpperY(); ++y)
			{
				for (int32_t x = region.getLowerX(); x <= region.getUpperX(); ++x)
				{
					volume->setVoxel(x, y, z, TrackedVoxel(static_cast<uint8_t>(1 + ((static_cast<unsigned>(x * 3 + y * 5 + z * 7) >> 1) & 0x3f))));
				}
			}
		}
	}

	uint64_t foldView(const PagedVolumeReadView<uint8_t>& view)
	{
		const Region& region = view.getCapturedRegion();
		uint64_t hash = 1469598103934665603ULL;
		for (int32_t z = region.getLowerZ(); z <= region.getUpperZ(); ++z)
		{
			for (int32_t y = region.getLowerY(); y <= region.getUpperY(); ++y)
			{
				for (int32_t x = region.getLowerX(); x <= region.getUpperX(); ++x)
				{
					hash ^= static_cast<uint64_t>(view.getVoxel(x, y, z));
					hash *= 1099511628211ULL;
				}
			}
		}
		return hash;
	}

	// Decode-and-compare two cubic meshes including orientation of every triangle.
	template <typename MeshType>
	bool meshesMatch(const MeshType& lhs, const MeshType& rhs)
	{
		if (lhs.getNoOfVertices() != rhs.getNoOfVertices()) return false;
		if (lhs.getNoOfIndices() != rhs.getNoOfIndices()) return false;
		if (lhs.getOffset() != rhs.getOffset()) return false;

		for (uint32_t ct = 0; ct < lhs.getNoOfVertices(); ++ct)
		{
			const Vertex<typename MeshType::VertexType::DataType> a = decodeVertex(lhs.getVertex(ct));
			const Vertex<typename MeshType::VertexType::DataType> b = decodeVertex(rhs.getVertex(ct));
			if (!(a.position == b.position) || !(a.normal == b.normal) || !(a.data == b.data)) return false;
		}

		for (uint32_t ct = 0; ct < lhs.getNoOfIndices(); ++ct)
		{
			if (lhs.getIndex(ct) != rhs.getIndex(ct)) return false;

			if (ct % 3 == 2)
			{
				const Vertex<typename MeshType::VertexType::DataType> a0 = decodeVertex(lhs.getVertex(lhs.getIndex(ct - 2)));
				const Vertex<typename MeshType::VertexType::DataType> a1 = decodeVertex(lhs.getVertex(lhs.getIndex(ct - 1)));
				const Vertex<typename MeshType::VertexType::DataType> a2 = decodeVertex(lhs.getVertex(lhs.getIndex(ct)));
				const Vertex<typename MeshType::VertexType::DataType> b0 = decodeVertex(rhs.getVertex(rhs.getIndex(ct - 2)));
				const Vertex<typename MeshType::VertexType::DataType> b1 = decodeVertex(rhs.getVertex(rhs.getIndex(ct - 1)));
				const Vertex<typename MeshType::VertexType::DataType> b2 = decodeVertex(rhs.getVertex(rhs.getIndex(ct)));

				const Vector3DFloat ea1 = a1.position - a0.position;
				const Vector3DFloat ea2 = a2.position - a0.position;
				const Vector3DFloat na(
					ea1.getY() * ea2.getZ() - ea1.getZ() * ea2.getY(),
					ea1.getZ() * ea2.getX() - ea1.getX() * ea2.getZ(),
					ea1.getX() * ea2.getY() - ea1.getY() * ea2.getX());

				const Vector3DFloat eb1 = b1.position - b0.position;
				const Vector3DFloat eb2 = b2.position - b0.position;
				const Vector3DFloat nb(
					eb1.getY() * eb2.getZ() - eb1.getZ() * eb2.getY(),
					eb1.getZ() * eb2.getX() - eb1.getX() * eb2.getZ(),
					eb1.getX() * eb2.getY() - eb1.getY() * eb2.getX());

				if (!(na == nb)) return false;
				if (na.getX() == 0.0f && na.getY() == 0.0f && na.getZ() == 0.0f) return false; // degenerate triangle
			}
		}
		return true;
	}

	// A tiny reusable thread barrier so reader/writer ordering never relies on sleeps.
	class Barrier
	{
	public:
		explicit Barrier(int count) : m_count(count), m_waiting(0), m_generation(0) {}

		void wait(void)
		{
			std::unique_lock<std::mutex> lock(m_mutex);
			const int generation = m_generation;
			if (++m_waiting == m_count)
			{
				m_waiting = 0;
				++m_generation;
				m_condition.notify_all();
			}
			else
			{
				while (generation == m_generation)
				{
					m_condition.wait(lock);
				}
			}
		}

	private:
		std::mutex m_mutex;
		std::condition_variable m_condition;
		const int m_count;
		int m_waiting;
		int m_generation;
	};
}

// =============================================================================
// capture group
// =============================================================================

namespace
{
	// snapshot() must not copy already resident voxels.
	int case_capture_resident_no_copy(void)
	{
		MemoryPager<TrackedVoxel> pager;
		PagedVolume<TrackedVoxel> volume(&pager, 1024 * 1024, 8);
		const Region scene(-4, -4, -4, 4, 4, 4);
		fillVolume(&volume, scene);

		const uint64_t copiesBeforeCapture = copyCount();
		const Region captured(-3, -3, -3, 3, 3, 3);
		auto view = volume.snapshot(captured);

		TASK_CHECK(copyCount() == copiesBeforeCapture);

		TASK_CHECK(view.getVoxel(0, 0, 0).value == volume.getVoxel(0, 0, 0).value);
		TASK_CHECK(view.getVoxel(-3, -3, -3).value == volume.getVoxel(-3, -3, -3).value);
		TASK_CHECK(view.getVoxel(3, 3, 3).value == volume.getVoxel(3, 3, 3).value);
		TASK_CHECK(view.getCapturedRegion() == captured);
		return 0;
	}

	// The first write to a shared block copies it once; subsequent writes to the same
	// version do not copy the block again, while the view keeps the old values.
	int case_capture_cow_single_copy(void)
	{
		const uint64_t oneBlockCopies = 8 * 8 * 8;

		MemoryPager<TrackedVoxel> pager;
		PagedVolume<TrackedVoxel> volume(&pager, 1024 * 1024, 8);
		const Region scene(0, 0, 0, 7, 7, 7);
		fillVolume(&volume, scene);

		const uint64_t copiesBeforeCapture = copyCount();
		auto view = volume.snapshot(scene);
		TASK_CHECK(copyCount() == copiesBeforeCapture);

		const uint8_t oldValue = view.getVoxel(1, 1, 1).value;

		const uint64_t beforeFirstWrite = copyCount();
		volume.setVoxel(1, 1, 1, TrackedVoxel(static_cast<uint8_t>(oldValue + 10)));
		const uint64_t firstDelta = copyCount() - beforeFirstWrite;

		TASK_CHECK(firstDelta >= oneBlockCopies); // a whole block was copied
		TASK_CHECK(view.getVoxel(1, 1, 1).value == oldValue);
		TASK_CHECK(volume.getVoxel(1, 1, 1).value == static_cast<uint8_t>(oldValue + 10));

		const uint8_t secondOld = view.getVoxel(2, 1, 0).value;
		const uint64_t beforeSecondWrite = copyCount();
		volume.setVoxel(2, 1, 0, TrackedVoxel(200));
		const uint64_t secondDelta = copyCount() - beforeSecondWrite;

		TASK_CHECK(secondDelta < oneBlockCopies); // no whole-block copy
		TASK_CHECK(view.getVoxel(2, 1, 0).value == secondOld);
		TASK_CHECK(volume.getVoxel(2, 1, 0).value == 200);
		TASK_CHECK(secondOld != 200);

		const uint64_t beforeThirdWrite = copyCount();
		volume.setVoxel(3, 2, 1, TrackedVoxel(201));
		const uint64_t thirdDelta = copyCount() - beforeThirdWrite;
		TASK_CHECK(thirdDelta < oneBlockCopies);

		// Also exercise the instrumented comparison operators directly.
		TASK_CHECK(TrackedVoxel(201) > TrackedVoxel(200));
		TASK_CHECK(TrackedVoxel(201) == TrackedVoxel(201));
		return 0;
	}

	// Views captured at different times keep their own history; overlapping captures
	// share the common block version.
	int case_capture_overlapping_versions(void)
	{
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 8);

		const Region scene(-8, -4, -4, 8, 4, 4);
		fillVolume(&volume, scene);
		const Region common(-2, -2, -2, 2, 2, 2);
		auto viewA = volume.snapshot(common);

		for (int32_t z = common.getLowerZ(); z <= common.getUpperZ(); ++z)
		{
			for (int32_t y = common.getLowerY(); y <= common.getUpperY(); ++y)
			{
				for (int32_t x = common.getLowerX(); x <= common.getUpperX(); ++x)
				{
					volume.setVoxel(x, y, z, static_cast<uint8_t>(200 + ((x + y + z) & 0x1f)));
				}
			}
		}
		auto viewB = volume.snapshot(common);

		TASK_CHECK(viewA.getVoxel(0, 0, 0) == sceneValue(0, 0, 0));
		TASK_CHECK(viewB.getVoxel(0, 0, 0) != viewA.getVoxel(0, 0, 0));
		TASK_CHECK(foldView(viewA) != foldView(viewB));

		// A later capture without an intervening write shares the same version as viewB.
		auto viewC = volume.snapshot(common);
		TASK_CHECK(viewC.getVoxel(0, 0, 0) == viewB.getVoxel(0, 0, 0));
		TASK_CHECK(foldView(viewC) == foldView(viewB));

		// A further write detaches from B and C but not A.
		volume.setVoxel(0, 0, 0, 77);
		TASK_CHECK(viewA.getVoxel(0, 0, 0) == sceneValue(0, 0, 0));
		TASK_CHECK(viewB.getVoxel(0, 0, 0) != 77);
		TASK_CHECK(viewC.getVoxel(0, 0, 0) == viewB.getVoxel(0, 0, 0));
		TASK_CHECK(volume.getVoxel(0, 0, 0) == 77);
		return 0;
	}

	// Negative coordinates and movement across Morton chunk borders must stay exact.
	int case_capture_negative_and_chunk_crossing(void)
	{
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 8);
		const Region scene(-20, -20, -20, 20, 20, 20);
		fillVolume(&volume, scene);

		const Region captured(-9, -9, -9, 9, 9, 9);
		auto view = volume.snapshot(captured);
		TASK_CHECK(view.getCapturedRegion() == captured);

		for (int32_t i = -9; i <= 9; i += 3)
		{
			TASK_CHECK(view.getVoxel(i, -i, i) == sceneValue(i, -i, i));
		}

		// Direct reads inside chunks, including negative Morton-indexed positions.
		PagedVolumeReadView<uint8_t>::Sampler sampler(&view);
		sampler.setPosition(-8, -8, -8);
		for (int32_t i = 0; i < 4; ++i)
		{
			sampler.movePositiveX();
			sampler.movePositiveY();
			sampler.movePositiveZ();
			const Vector3DInt32 pos = sampler.getPosition();
			TASK_CHECK(sampler.getVoxel() == view.getVoxel(pos));
		}

		sampler.setPosition(0, 0, 0);
		for (int32_t i = 0; i < 4; ++i)
		{
			sampler.moveNegativeX();
			sampler.moveNegativeY();
			sampler.moveNegativeZ();
			const Vector3DInt32 pos = sampler.getPosition();
			TASK_CHECK(sampler.getVoxel() == view.getVoxel(pos));
		}

		// A sample bordering three chunk borders; all 27 peeks must match the view.
		sampler.setPosition(-1, -1, -1);
		TASK_CHECK(sampler.peekVoxel1nx1ny1nz() == view.getVoxel(-2, -2, -2));
		TASK_CHECK(sampler.peekVoxel1nx1ny0pz() == view.getVoxel(-2, -2, -1));
		TASK_CHECK(sampler.peekVoxel1nx0py1pz() == view.getVoxel(-2, -1, 0));
		TASK_CHECK(sampler.peekVoxel0px0py0pz() == view.getVoxel(-1, -1, -1));
		TASK_CHECK(sampler.peekVoxel1px1py1pz() == view.getVoxel(0, 0, 0));
		TASK_CHECK(sampler.peekVoxel1px0py1nz() == view.getVoxel(0, -1, -2));
		TASK_CHECK(sampler.peekVoxel0px1py1pz() == view.getVoxel(-1, 0, 0));
		return 0;
	}

	// Reads outside the captured Region must throw and must never consult the volume
	// or the Pager.
	int case_capture_boundary_throws(void)
	{
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 8);
		const Region scene(-4, -4, -4, 4, 4, 4);
		fillVolume(&volume, scene);

		const Region captured(-2, -2, -2, 2, 2, 2);
		auto view = volume.snapshot(captured);

		const int pageInsBefore = pager.pageIns;
		const int pageOutsBefore = pager.pageOuts;

		bool threw = false;
		try { view.getVoxel(3, 0, 0); } catch (const std::out_of_range&) { threw = true; }
		TASK_CHECK(threw);
		threw = false;
		try { view.getVoxel(-3, 0, 0); } catch (const std::out_of_range&) { threw = true; }
		TASK_CHECK(threw);
		threw = false;
		try { view.getVoxel(0, 3, 0); } catch (const std::out_of_range&) { threw = true; }
		TASK_CHECK(threw);
		threw = false;
		try { view.getVoxel(0, 0, -3); } catch (const std::out_of_range&) { threw = true; }
		TASK_CHECK(threw);

		// A peek which steps one voxel past a captured face throws as well.
		PagedVolumeReadView<uint8_t>::Sampler sampler(&view);
		sampler.setPosition(2, 0, 0);
		threw = false;
		try { sampler.peekVoxel1px0py0pz(); } catch (const std::out_of_range&) { threw = true; }
		TASK_CHECK(threw);

		TASK_CHECK(pager.pageIns == pageInsBefore);
		TASK_CHECK(pager.pageOuts == pageOutsBefore);

		// Reads exactly on the closed boundary still work.
		TASK_CHECK(view.getVoxel(2, 2, 2) == sceneValue(2, 2, 2));
		TASK_CHECK(view.getVoxel(-2, -2, -2) == sceneValue(-2, -2, -2));
		return 0;
	}

	// Copied and moved views keep their captured coordinates.
	int case_capture_copy_and_move(void)
	{
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 8);
		const Region scene(-6, -6, -6, 6, 6, 6);
		fillVolume(&volume, scene);

		const Region captured(-5, -5, -5, 5, 5, 5);
		auto view = volume.snapshot(captured);

		auto copied = view;
		TASK_CHECK(copied.getCapturedRegion() == captured);
		TASK_CHECK(copied.getVoxel(4, -4, 2) == view.getVoxel(4, -4, 2));

		PagedVolumeReadView<uint8_t> assigned = volume.snapshot(Region(0, 0, 0, 0, 0, 0));
		assigned = view;
		TASK_CHECK(assigned.getCapturedRegion() == captured);
		TASK_CHECK(assigned.getVoxel(-3, 3, 0) == view.getVoxel(-3, 3, 0));

		auto moved = static_cast<PagedVolumeReadView<uint8_t>&&>(copied);
		TASK_CHECK(moved.getCapturedRegion() == captured);
		TASK_CHECK(moved.getVoxel(0, 5, -5) == sceneValue(0, 5, -5));

		PagedVolumeReadView<uint8_t> moveAssigned = volume.snapshot(Region(1, 1, 1, 1, 1, 1));
		moveAssigned = static_cast<PagedVolumeReadView<uint8_t>&&>(moved);
		TASK_CHECK(moveAssigned.getCapturedRegion() == captured);
		TASK_CHECK(moveAssigned.getVoxel(-4, 0, 4) == sceneValue(-4, 0, 4));

		// A copied sampler carries its own coordinate.
		PagedVolumeReadView<uint8_t>::Sampler samplerA(&view);
		samplerA.setPosition(1, 2, 3);
		PagedVolumeReadView<uint8_t>::Sampler samplerB = samplerA;
		TASK_CHECK(samplerB.getPosition() == Vector3DInt32(1, 2, 3));
		samplerB.movePositiveX();
		TASK_CHECK(samplerA.getPosition() == Vector3DInt32(1, 2, 3));
		TASK_CHECK(samplerB.getPosition() == Vector3DInt32(2, 2, 3));

		// All copies stay at capture time after the live volume changes.
		volume.setVoxel(0, 0, 0, 250);
		TASK_CHECK(assigned.getVoxel(0, 0, 0) == sceneValue(0, 0, 0));
		TASK_CHECK(moveAssigned.getVoxel(0, 0, 0) == sceneValue(0, 0, 0));
		TASK_CHECK(view.getVoxel(0, 0, 0) == sceneValue(0, 0, 0));
		return 0;
	}

	// A normal PagedVolume sampler whose current chunk gets detached by copy-on-write
	// must observe the volume's new value, not a stale pointer into the old block.
	int case_capture_normal_sampler_sees_new_value(void)
	{
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 8);

		for (int32_t z = 0; z < 8; ++z)
		{
			for (int32_t y = 0; y < 8; ++y)
			{
				for (int32_t x = 0; x < 8; ++x)
				{
					volume.setVoxel(x, y, z, 1);
				}
			}
		}

		auto view = volume.snapshot(Region(0, 0, 0, 7, 7, 7));

		PagedVolume<uint8_t>::Sampler sampler(&volume);
		sampler.setPosition(3, 3, 3);
		TASK_CHECK(sampler.getVoxel() == 1);

		// The chunk is shared with the view, so this write detaches the block and moves
		// the chunk's data to a new address. The sampler is not re-positioned.
		volume.setVoxel(3, 3, 3, 5);

		TASK_CHECK(sampler.getVoxel() == 5);              // Volume's new value
		TASK_CHECK(view.getVoxel(3, 3, 3) == 1);          // Captured old value
		TASK_CHECK(volume.getVoxel(3, 3, 3) == 5);

		// Peeks across the cached pointer must also resolve into the new block.
		sampler.setPosition(3, 3, 3);
		TASK_CHECK(sampler.peekVoxel0px0py0pz() == 5);
		sampler.movePositiveX();
		TASK_CHECK(sampler.getVoxel() == volume.getVoxel(4, 3, 3));
		return 0;
	}
}

// =============================================================================
// ownership group
// =============================================================================

namespace
{
	// Fill a volume, snapshot it, then destroy both volume and view construction
	// context. Returns a view which outlives the volume.
	PagedVolumeReadView<uint8_t> captureAndDestroyVolume(MemoryPager<uint8_t>& pager)
	{
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 8);
		const Region scene(-4, -4, -4, 4, 4, 4);
		fillVolume(&volume, scene);
		return volume.snapshot(scene);
	}

	// A view must outlive the volume, and releasing it must not trigger any pager
	// callback; the volume's flush at destruction is the only page-out.
	int case_ownership_view_outlives_volume(void)
	{
		MemoryPager<uint8_t> pager;

		const int outsBeforeVolume = pager.pageOuts;
		PagedVolumeReadView<uint8_t> view = captureAndDestroyVolume(pager);
		TASK_CHECK(pager.pageOuts > outsBeforeVolume); // the volume flushed on destruction

		TASK_CHECK(view.getVoxel(0, 0, 0) == sceneValue(0, 0, 0));
		TASK_CHECK(view.getVoxel(-4, -4, -4) == sceneValue(-4, -4, -4));
		TASK_CHECK(view.getVoxel(4, 4, 4) == sceneValue(4, 4, 4));

		const int insAfterCapture = pager.pageIns;
		const int outsAfterCapture = pager.pageOuts;

		// Release copies of the view: no historical value may be written back, and no
		// read may reach the pager.
		{
			PagedVolumeReadView<uint8_t> dying = view;
			TASK_CHECK(dying.getVoxel(2, 0, -3) == view.getVoxel(2, 0, -3));
		}
		TASK_CHECK(pager.pageOuts == outsAfterCapture);
		TASK_CHECK(pager.pageIns >= insAfterCapture);

		// Release the last view too (destructor at end of scope).
		return 0;
	}

	// Destroying the original Volume and the Pager while a view survives must leave the
	// captured data readable, and releasing the view must not touch the (dead) Pager.
	int case_ownership_pager_destroyed_first(void)
	{
		MemoryPager<uint8_t>* pager = new MemoryPager<uint8_t>();
		PagedVolume<uint8_t>* volume = new PagedVolume<uint8_t>(pager, 1024 * 1024, 8);
		const Region scene(-4, -4, -4, 4, 4, 4);
		fillVolume(volume, scene);
		auto view = volume->snapshot(scene);

		// Destroy the volume (flushes into the pager), then delete the pager itself.
		delete volume;
		delete pager;

		// The view captured its values and owns its blocks independently of both.
		TASK_CHECK(view.getVoxel(0, 0, 0) == sceneValue(0, 0, 0));
		TASK_CHECK(view.getVoxel(-4, -4, -4) == sceneValue(-4, -4, -4));
		TASK_CHECK(view.getVoxel(4, 4, 4) == sceneValue(4, 4, 4));

		// Releasing the last view cannot call the destroyed pager.
		{
			PagedVolumeReadView<uint8_t> last = view;
			TASK_CHECK(last.getVoxel(2, -3, 1) == sceneValue(2, -3, 1));
		}
		return 0;
	}

	// flushAll() pages the current dirty blocks out with their latest values, clears
	// residency, and leaves the view untouched.
	int case_ownership_flush_latest_out(void)
	{
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 8);
		const Region scene(0, 0, 0, 15, 15, 15);
		fillVolume(&volume, scene);

		const Region captured(0, 0, 0, 7, 7, 7);
		auto view = volume.snapshot(captured);
		const uint64_t viewHash = foldView(view);

		volume.setVoxel(0, 0, 0, 90);
		TASK_CHECK(pager.pageOuts == 0);
		volume.flushAll();
		TASK_CHECK(pager.pageOuts >= 1);
		TASK_CHECK(foldView(view) == viewHash);
		TASK_CHECK(view.getVoxel(0, 0, 0) == sceneValue(0, 0, 0));

		auto savedIt = pager.saved.find(std::make_tuple(0, 0, 0));
		POLYVOX_ASSERT(savedIt != pager.saved.end(), "the flushed block should be in the pager");
		TASK_CHECK(savedIt->second == 90);

		// Residency is empty afterwards; the volume re-pages the latest values.
		TASK_CHECK(volume.getVoxel(0, 0, 0) == 90);

		// Releasing the view after the flush triggers no extra write-back.
		const int outsAfterFlush = pager.pageOuts;
		view = volume.snapshot(Region(0, 0, 0, 0, 0, 0));
		TASK_CHECK(pager.pageOuts == outsAfterFlush);
		return 0;
	}

	// A capture larger than the resident-cache budget must load every needed chunk,
	// chunk by chunk, and retain all requested versions.
	int case_ownership_over_budget_capture(void)
	{
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 16);

		// With a 1 Mb budget and 16^3 chunks the resident limit is 256 chunks. The
		// region below spans 8 chunks per axis = 512 chunks.
		const Region captured(-64, -64, -64, 63, 63, 63);
		uint8_t value = 0;
		for (int32_t z = captured.getLowerZ(); z <= captured.getUpperZ(); ++z)
		{
			for (int32_t y = captured.getLowerY(); y <= captured.getUpperY(); ++y)
			{
				for (int32_t x = captured.getLowerX(); x <= captured.getUpperX(); ++x)
				{
					volume.setVoxel(x, y, z, value++);
				}
			}
		}

		auto view = volume.snapshot(captured);

		const int64_t chunksPerAxis = 8;
		const int64_t expectedChunks = chunksPerAxis * chunksPerAxis * chunksPerAxis; // 512
		TASK_CHECK(expectedChunks > 256);

		// The volume can hold at most its resident budget; the view held more.
		const uint32_t residentChunks = volume.calculateSizeInBytes() / (16 * 16 * 16);
		TASK_CHECK(residentChunks <= 256);
		TASK_CHECK(static_cast<int64_t>(residentChunks) < expectedChunks);

		// Capturing a region larger than the budget must have loaded chunks which the
		// fill had already evicted; that shows up as page-ins by the capture itself.
		TASK_CHECK(pager.pageIns > 0);

		// Record the values at a coarse grid before making the pager forget everything.
		const int32_t nx = captured.getWidthInVoxels();
		const int32_t ny = captured.getHeightInVoxels();
		std::vector<std::tuple<int32_t, int32_t, int32_t, uint8_t> > samples;
		for (int32_t z = captured.getLowerZ(); z <= captured.getUpperZ(); z += 15)
		{
			for (int32_t y = captured.getLowerY(); y <= captured.getUpperY(); y += 15)
			{
				for (int32_t x = captured.getLowerX(); x <= captured.getUpperX(); x += 15)
				{
					samples.push_back(std::make_tuple(x, y, z, view.getVoxel(x, y, z)));
				}
			}
		}

		// The fill assigned increasing uint8 values in z,y,x order, so the expected value
		// is the linear fill index modulo 256.
		for (size_t i = 0; i < samples.size(); ++i)
		{
			const int32_t x = std::get<0>(samples[i]);
			const int32_t y = std::get<1>(samples[i]);
			const int32_t z = std::get<2>(samples[i]);
			const int32_t lx = x - captured.getLowerX();
			const int32_t ly = y - captured.getLowerY();
			const int32_t lz = z - captured.getLowerZ();
			const uint32_t index = static_cast<uint32_t>(lx + ly * nx + lz * nx * ny);
			TASK_CHECK(std::get<3>(samples[i]) == static_cast<uint8_t>(index & 0xff));
		}

		// Erase the pager's backing data. The view must still be able to return every
		// captured value, proving it retained the historical versions instead of re-reading
		// the pager.
		pager.saved.clear();

		for (size_t i = 0; i < samples.size(); ++i)
		{
			TASK_CHECK(view.getVoxel(std::get<0>(samples[i]), std::get<1>(samples[i]), std::get<2>(samples[i])) == std::get<3>(samples[i]));
		}
		return 0;
	}

	// Overlapping views captured at the same time share their common block version rather
	// than copying voxel elements.
	int case_capture_overlap_shares_version(void)
	{
		MemoryPager<TrackedVoxel> pager;
		PagedVolume<TrackedVoxel> volume(&pager, 1024 * 1024, 8);
		const Region scene(0, 0, 0, 7, 7, 7);
		fillVolume(&volume, scene);

		const uint64_t before = copyCount();
		auto first = volume.snapshot(Region(1, 1, 1, 6, 6, 6));
		auto second = volume.snapshot(Region(2, 2, 2, 5, 5, 5)); // overlap, no writes between

		TASK_CHECK(copyCount() == before); // both captures only took shared references
		TASK_CHECK(first.getVoxel(3, 3, 3).value == second.getVoxel(3, 3, 3).value);

		// A write detaches once for both views; both keep the same old value.
		const uint8_t oldValue = first.getVoxel(3, 3, 3).value;
		const uint64_t beforeWrite = copyCount();
		volume.setVoxel(3, 3, 3, TrackedVoxel(static_cast<uint8_t>(oldValue + 1)));
		TASK_CHECK(copyCount() - beforeWrite >= 8 * 8 * 8); // one shared block copied
		TASK_CHECK(first.getVoxel(3, 3, 3).value == oldValue);
		TASK_CHECK(second.getVoxel(3, 3, 3).value == oldValue);
		TASK_CHECK(volume.getVoxel(3, 3, 3).value == oldValue + 1);
		return 0;
	}

	// A view which shares blocks must not pin them; the normal cache budget still
	// evicts them, and the view keeps its captured values.
	int case_ownership_eviction_not_blocked(void)
	{
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 8);

		const Region captured(0, 0, 0, 7, 7, 7);
		for (int32_t z = 0; z <= 7; ++z)
		{
			for (int32_t y = 0; y <= 7; ++y)
			{
				for (int32_t x = 0; x <= 7; ++x)
				{
					volume.setVoxel(x, y, z, static_cast<uint8_t>(1 + ((x + y + z) & 0xff)));
				}
			}
		}
		auto view = volume.snapshot(captured);
		const int outsBeforePressure = pager.pageOuts;

		// Force far more chunks through the volume than the 2048-chunk budget so the
		// captured chunk is evicted. 20^3 = 8000 distinct chunks.
		for (int32_t cz = 0; cz < 20; ++cz)
		{
			for (int32_t cy = 0; cy < 20; ++cy)
			{
				for (int32_t cx = 0; cx < 20; ++cx)
				{
					volume.setVoxel(cx * 8, 4096 + cy * 8, 4096 + cz * 8, 0);
				}
			}
		}

		// Eviction of the shared chunk happened (it was dirty, so it was paged out).
		TASK_CHECK(pager.pageOuts > outsBeforePressure);

		// The view still has every captured value.
		for (int32_t z = 0; z <= 7; ++z)
		{
			for (int32_t y = 0; y <= 7; ++y)
			{
				for (int32_t x = 0; x <= 7; ++x)
				{
					TASK_CHECK(view.getVoxel(x, y, z) == static_cast<uint8_t>(1 + ((x + y + z) & 0xff)));
				}
			}
		}
		return 0;
	}

	// Releasing the last view on a worker thread must perform no pager callback.
	int case_ownership_worker_release_no_pager(void)
	{
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t>* volume = new PagedVolume<uint8_t>(&pager, 1024 * 1024, 8);
		const Region scene(-4, -4, -4, 4, 4, 4);
		fillVolume(volume, scene);

		PagedVolumeReadView<uint8_t>* view = new PagedVolumeReadView<uint8_t>(volume->snapshot(scene));

		const int outsBefore = pager.pageOuts;

		// Destroying the volume first pages its dirty blocks out, but the view survives.
		delete volume;

		// Snapshot the pager counters after the volume is gone: only the view release
		// remains, and it must not call the pager.
		const int insAfterVolume = pager.pageIns;
		const int outsAfterVolume = pager.pageOuts;

		uint8_t workerValue = 0;
		std::mutex valueMutex;

		// Now release the historical view on a separate thread. Do not depend on
		// POLYVOX_ASSERT here, because it may be compiled out; record results and check
		// them on this thread after the join.
		std::thread worker([view, &workerValue, &valueMutex]()
		{
			const uint8_t value = view->getVoxel(0, 0, 0);
			{
				std::lock_guard<std::mutex> lock(valueMutex);
				workerValue = value;
			}
			delete view;
		});
		worker.join();

		TASK_CHECK(workerValue == sceneValue(0, 0, 0));
		TASK_CHECK(pager.pageIns == insAfterVolume);
		TASK_CHECK(pager.pageOuts == outsAfterVolume);
		TASK_CHECK(pager.pageOuts > outsBefore); // the volume destruction did page out
		return 0;
	}
}

// =============================================================================
// render group
// =============================================================================

namespace
{
	// Compare the production extractor used on a view with the same extractor on an
	// independent RawVolume, including every decoded vertex and triangle orientation.
	int render_matches_raw(void)
	{
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 8);
		RawVolume<uint8_t> raw(Region(-8, -8, -8, 8, 8, 8));

		for (int32_t z = -8; z <= 8; ++z)
		{
			for (int32_t y = -8; y <= 8; ++y)
			{
				for (int32_t x = -8; x <= 8; ++x)
				{
					volume.setVoxel(x, y, z, sceneValue(x, y, z));
					raw.setVoxel(x, y, z, sceneValue(x, y, z));
				}
			}
		}

		const Region captured(-7, -7, -7, 7, 7, 7);
		auto view = volume.snapshot(captured);

		// Edit the live volume after capture; the mesh must reflect the captured scene.
		for (int32_t z = -8; z <= 8; ++z)
		{
			for (int32_t y = -8; y <= 8; ++y)
			{
				for (int32_t x = -8; x <= 8; ++x)
				{
					volume.setVoxel(x, y, z, sceneValue(x, y, z) == 0 ? static_cast<uint8_t>(180) : 0);
				}
			}
		}

		const Region extract(-6, -6, -6, 6, 6, 6);
		auto meshView = extractCubicMesh(&view, extract);
		auto meshRaw = extractCubicMesh(&raw, extract);

		TASK_CHECK(meshView.getNoOfVertices() > 0);
		TASK_CHECK(meshView.getNoOfIndices() > 0);
		TASK_CHECK(meshesMatch(meshView, meshRaw));
		TASK_CHECK(meshView.getOffset() == extract.getLowerCorner());
		return 0;
	}

	// extractCubicMeshCustom on the view, with negative coordinates and an asymmetric
	// extraction Region whose offset must remain the caller's.
	int render_custom_extractor_offset(void)
	{
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 8);
		RawVolume<uint8_t> raw(Region(-10, -10, -10, 10, 10, 10));

		for (int32_t z = -10; z <= 10; ++z)
		{
			for (int32_t y = -10; y <= 10; ++y)
			{
				for (int32_t x = -10; x <= 10; ++x)
				{
					volume.setVoxel(x, y, z, sceneValue(x, y, z));
					raw.setVoxel(x, y, z, sceneValue(x, y, z));
				}
			}
		}

		// Capture the extraction Region plus its -1 neighbourhood.
		auto view = volume.snapshot(Region(-9, -9, -9, 9, 9, 9));
		volume.flushAll();

		const Region extract(-7, -5, -3, 7, 5, 3);
		Mesh<CubicVertex<uint8_t>, uint16_t> meshView;
		Mesh<CubicVertex<uint8_t>, uint16_t> meshRaw;
		extractCubicMeshCustom(&view, extract, &meshView, DefaultIsQuadNeeded<uint8_t>(), true);
		extractCubicMeshCustom(&raw, extract, &meshRaw, DefaultIsQuadNeeded<uint8_t>(), true);

		TASK_CHECK(meshView.getNoOfVertices() > 0);
		TASK_CHECK(meshesMatch(meshView, meshRaw));
		TASK_CHECK(meshView.getOffset() == extract.getLowerCorner());
		return 0;
	}

	// A scene which spans many Morton chunks around the origin, captured, then the live
	// volume flushed; extraction of the view must still match the raw copy.
	int render_negative_chunk_scene(void)
	{
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 8);
		RawVolume<uint8_t> raw(Region(-18, -18, -18, 18, 18, 18));

		for (int32_t z = -18; z <= 18; ++z)
		{
			for (int32_t y = -18; y <= 18; ++y)
			{
				for (int32_t x = -18; x <= 18; ++x)
				{
					const bool solid = (x >= -12 && x <= 12 && y >= -12 && y <= 12 && z >= -12 && z <= 12)
						&& !(x >= -9 && x <= 9 && y >= -9 && y <= 9 && z >= -9 && z <= 9);
					const uint8_t value = solid ? static_cast<uint8_t>(1 + ((static_cast<unsigned>(x * 5 + y * 3 + z * 2)) & 0x7f)) : 0;
					volume.setVoxel(x, y, z, value);
					raw.setVoxel(x, y, z, value);
				}
			}
		}

		auto view = volume.snapshot(Region(-15, -15, -15, 15, 15, 15));
		volume.flushAll();

		const Region extract(-14, -14, -14, 14, 14, 14);
		auto meshView = extractCubicMesh(&view, extract);
		auto meshRaw = extractCubicMesh(&raw, extract);

		TASK_CHECK(meshView.getNoOfVertices() > 0);
		TASK_CHECK(meshesMatch(meshView, meshRaw));
		// Triangles have non-zero orientation and match; a second check guards against
		// an all-degenerate pass.
		bool sawNonZeroNormal = false;
		for (uint32_t tri = 0; tri + 2 < meshView.getNoOfIndices(); tri += 3)
		{
			const Vertex<uint8_t> a = decodeVertex(meshView.getVertex(meshView.getIndex(tri)));
			const Vertex<uint8_t> b = decodeVertex(meshView.getVertex(meshView.getIndex(tri + 1)));
			const Vertex<uint8_t> c = decodeVertex(meshView.getVertex(meshView.getIndex(tri + 2)));
			const Vector3DFloat e1 = b.position - a.position;
			const Vector3DFloat e2 = c.position - a.position;
			const Vector3DFloat n(
				e1.getY() * e2.getZ() - e1.getZ() * e2.getY(),
				e1.getZ() * e2.getX() - e1.getX() * e2.getZ(),
				e1.getX() * e2.getY() - e1.getY() * e2.getX());
			if (n.getX() != 0.0f || n.getY() != 0.0f || n.getZ() != 0.0f)
			{
				sawNonZeroNormal = true;
			}
		}
		TASK_CHECK(sawNonZeroNormal);
		return 0;
	}

	// A custom IsQuadNeeded functor must work on the view exactly as on a RawVolume.
	template <typename VoxelType>
	struct CustomIsQuadNeeded
	{
		bool operator()(VoxelType back, VoxelType front, VoxelType& materialToUse)
		{
			// Deliberately different from DefaultIsQuadNeeded.
			if (back > 1 && front <= 1)
			{
				materialToUse = static_cast<VoxelType>(back);
				return true;
			}
			return false;
		}
	};

	int render_custom_quad_predicate(void)
	{
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 8);
		RawVolume<uint8_t> raw(Region(-7, -7, -7, 7, 7, 7));

		for (int32_t z = -7; z <= 7; ++z)
		{
			for (int32_t y = -7; y <= 7; ++y)
			{
				for (int32_t x = -7; x <= 7; ++x)
				{
					const uint8_t v = static_cast<uint8_t>((x * x + y * y + z * z < 20) ? (1 + ((x + y + z + 21) & 0x7)) : 0);
					volume.setVoxel(x, y, z, v);
					raw.setVoxel(x, y, z, v);
				}
			}
		}

		auto view = volume.snapshot(Region(-7, -7, -7, 7, 7, 7));
		volume.setVoxel(0, 0, 0, 250);

		const Region extract(-6, -6, -6, 6, 6, 6);
		auto meshView = extractCubicMesh(&view, extract, CustomIsQuadNeeded<uint8_t>());
		auto meshRaw = extractCubicMesh(&raw, extract, CustomIsQuadNeeded<uint8_t>());

		TASK_CHECK(meshView.getNoOfVertices() > 0);
		TASK_CHECK(meshesMatch(meshView, meshRaw));
		TASK_CHECK(meshView.getOffset() == extract.getLowerCorner());
		return 0;
	}
	// threads while the scene thread keeps operating the volume. Ordering is driven by
	// a barrier, never by sleeps.
	int render_concurrent_views(void)
	{
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 8);
		RawVolume<uint8_t> rawOld(Region(-9, -9, -9, 9, 9, 9));
		RawVolume<uint8_t> rawNew(Region(-9, -9, -9, 9, 9, 9));

		const Region scene(-9, -9, -9, 9, 9, 9);
		for (int32_t z = -9; z <= 9; ++z)
		{
			for (int32_t y = -9; y <= 9; ++y)
			{
				for (int32_t x = -9; x <= 9; ++x)
				{
					const uint8_t v = sceneValue(x, y, z);
					volume.setVoxel(x, y, z, v);
					rawOld.setVoxel(x, y, z, v);
					rawNew.setVoxel(x, y, z, v);
				}
			}
		}

		const Region captured(-8, -8, -8, 8, 8, 8);
		auto viewOld = volume.snapshot(captured);

		// Modify a central block, then capture the new version.
		const Region changed(-4, -4, -4, 4, 4, 4);
		for (int32_t z = changed.getLowerZ(); z <= changed.getUpperZ(); ++z)
		{
			for (int32_t y = changed.getLowerY(); y <= changed.getUpperY(); ++y)
			{
				for (int32_t x = changed.getLowerX(); x <= changed.getUpperX(); ++x)
				{
					const uint8_t v = static_cast<uint8_t>(60 + ((x + y + z + 9) & 0x3f));
					volume.setVoxel(x, y, z, v);
					rawNew.setVoxel(x, y, z, v);
				}
			}
		}
		auto viewNew = volume.snapshot(captured);

		const Region extract(-7, -7, -7, 7, 7, 7);

		Mesh<CubicVertex<uint8_t> > meshOld;
		Mesh<CubicVertex<uint8_t> > meshNew;

		Barrier ready(3);
		Barrier go(3);

		std::thread readerOld([&]()
		{
			ready.wait();
			go.wait();
			meshOld = extractCubicMesh(&viewOld, extract);
		});
		std::thread readerNew([&]()
		{
			ready.wait();
			go.wait();
			meshNew = extractCubicMesh(&viewNew, extract);
		});

		// Scene thread: wait for both readers, release them, then keep editing.
		ready.wait();
		go.wait();
		for (int32_t i = 0; i < 32; ++i)
		{
			volume.setVoxel(i % 9, (i * 3) % 9, (i * 7) % 9, static_cast<uint8_t>(i));
		}
		volume.flushAll();

		readerOld.join();
		readerNew.join();

		TASK_CHECK(meshOld.getNoOfVertices() > 0);
		TASK_CHECK(meshNew.getNoOfVertices() > 0);
		TASK_CHECK(meshesMatch(meshOld, extractCubicMesh(&rawOld, extract)));
		TASK_CHECK(meshesMatch(meshNew, extractCubicMesh(&rawNew, extract)));
		TASK_CHECK(!meshesMatch(meshOld, meshNew)); // the two versions really differ

		return 0;
	}
}

// =============================================================================
// Registration
// =============================================================================

const struct task_case task_cases[] = {
	{ "capture", "resident_no_copy", case_capture_resident_no_copy },
	{ "capture", "cow_single_copy", case_capture_cow_single_copy },
	{ "capture", "overlapping_versions", case_capture_overlapping_versions },
	{ "capture", "negative_chunk_crossing", case_capture_negative_and_chunk_crossing },
	{ "capture", "overlap_shares_version", case_capture_overlap_shares_version },
	{ "capture", "boundary_throws", case_capture_boundary_throws },
	{ "capture", "copy_and_move", case_capture_copy_and_move },
	{ "capture", "normal_sampler_sees_new_value", case_capture_normal_sampler_sees_new_value },
	{ "ownership", "view_outlives_volume", case_ownership_view_outlives_volume },
	{ "ownership", "pager_destroyed_first", case_ownership_pager_destroyed_first },
	{ "ownership", "flush_latest_out", case_ownership_flush_latest_out },
	{ "ownership", "over_budget_capture", case_ownership_over_budget_capture },
	{ "ownership", "eviction_not_blocked", case_ownership_eviction_not_blocked },
	{ "ownership", "worker_release_no_pager", case_ownership_worker_release_no_pager },
	{ "render", "matches_raw", render_matches_raw },
	{ "render", "custom_extractor_offset", render_custom_extractor_offset },
	{ "render", "negative_chunk_scene", render_negative_chunk_scene },
	{ "render", "custom_quad_predicate", render_custom_quad_predicate },
	{ "render", "concurrent_views", render_concurrent_views },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
