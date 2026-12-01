/*******************************************************************************
* The MIT License (MIT)
*
* Copyright (c) 2015 David Williams and Matthew Williams
*
* Permission is hereby granted, free of charge, to any person obtaining a copy
* of this software and associated documentation files (the "Software"), to deal
* in the Software without restriction, including without limitation the rights
* to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
* copies of the Software, and to permit persons to whom the Software is
* furnished to do so, subject to the following conditions:
*
* The above copyright notice and this permission notice shall be included in all
* copies or substantial portions of the Software.
*
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
* AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
* OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
* SOFTWARE.
*******************************************************************************/

#ifndef __PolyVox_PagedVolumeReadView_H__
#define __PolyVox_PagedVolumeReadView_H__

#ifndef SWIG

#include "Region.h"
#include "Vector.h"
#include "Impl/ErrorHandling.h"
#include "Impl/Morton.h"

#include <cstdint>
#include <map>
#include <memory>
#include <new>
#include <stdexcept>
#include <tuple>

namespace PolyVox
{
	template <typename _VoxelType>
	class PagedVolume;

	/**
	 * The immutable storage behind a single chunk version.
	 *
	 * A PagedVolume chunk owns one of these through a shared_ptr. A PagedVolumeReadView
	 * keeps additional shared_ptr instances for the versions it captured. The elements
	 * are only copied when the PagedVolume wants to modify a version which is still
	 * shared (copy-on-write), never when a snapshot is taken.
	 */
	template <typename _VoxelType>
	class PagedVolumeBlock
	{
	public:
		typedef _VoxelType VoxelType;

		explicit PagedVolumeBlock(uint16_t uSideLength)
			: m_uSideLength(uSideLength)
			, m_uNoOfVoxels(static_cast<uint32_t>(uSideLength) * uSideLength * uSideLength)
		{
			m_pData = static_cast<VoxelType*>(::operator new(sizeof(VoxelType) * m_uNoOfVoxels));
			for (uint32_t ct = 0; ct < m_uNoOfVoxels; ++ct)
			{
				new (&m_pData[ct]) VoxelType();
			}
		}

		// Copying a block is the expensive operation used by copy-on-write. Elements are
		// copied with the VoxelType copy constructor so that instrumented voxel types can
		// observe (and tests can distinguish) a real whole-block copy.
		PagedVolumeBlock(const PagedVolumeBlock& rhs)
			: m_uSideLength(rhs.m_uSideLength)
			, m_uNoOfVoxels(rhs.m_uNoOfVoxels)
		{
			m_pData = static_cast<VoxelType*>(::operator new(sizeof(VoxelType) * m_uNoOfVoxels));
			for (uint32_t ct = 0; ct < m_uNoOfVoxels; ++ct)
			{
				new (&m_pData[ct]) VoxelType(rhs.m_pData[ct]);
			}
		}

		~PagedVolumeBlock()
		{
			for (uint32_t ct = 0; ct < m_uNoOfVoxels; ++ct)
			{
				m_pData[ct].~VoxelType();
			}
			::operator delete(m_pData);
			m_pData = nullptr;
		}

		VoxelType* getData(void) const
		{
			return m_pData;
		}

		uint16_t getSideLength(void) const
		{
			return m_uSideLength;
		}

		uint32_t getNoOfVoxels(void) const
		{
			return m_uNoOfVoxels;
		}

		uint32_t getDataSizeInBytes(void) const
		{
			return m_uNoOfVoxels * sizeof(VoxelType);
		}

	private:
		/// Copy assignment is deliberately not implemented. Blocks are shared, not assigned.
		PagedVolumeBlock& operator=(const PagedVolumeBlock& /*rhs*/);

		VoxelType* m_pData;
		uint16_t m_uSideLength;
		uint32_t m_uNoOfVoxels;
	};

