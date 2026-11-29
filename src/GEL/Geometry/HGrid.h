/* ----------------------------------------------------------------------- *
 * This file is part of GEL, http://www.imm.dtu.dk/GEL
 * Copyright (C) the authors and DTU Informatics
 * For license and list of authors, see ../../doc/intro.pdf
 * ----------------------------------------------------------------------- */

/**
 * @file HGrid.h
 * @brief Hierarchical voxel grid - space saving.
 */

#ifndef __GEOMETRY_HGRID_H
#define __GEOMETRY_HGRID_H
// Author: J. Andreas B�rentzen,
// Created: Wed Jan 24 18:29:0

#include <vector>
#include <GEL/Geometry/AncestorGrid.h>
#include <GEL/Geometry/Cell.h>

namespace Geometry 
{
	/** \brief Hierarchical voxel grid. 

			In many cases we wish to save on the storage requirements of volumes.
			A hierarchical voxel grid is a volume representation where the volume 
			is divided into box shaped regions, and each region is represented only 
			if it contains voxels. This class template is for such a grid.
	*/
	template<class T, class CellT=DefaultCell<T,8> >
	class HGrid: public AncestorGrid<T,HGrid<T,CellT> > 
	{
	public:
		typedef T DataType;		
		typedef CellT CellType;

	private:

		/// Dimensions of top level grid.
		const CGLA::Vec3i top_dims;

		/// Top level grid. I.e. vector of sub grids.
		std::vector<CellT> top_grid;

		/// The default grid value, used to clear grid. 
		DataType default_val;
		
		/// Size of the top grid (number of cells x*y*z)
		int top_grid_size;

	public:

		const CGLA::Vec3i& get_top_dims() const {return top_dims;}
		
		int get_bottom_dim() const {return CellT::get_dim();}

		
	private:
 
		/// Get index into top level grid from int vector position.
		int get_top_index(const CGLA::Vec3i& idx) const
		{
			const CGLA::Vec3i top_idx = idx/get_bottom_dim();
			return (top_idx[2]*top_dims[1]+top_idx[1])*top_dims[0]+top_idx[0];
		}

	public:

		/// Construct grid of specified dimensions
		HGrid(const CGLA::Vec3i& dims, const T& val = T()):
			AncestorGrid<T,HGrid<T,CellT> >(dims),
			top_dims(dims/CellT::get_dim()+
							 CGLA::Vec3i(dims[0]%CellT::get_dim()?1:0,
													 dims[1]%CellT::get_dim()?1:0,
													 dims[2]%CellT::get_dim()?1:0)),
			top_grid(top_dims[0]*top_dims[1]*top_dims[2],CellT(val)),
			default_val(val), top_grid_size(top_grid.size())
		{}

		/** Store a voxel vox at position p in grid. The Cell will
				automatically subdivide if it is not already subdivided. */
 		void store(const CGLA::Vec3i& p, const T& vox)
		{
			assert(this->in_domain(p));
			top_grid[get_top_index(p)].store(p, vox);
		}

