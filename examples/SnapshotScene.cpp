// SnapshotScene.cpp
//
// Headless demonstration of PagedVolume::snapshot(Region).
//
// A scene is built in a paged volume, read-only views are captured at different moments,
// the scene thread keeps editing and flushing the live volume, and two cubic meshes are
// finally written as Wavefront OBJ files:
//
//   .task-build/snapshot.obj  - extracted from an early captured view
//   .task-build/current.obj   - extracted from the live volume after later edits + flush
//
// The two files are non-empty and describe different scenes (one sphere versus a sphere
// with a carved tunnel and extra bumps).

#include "PolyVox/CubicSurfaceExtractor.h"
#include "PolyVox/Mesh.h"
#include "PolyVox/PagedVolume.h"
#include "PolyVox/Region.h"
#include "PolyVox/Vertex.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <tuple>

using namespace PolyVox;

namespace
{
	// A pager which keeps every chunk it has written out, so the volume can be flushed
	// and re-read without losing data.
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

	// The original scene: a noisy ball around the origin. The live volume and every
	// captured view agree on this until later edits happen.
	uint8_t ballValue(int32_t x, int32_t y, int32_t z)
	{
		const int32_t d2 = x * x + y * y + z * z;
		if (d2 >= 4 && d2 <= 30)
		{
			return static_cast<uint8_t>(1 + (static_cast<unsigned>(x * 3 + y * 5 + z * 7) & 0x3f));
		}
		return 0;
	}

	void buildScene(PagedVolume<uint8_t>* volume, const Region& region)
	{
		for (int32_t z = region.getLowerZ(); z <= region.getUpperZ(); ++z)
		{
			for (int32_t y = region.getLowerY(); y <= region.getUpperY(); ++y)
			{
				for (int32_t x = region.getLowerX(); x <= region.getUpperX(); ++x)
				{
					volume->setVoxel(x, y, z, ballValue(x, y, z));
				}
			}
		}
	}

	// Later edits: carve a tunnel through the ball and raise a row of bumps, so the
	// extracted surface differs from the captured one.
	void editScene(PagedVolume<uint8_t>* volume)
	{
		// Tunnel along +x through the middle of the ball.
		for (int32_t x = -8; x <= 8; ++x)
		{
			for (int32_t dy = -1; dy <= 1; ++dy)
			{
				for (int32_t dz = -1; dz <= 1; ++dz)
				{
					volume->setVoxel(x, dy, dz, 0);
				}
			}
		}

		// A ring of bumps around the top, each with a different material value.
		for (int32_t i = -6; i <= 6; i += 2)
		{
			volume->setVoxel(i, 5, -6, static_cast<uint8_t>(100 + i + 8));
			volume->setVoxel(i, 5, 6, static_cast<uint8_t>(120 + i + 8));
		}
	}

	// Write a cubic mesh as a minimal Wavefront OBJ. Positions are decoded from the
	// compact vertex representation and shifted by the mesh offset, so the file holds
	// world-space geometry.
	template <typename MeshType>
	bool writeObj(const MeshType& mesh, const std::string& path)
	{
		std::ofstream out(path.c_str());
		if (!out)
		{
			std::cerr << "Unable to open '" << path << "' for writing\n";
			return false;
		}

		out << "# PolyVox snapshot scene\n";
		out << "# vertices: " << mesh.getNoOfVertices() << " indices: " << mesh.getNoOfIndices() << "\n";

		const Vector3DInt32& offset = mesh.getOffset();

		for (uint32_t ct = 0; ct < mesh.getNoOfVertices(); ++ct)
		{
			const Vertex<typename MeshType::VertexType::DataType> decoded = decodeVertex(mesh.getVertex(ct));
			out << "v "
				<< (decoded.position.getX() + static_cast<float>(offset.getX())) << " "
				<< (decoded.position.getY() + static_cast<float>(offset.getY())) << " "
				<< (decoded.position.getZ() + static_cast<float>(offset.getZ())) << "\n";
		}

		for (uint32_t ct = 0; ct + 2 < mesh.getNoOfIndices(); ct += 3)
		{
			out << "f "
				<< (mesh.getIndex(ct) + 1) << " "
				<< (mesh.getIndex(ct + 1) + 1) << " "
				<< (mesh.getIndex(ct + 2) + 1) << "\n";
		}

		return out.good();
	}
}