	/**
	 * An immutable, self-contained, copyable and movable read-only view of a closed
	 * Region of a PagedVolume.
	 *
	 * A view is produced by PagedVolume::snapshot(Region). It captures the chunk
	 * versions which were live when the snapshot call completed. It does not copy the
	 * voxel elements of the resident chunks: it shares the existing block versions and
	 * the volume performs copy-on-write if one of those blocks is modified later.
	 *
	 * Lifetime and threading contract (also applies to PagedVolume::snapshot):
	 * - Capturing must happen on the thread which owns the PagedVolume, serialised with
	 *   all other operations on that volume. Pager callbacks happen on that thread only.
	 * - Once snapshot() returns, the view has no reference to the PagedVolume or to its
	 *   Pager. It may be copied, moved, and read from any number of threads, each using
	 *   its own Sampler, while the owning thread keeps using the volume. Destroying the
	 *   volume, its Pager, flushing, evicting chunks or writing new values does not
	 *   change the captured values.
	 * - A Sampler holds a pointer to the particular PagedVolumeReadView object it was
	 *   constructed from. A Sampler must not outlive that View object (on any thread).
	 *   Copying or moving a View produces a new View with its own captured coordinates;
	 *   existing Samplers keep pointing at the original object.
	 * - Views keep historical voxel blocks alive outside the volume's resident-cache
	 *   budget. Capturing a region larger than the cache budget is allowed; all blocks
	 *   belonging to the captured region are retained.
	 * - Historical blocks held by a view are never written back to a Pager. Releasing
	 *   the last view (including on a worker thread) performs no Pager callback.
	 *
	 * The view implements the Volume protocol used by extractCubicMesh() and
	 * extractCubicMeshCustom(): VoxelType, getVoxel(), a nested Sampler with six
	 * movement directions and the 27-neighbourhood peek calls. The captured Region is
	 * the view's own read boundary: getVoxel() and every peek throw std::out_of_range
	 * when the requested position lies outside it. The view never falls back to the
	 * original volume and never asks the Pager for data.
	 */
	template <typename _VoxelType>
	class PagedVolumeReadView
	{
	public:
		typedef _VoxelType VoxelType;
		typedef PagedVolumeBlock<_VoxelType> Block;

		class Sampler
		{
		public:
			Sampler(const PagedVolumeReadView* view)
				: m_pView(view)
				, mXPosInVolume(0)
				, mYPosInVolume(0)
				, mZPosInVolume(0)
			{
			}

			~Sampler()
			{
			}

			/// A copied Sampler keeps its own current position and its view pointer.
			/// It must still not outlive the PagedVolumeReadView it was created from.
			Sampler(const Sampler& rhs) = default;
			Sampler& operator=(const Sampler& rhs) = default;

			Vector3DInt32 getPosition(void) const
			{
				return Vector3DInt32(mXPosInVolume, mYPosInVolume, mZPosInVolume);
			}

			VoxelType getVoxel(void) const
			{
				return m_pView->getVoxel(mXPosInVolume, mYPosInVolume, mZPosInVolume);
			}

			void setPosition(const Vector3DInt32& v3dNewPos)
			{
				setPosition(v3dNewPos.getX(), v3dNewPos.getY(), v3dNewPos.getZ());
			}

			void setPosition(int32_t xPos, int32_t yPos, int32_t zPos)
			{
				mXPosInVolume = xPos;
				mYPosInVolume = yPos;
				mZPosInVolume = zPos;
			}

			bool setVoxel(VoxelType /*tValue*/)
			{
				POLYVOX_THROW(not_implemented, "PagedVolumeReadView samplers are read-only.");
				return false;
			}

			void movePositiveX(void) { ++mXPosInVolume; }
			void movePositiveY(void) { ++mYPosInVolume; }
			void movePositiveZ(void) { ++mZPosInVolume; }

			void moveNegativeX(void) { --mXPosInVolume; }
			void moveNegativeY(void) { --mYPosInVolume; }
			void moveNegativeZ(void) { --mZPosInVolume; }

			VoxelType peekVoxel1nx1ny1nz(void) const { return m_pView->getVoxel(mXPosInVolume - 1, mYPosInVolume - 1, mZPosInVolume - 1); }
			VoxelType peekVoxel1nx1ny0pz(void) const { return m_pView->getVoxel(mXPosInVolume - 1, mYPosInVolume - 1, mZPosInVolume); }
			VoxelType peekVoxel1nx1ny1pz(void) const { return m_pView->getVoxel(mXPosInVolume - 1, mYPosInVolume - 1, mZPosInVolume + 1); }
			VoxelType peekVoxel1nx0py1nz(void) const { return m_pView->getVoxel(mXPosInVolume - 1, mYPosInVolume, mZPosInVolume - 1); }
			VoxelType peekVoxel1nx0py0pz(void) const { return m_pView->getVoxel(mXPosInVolume - 1, mYPosInVolume, mZPosInVolume); }
			VoxelType peekVoxel1nx0py1pz(void) const { return m_pView->getVoxel(mXPosInVolume - 1, mYPosInVolume, mZPosInVolume + 1); }
			VoxelType peekVoxel1nx1py1nz(void) const { return m_pView->getVoxel(mXPosInVolume - 1, mYPosInVolume + 1, mZPosInVolume - 1); }
			VoxelType peekVoxel1nx1py0pz(void) const { return m_pView->getVoxel(mXPosInVolume - 1, mYPosInVolume + 1, mZPosInVolume); }
			VoxelType peekVoxel1nx1py1pz(void) const { return m_pView->getVoxel(mXPosInVolume - 1, mYPosInVolume + 1, mZPosInVolume + 1); }