		/** Fill the half-open voxel box [lo, hi) with a single value.

				The box is clipped against the grid domain, so parts outside
				the grid are ignored. If the clipped box is empty, the grid
				is left unchanged. Voxels outside the box retain their values.

				A cell completely covered by the box is coalesced directly to
				the fill value without being expanded and written voxel by
				voxel. Partially covered cells are subdivided (if needed) and
				only the affected voxels are touched; afterwards the cell is
				coalesced again if all of its valid voxels hold the same
				value. Padding voxels of cells at the grid boundary (the grid
				dimensions need not be multiples of the cell dimension) are
				not part of the voxel domain and never influence this
				decision. */
		void fill_box(const CGLA::Vec3i& lo, const CGLA::Vec3i& hi, const T& value)
		{
			// Clip the half-open box against the domain [0, dims).
			const CGLA::Vec3i& dims = this->get_dims();
			const CGLA::Vec3i clo = CGLA::v_max(lo, CGLA::Vec3i(0));
			const CGLA::Vec3i chi = CGLA::v_min(hi, dims);
			if(clo[0]>=chi[0] || clo[1]>=chi[1] || clo[2]>=chi[2])
				return;

			const int D = CellT::get_dim();
			const CGLA::Vec3i cell_lo = clo / D;
			// First cell not touched (exclusive upper bound).
			const CGLA::Vec3i cell_hi = (chi - CGLA::Vec3i(1)) / D + CGLA::Vec3i(1);

			for(int cz=cell_lo[2]; cz<cell_hi[2]; ++cz)
				for(int cy=cell_lo[1]; cy<cell_hi[1]; ++cy)
					for(int cx=cell_lo[0]; cx<cell_hi[0]; ++cx)
					{
						const int ci = (cz*top_dims[1]+cy)*top_dims[0]+cx;
						CellT& cell = top_grid[ci];
						const CGLA::Vec3i origin(cx*D, cy*D, cz*D);
						// Extent of the voxel domain inside this cell: the
						// last cell in each axis may be clipped by dims.
						const CGLA::Vec3i valid_hi =
							CGLA::v_min(origin + CGLA::Vec3i(D), dims);
						const CGLA::Vec3i n_valid = valid_hi - origin;
						// Intersection of the fill box with this cell.
						const CGLA::Vec3i rlo = CGLA::v_max(clo, origin);
						const CGLA::Vec3i rhi = CGLA::v_min(chi, valid_hi);
						if(rlo[0]>=rhi[0] || rlo[1]>=rhi[1] || rlo[2]>=rhi[2])
							continue;
						const CGLA::Vec3i rsize = rhi - rlo;

						if(rsize == n_valid)
						{
							// The whole logical cell is covered: merge
							// into one value, no expansion or per-voxel
							// writes (whether or not it was subdivided).
							cell.coalesce(value);
							continue;
						}

						if(cell.is_coalesced())
						{
							if(cell[origin] == value)
								continue; // nothing changes, stay coalesced
							cell.split();
						}

						// Partial coverage (or an already subdivided cell):
						// touch only the voxels inside the fill box.
						T* data = cell.get();
						const CGLA::Vec3i llo = rlo - origin;
						for(int lz=llo[2]; lz<llo[2]+rsize[2]; ++lz)
							for(int ly=llo[1]; ly<llo[1]+rsize[1]; ++ly)
							{
								int row = (lz*D + ly)*D + llo[0];
								for(int lx=0; lx<rsize[0]; ++lx)
									data[row+lx] = value;
							}

						// Re-merge if every valid voxel (padding excluded)
						// now holds the same value.
						const T& v0 = data[0];
						bool all_equal = true;
						for(int lz=0; lz<n_valid[2] && all_equal; ++lz)
							for(int ly=0; ly<n_valid[1] && all_equal; ++ly)
							{
								int row = (lz*D + ly)*D;
								for(int lx=0; lx<n_valid[0]; ++lx)
									if(!(data[row+lx] == v0))
									{
										all_equal = false;
										break;
									}
							}
						if(all_equal)
							cell.coalesce(v0);
					}
		}


		/** Read only access to a voxel in the grid. */
 		const T& operator[](const CGLA::Vec3i& p) const
		{
			assert(this->in_domain(p));
			return top_grid[get_top_index(p)][p];
		}


//  		bool get(const CGLA::Vec3i& p, T* voxel)
// 		{
// 			assert(in_domain(p));
// 			CellT* cell = top_grid[get_top_index(p)];
// 			if(cell->is_coalesced()) return false;
// 			voxel = cell[p];
// 		}

		CellT& get_cell(const CGLA::Vec3i& p)
		{
			return top_grid[(p[2]*top_dims[1]+p[1])*top_dims[0]+p[0]];
		}

		const CellT& get_cell(const CGLA::Vec3i& p) const
		{
			return top_grid[(p[2]*top_dims[1]+p[1])*top_dims[0]+p[0]];
		}

		CellT& get_cell(int i) 
		{
			return top_grid[i];
		}

		const CellT& get_cell(int i) const
		{
			return top_grid[i];
		}

		void clear()
		{
			int N = top_grid.size();
			for(int i=0;i<N;++i)
				top_grid[i].coalesce(default_val);
		}
		
	};

}
#endif