int main(void)
{
	try
	{
		const Region sceneRegion(-10, -10, -10, 10, 10, 10);
		const Region extractRegion(-9, -9, -9, 9, 9, 9);
		// Capture the extraction region plus one voxel of neighbourhood on every side,
		// because the extractor peeks at -1 in each direction.
		const Region captureRegion(-10, -10, -10, 10, 10, 10);

		// A deliberately small resident budget, so the capture below has to load chunks
		// which do not fit in the cache at the same time.
		MemoryPager<uint8_t> pager;
		PagedVolume<uint8_t> volume(&pager, 1024 * 1024, 8);

		// 1. Build the original scene.
		buildScene(&volume, sceneRegion);

		// 2. Capture the original version, interleaved with a throwaway view which is
		//    released before the edit, to show view lifetimes overlapping a live scene.
		PagedVolumeReadView<uint8_t> earlyView = volume.snapshot(captureRegion);
		{
			PagedVolumeReadView<uint8_t> scratchView = volume.snapshot(captureRegion);
			const bool scratchMatchesEarly = (scratchView.getVoxel(-3, 2, 1) == earlyView.getVoxel(-3, 2, 1));
			if (!scratchMatchesEarly)
			{
				std::cerr << "Two views captured at the same moment should agree\n";
				return 1;
			}
		}

		// 3. Edit the live scene, then capture a second, newer view.
		editScene(&volume);
		PagedVolumeReadView<uint8_t> lateView = volume.snapshot(captureRegion);

		// 4. Keep using the scene thread: more writes and a flush while the views live.
		volume.setVoxel(0, 0, 0, 250);
		volume.flushAll();
		volume.getVoxel(0, 0, 0); // re-pages the block which was just flushed

		// The captured views are unaffected by the writes and the flush. (-2, 0, 0) is on
		// the surface of the original ball and inside the carved tunnel, so the early
		// view still has its ball material while the late view has an empty tunnel.
		const bool earlyStillOriginal = (earlyView.getVoxel(-2, 0, 0) == ballValue(-2, 0, 0))
			&& (earlyView.getVoxel(0, 0, 0) == ballValue(0, 0, 0));
		const bool lateViewSeeEdit = lateView.getVoxel(-2, 0, 0) == 0;
		const bool viewsDiffer = earlyView.getVoxel(-2, 0, 0) != lateView.getVoxel(-2, 0, 0);

		if (!earlyStillOriginal || !lateViewSeeEdit || !viewsDiffer)
		{
			std::cerr << "Snapshot isolation checks failed\n";
			return 1;
		}

		// 5. Produce the two meshes with the production cubic extractor.
		Mesh<CubicVertex<uint8_t> > snapshotMesh = extractCubicMesh(&earlyView, extractRegion);

		// The "current" mesh is extracted from the live volume after the edits and flush.
		Mesh<CubicVertex<uint8_t> > currentMesh = extractCubicMesh(&volume, extractRegion);

		if (snapshotMesh.isEmpty() || currentMesh.isEmpty())
		{
			std::cerr << "Expected both meshes to be non-empty\n";
			return 1;
		}

		if (!writeObj(snapshotMesh, ".task-build/snapshot.obj"))
		{
			return 1;
		}
		if (!writeObj(currentMesh, ".task-build/current.obj"))
		{
			return 1;
		}

		std::cout
			<< "Snapshot scene written:"
			<< " snapshot.obj (" << snapshotMesh.getNoOfVertices() << " vertices, "
			<< snapshotMesh.getNoOfIndices() << " indices)"
			<< " current.obj (" << currentMesh.getNoOfVertices() << " vertices, "
			<< currentMesh.getNoOfIndices() << " indices)"
			<< "; pageIns=" << pager.pageIns << " pageOuts=" << pager.pageOuts
			<< "\n";

		return 0;
	}
	catch (const std::exception& e)
	{
		std::cerr << "SnapshotScene failed: " << e.what() << "\n";
		return 1;
	}
}