			VoxelType peekVoxel0px1ny1nz(void) const { return m_pView->getVoxel(mXPosInVolume, mYPosInVolume - 1, mZPosInVolume - 1); }
			VoxelType peekVoxel0px1ny0pz(void) const { return m_pView->getVoxel(mXPosInVolume, mYPosInVolume - 1, mZPosInVolume); }
			VoxelType peekVoxel0px1ny1pz(void) const { return m_pView->getVoxel(mXPosInVolume, mYPosInVolume - 1, mZPosInVolume + 1); }
			VoxelType peekVoxel0px0py1nz(void) const { return m_pView->getVoxel(mXPosInVolume, mYPosInVolume, mZPosInVolume - 1); }
			VoxelType peekVoxel0px0py0pz(void) const { return m_pView->getVoxel(mXPosInVolume, mYPosInVolume, mZPosInVolume); }
			VoxelType peekVoxel0px0py1pz(void) const { return m_pView->getVoxel(mXPosInVolume, mYPosInVolume, mZPosInVolume + 1); }
			VoxelType peekVoxel0px1py1nz(void) const { return m_pView->getVoxel(mXPosInVolume, mYPosInVolume + 1, mZPosInVolume - 1); }
			VoxelType peekVoxel0px1py0pz(void) const { return m_pView->getVoxel(mXPosInVolume, mYPosInVolume + 1, mZPosInVolume); }
			VoxelType peekVoxel0px1py1pz(void) const { return m_pView->getVoxel(mXPosInVolume, mYPosInVolume + 1, mZPosInVolume + 1); }

			VoxelType peekVoxel1px1ny1nz(void) const { return m_pView->getVoxel(mXPosInVolume + 1, mYPosInVolume - 1, mZPosInVolume - 1); }
			VoxelType peekVoxel1px1ny0pz(void) const { return m_pView->getVoxel(mXPosInVolume + 1, mYPosInVolume - 1, mZPosInVolume); }
			VoxelType peekVoxel1px1ny1pz(void) const { return m_pView->getVoxel(mXPosInVolume + 1, mYPosInVolume - 1, mZPosInVolume + 1); }
			VoxelType peekVoxel1px0py1nz(void) const { return m_pView->getVoxel(mXPosInVolume + 1, mYPosInVolume, mZPosInVolume - 1); }
			VoxelType peekVoxel1px0py0pz(void) const { return m_pView->getVoxel(mXPosInVolume + 1, mYPosInVolume, mZPosInVolume); }
			VoxelType peekVoxel1px0py1pz(void) const { return m_pView->getVoxel(mXPosInVolume + 1, mYPosInVolume, mZPosInVolume + 1); }
			VoxelType peekVoxel1px1py1nz(void) const { return m_pView->getVoxel(mXPosInVolume + 1, mYPosInVolume + 1, mZPosInVolume - 1); }
			VoxelType peekVoxel1px1py0pz(void) const { return m_pView->getVoxel(mXPosInVolume + 1, mYPosInVolume + 1, mZPosInVolume); }
			VoxelType peekVoxel1px1py1pz(void) const { return m_pView->getVoxel(mXPosInVolume + 1, mYPosInVolume + 1, mZPosInVolume + 1); }

		private:
			const PagedVolumeReadView* m_pView;
			int32_t mXPosInVolume;
			int32_t mYPosInVolume;
			int32_t mZPosInVolume;
		};

		/// Views are copyable. Both copies keep their own captured Region and block directory.
		PagedVolumeReadView(const PagedVolumeReadView& rhs)
			: m_region(rhs.m_region)
			, m_uChunkSideLength(rhs.m_uChunkSideLength)
			, m_uChunkSideLengthPower(rhs.m_uChunkSideLengthPower)
			, m_iChunkMask(rhs.m_iChunkMask)
			, m_blocks(rhs.m_blocks)
		{
		}

		/// Views are movable. The source is left empty by the generated move of the block directory.
		PagedVolumeReadView(PagedVolumeReadView&& rhs) = default;

		/// Views can be copy-assigned. Both sides keep their own captured Region and blocks.
		PagedVolumeReadView& operator=(const PagedVolumeReadView& rhs) = default;

		/// Views can be move-assigned.
		PagedVolumeReadView& operator=(PagedVolumeReadView&& rhs) = default;

		~PagedVolumeReadView()
		{
		}

