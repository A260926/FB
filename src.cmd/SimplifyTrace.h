/////////////////////////////////////////////
//
// Optional analytic reverse-mode recording for the Fast Quadric simplifier.
//
// The forward entry points in Simplify.h accept an optional GradientTape*.
// When one is supplied the original collapse loop, thresholds, flip tests,
// border tests and stopping rules are performed unchanged; a small
// computational graph of the *continuous* operations is recorded alongside
// them.  pullback() then maps cotangents of the simplified mesh back to the
// vertices / triangle corners of the mesh as it was before simplification.
//
// Discrete decisions (candidate order, threshold comparisons, flip rejection,
// deleted sets, border tests, singular-system branch selection and the final
// endpoint / midpoint choice) are inherited from the forward pass and are not
// differentiated.
//
/////////////////////////////////////////////

#ifndef SIMPLIFY_TRACE_H
#define SIMPLIFY_TRACE_H

#include <array>
#include <cstddef>
#include <vector>

namespace Simplify
{

	class GradientTape;

	// Gradient with respect to the mesh passed to the recorded forward call.
	//   positions : one entry per input vertex
	//   uvs       : one entry per input triangle, each with three corners,
	//               each corner has all three (x, y, z) texture components.
	struct InputGradient
	{
		std::vector<std::array<double, 3> > positions;
		std::vector<std::array<std::array<double, 3>, 3> > uvs;
	};

	namespace Trace
	{
		// Recorded continuous operations.
		enum TraceOp
		{
			TRACE_VERTEX_INIT = 0, // input vertex position             (leaf)
			TRACE_QINIT,           // zero initial vertex quadric       (leaf)
			TRACE_PLANE,           // normalized-plane quadric          (3 positions)
			TRACE_ADDQ,            // quadric sum                       (2 quadrics)
			TRACE_POS,             // calculate_error() position        (quadric / 2 positions)
			TRACE_UV_INIT,         // initial per-corner uv             (leaf)
			TRACE_UV               // interpolated per-corner uv        (4 positions + 3 uvs)
		};

		// Node of the recorded expression graph.  Node ids follow creation
		// order; every parent id is smaller than the node id.
		struct TraceNode
		{
			int op;
			int dim;      // dimension of the node's continuous output
			int aux;      // branch kind (pos) / corner index (uv)
			int idx;      // input vertex or triangle index for leaves
			int in[8];    // parent node ids
			int nin;
			std::array<double, 16> value; // recorded primal value

			TraceNode () : op (0), dim (0), aux (0), idx (0), nin (0)
			{
				for (int i = 0; i < 8; ++i) in[i] = -1;
				value.fill (0.0);
			}
		};

		typedef void (*SimplifyRunner) (int, double, bool, GradientTape *);
		typedef void (*LosslessRunner) (bool, GradientTape *);

		// The recorded implementation (SimplifyTrace.cpp) installs itself into
		// these process-wide slots from a static initialiser.  They stay null
		// when that translation unit is not linked, so the original
		// header-only build keeps working unchanged.
		inline SimplifyRunner & simplify_runner ()
		{
			static SimplifyRunner runner = 0;
			return runner;
		}

		inline LosslessRunner & lossless_runner ()
		{
			static LosslessRunner runner = 0;
			return runner;
		}
	}

	// Recorded front ends (defined in SimplifyTrace.cpp).
	void record_simplify_mesh (int target_count, double agressiveness,
	                           bool verbose, GradientTape * tape);
	void record_simplify_mesh_lossless (bool verbose, GradientTape * tape);

	class GradientTape
	{
	public:
		GradientTape ();
		~GradientTape ();

		// Drop everything recorded so far.
		void reset ();

		// Reverse-mode pullback of
		//   sum <position_cotangents, simplified positions>
		// + sum <uv_cotangents, simplified per-corner uvs>.
		// The tape is not modified; repeated calls with different adjoints are
		// allowed.  Bad lengths or non-finite adjoints throw std::invalid_argument.
		InputGradient pullback (
			const std::vector<std::array<double, 3> > & position_cotangents,
			const std::vector<std::array<std::array<double, 3>, 3> > & uv_cotangents) const;

	private:
		void swap_data (GradientTape & other);

		std::vector<Trace::TraceNode> nodes_;
		std::vector<int> out_vertex_;
		std::vector<std::array<int, 3> > out_uv_;
		std::size_t input_vertex_count_;
		std::size_t input_triangle_count_;

		friend struct TraceRecorder;
		friend struct TracePublisher;
		friend void record_simplify_mesh (int, double, bool, GradientTape *);
		friend void record_simplify_mesh_lossless (bool, GradientTape *);
	};

} // namespace Simplify

#endif // SIMPLIFY_TRACE_H