		/// Gets a voxel at the position given by <tt>x,y,z</tt> coordinates.
		/// Throws std::out_of_range if the position is outside the captured Region.
		VoxelType getVoxel(int32_t uXPos, int32_t uYPos, int32_t uZPos) const
		{
			if (!m_region.containsPoint(uXPos, uYPos, uZPos))
			{
				POLYVOX_THROW(std::out_of_range, "Voxel position is outside the Region captured by this PagedVolumeReadView.");
			}

			const int32_t chunkX = uXPos >> m_uChunkSideLengthPower;
			const int32_t chunkY = uYPos >> m_uChunkSideLengthPower;
			const int32_t chunkZ = uZPos >> m_uChunkSideLengthPower;

			const uint16_t xOffset = static_cast<uint16_t>(uXPos & m_iChunkMask);
			const uint16_t yOffset = static_cast<uint16_t>(uYPos & m_iChunkMask);
			const uint16_t zOffset = static_cast<uint16_t>(uZPos & m_iChunkMask);

			auto iter = m_blocks.find(std::make_tuple(chunkX, chunkY, chunkZ));
			if (iter == m_blocks.end())
			{
				// The Region was captured as a unit, so every voxel inside it must have a block.
				POLYVOX_THROW(std::out_of_range, "No captured block for voxel position inside the captured Region.");
			}

			const uint32_t uVoxelIndexInBlock = morton256_x[xOffset] | morton256_y[yOffset] | morton256_z[zOffset];
			return iter->second->getData()[uVoxelIndexInBlock];
		}

		/// Gets a voxel at the position given by a 3D vector.
		VoxelType getVoxel(const Vector3DInt32& v3dPos) const
		{
			return getVoxel(v3dPos.getX(), v3dPos.getY(), v3dPos.getZ());
		}

		/// Setting a voxel is not supported: the view is read-only.
		void setVoxel(int32_t /*uXPos*/, int32_t /*uYPos*/, int32_t /*uZPos*/, VoxelType /*tValue*/)
		{
			POLYVOX_THROW(not_implemented, "PagedVolumeReadView is read-only.");
		}

		/// Setting a voxel is not supported: the view is read-only.
		void setVoxel(const Vector3DInt32& /*v3dPos*/, VoxelType /*tValue*/)
		{
			POLYVOX_THROW(not_implemented, "PagedVolumeReadView is read-only.");
		}

		/// The inclusive Region captured by this view. Reads outside it throw.
		const Region& getCapturedRegion(void) const
		{
			return m_region;
		}

		/// Alias for getCapturedRegion(), for code which expects a volume-like accessor.
		const Region& getEnclosingRegion(void) const
		{
			return m_region;
		}

		int32_t getWidth(void) const { return m_region.getWidthInVoxels(); }
		int32_t getHeight(void) const { return m_region.getHeightInVoxels(); }
		int32_t getDepth(void) const { return m_region.getDepthInVoxels(); }

		/// The size of the block versions retained by this view.
		/// This memory lies outside the originating PagedVolume's resident-cache budget.
		uint32_t calculateSizeInBytes(void) const
		{
			std::map< const void*, uint32_t > uniqueBlocks;
			for (auto iter = m_blocks.begin(); iter != m_blocks.end(); ++iter)
			{
				uniqueBlocks[iter->second.get()] = iter->second->getDataSizeInBytes();
			}

			uint32_t uTotal = 0;
			for (auto iter = uniqueBlocks.begin(); iter != uniqueBlocks.end(); ++iter)
			{
				uTotal += iter->second;
			}
			return uTotal;
		}

	private:
		friend class PagedVolume<_VoxelType>;

		PagedVolumeReadView(const Region& region, uint16_t uChunkSideLength, uint8_t uChunkSideLengthPower)
			: m_region(region)
			, m_uChunkSideLength(uChunkSideLength)
			, m_uChunkSideLengthPower(uChunkSideLengthPower)
			, m_iChunkMask(static_cast<int32_t>(uChunkSideLength - 1))
		{
		}

		void addBlock(int32_t iChunkX, int32_t iChunkY, int32_t iChunkZ, const std::shared_ptr<Block>& pBlock)
		{
			m_blocks[std::make_tuple(iChunkX, iChunkY, iChunkZ)] = pBlock;
		}

		Region m_region;
		uint16_t m_uChunkSideLength;
		uint8_t m_uChunkSideLengthPower;
		int32_t m_iChunkMask;
		std::map< std::tuple<int32_t, int32_t, int32_t>, std::shared_ptr<Block> > m_blocks;
	};
}

#endif // SWIG

#endif //__PolyVox_PagedVolumeReadView_H__
