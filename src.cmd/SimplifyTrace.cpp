/////////////////////////////////////////////
//
// Analytic reverse-mode recording for the Fast Quadric simplifier.
//
// The recorded path reproduces the plain loops from Simplify.h exactly.  All
// discrete decisions (candidate order, thresholds, flips, border tests,
// deleted sets, singular / non-singular branch, chosen endpoint or midpoint)
// are evaluated with the original code and simply followed here.  The
// continuous operations are emitted into a small expression graph:
//
//   TRACE_VERTEX_INIT -> input vertex position          (leaf)
//   TRACE_QINIT       -> zero initial vertex quadric    (leaf)
//   TRACE_PLANE       -> normalized-plane quadric       (3 position parents)
//   TRACE_ADDQ        -> quadric sum                    (2 quadric parents)
//   TRACE_POS         -> calculate_error() position     (quadric / 2 positions)
//   TRACE_UV_INIT     -> initial per-corner uv          (leaf)
//   TRACE_UV          -> interpolated per-corner uv     (4 positions + 3 uvs)
//
// Reversing that graph is a handful of analytic adjoints per node, so the
// cost is proportional to what was recorded; no numerical differentiation,
// re-simplification or dense Jacobian is performed.
//
/////////////////////////////////////////////

#include "SimplifyTrace.h"
#include "Simplify.h"

#include <cmath>
#include <cstring>
#include <stdexcept>

namespace Simplify
{

// Publishes a completed recording into the caller's tape.
struct TracePublisher
{
	static void publish (GradientTape & dst, GradientTape & src)
	{
		dst.swap_data (src);
	}
};

namespace
{

// ------------------------------------------------------------------ helpers
const int QN = 10; // length of the symmetric-matrix (quadric) vector

// Quadric layout matches SymetricMatrix::m:
//   [aa, ab, ac, ad, bb, bc, bd, cc, cd, dd]

// Determinant of the 3x3 submatrix given by coefficient indices.
double q_det3 (const double q[QN], int a11, int a12, int a13,
               int a21, int a22, int a23, int a31, int a32, int a33)
{
	return q[a11]*q[a22]*q[a33] + q[a13]*q[a21]*q[a32] + q[a12]*q[a23]*q[a31]
	     - q[a13]*q[a22]*q[a31] - q[a11]*q[a23]*q[a32] - q[a12]*q[a21]*q[a33];
}

// Adjoint of n = normalize(cross(u, w)) given a cotangent on n.  `nn` is the
// normalized normal and `u` / `w` the pre-normalisation edge vectors.
void cross_normalize_adj (const double u[3], const double w[3], const double nn[3],
                          const double dnn[3], double du[3], double dw[3])
{
	double nrm[3] = { u[1]*w[2]-u[2]*w[1], u[2]*w[0]-u[0]*w[2], u[0]*w[1]-u[1]*w[0] };
	double len = std::sqrt (nrm[0]*nrm[0] + nrm[1]*nrm[1] + nrm[2]*nrm[2]);
	if (!(len > 0.0) || !std::isfinite (len))
	{ du[0]=du[1]=du[2]=dw[0]=dw[1]=dw[2]=0.0; return; }
	double inv = 1.0/len;
	double dnrm[3];
	double dot = nn[0]*dnn[0] + nn[1]*dnn[1] + nn[2]*dnn[2];
	for (int k = 0; k < 3; ++k)
		dnrm[k] = inv * (dnn[k] - nn[k]*dot);
	// nrm = u x w  =>  gu = w x dnrm, gw = dnrm x u
	du[0] = w[1]*dnrm[2] - w[2]*dnrm[1];
	du[1] = w[2]*dnrm[0] - w[0]*dnrm[2];
	du[2] = w[0]*dnrm[1] - w[1]*dnrm[0];
	dw[0] = dnrm[1]*u[2] - dnrm[2]*u[1];
	dw[1] = dnrm[2]*u[0] - dnrm[0]*u[2];
	dw[2] = dnrm[0]*u[1] - dnrm[1]*u[0];
}

void pos_of_node (const Trace::TraceNode & n, double p[3])
{
	p[0] = n.value[0]; p[1] = n.value[1]; p[2] = n.value[2];
}

typedef std::vector<std::array<double, 16> > Adj;

int add_node (std::vector<Trace::TraceNode> & nodes, int op, int dim, int aux,
              int idx, const int * in, int nin)
{
	Trace::TraceNode n;
	n.op = op;
	n.dim = dim;
	n.aux = aux;
	n.idx = idx;
	n.nin = nin;
	for (int i = 0; i < nin; ++i) n.in[i] = in[i];
	nodes.push_back (n);
	return (int)nodes.size () - 1;
}

void accumulate (Adj & adj, int id, const double * W, int dim)
{
	if (id < 0 || dim <= 0) return;
	std::array<double, 16> & a = adj[id];
	int lim = dim < 16 ? dim : 16;
	for (int k = 0; k < lim; ++k) a[k] += W[k];
}

void plane_pullback (const std::vector<Trace::TraceNode> & nodes, int id,
                     const double dq[QN], Adj & adj)
{
	const Trace::TraceNode & node = nodes[id];
	double p[3][3];
	for (int j = 0; j < 3; ++j)
		pos_of_node (nodes[node.in[j]], p[j]);
	double u[3] = { p[1][0]-p[0][0], p[1][1]-p[0][1], p[1][2]-p[0][2] };
	double w[3] = { p[2][0]-p[0][0], p[2][1]-p[0][1], p[2][2]-p[0][2] };
	double nrm[3] = { u[1]*w[2]-u[2]*w[1], u[2]*w[0]-u[0]*w[2], u[0]*w[1]-u[1]*w[0] };
	double len = std::sqrt (nrm[0]*nrm[0] + nrm[1]*nrm[1] + nrm[2]*nrm[2]);
	if (!(len > 0.0)) return;
	double inv = 1.0/len;
	double nn[3] = { nrm[0]*inv, nrm[1]*inv, nrm[2]*inv };
	double d = -(nn[0]*p[0][0] + nn[1]*p[0][1] + nn[2]*p[0][2]);

	double da = 2*dq[0]*nn[0] + dq[1]*nn[1] + dq[2]*nn[2] + dq[3]*d;
	double db = dq[1]*nn[0] + 2*dq[4]*nn[1] + dq[5]*nn[2] + dq[6]*d;
	double dc = dq[2]*nn[0] + dq[5]*nn[1] + 2*dq[7]*nn[2] + dq[8]*d;
	double dd = dq[3]*nn[0] + dq[6]*nn[1] + dq[8]*nn[2] + 2*dq[9]*d;

	double dnn[3] = { da, db, dc };
	for (int k = 0; k < 3; ++k) dnn[k] += dd * (-p[0][k]);
	double du[3], dw[3];
	cross_normalize_adj (u, w, nn, dnn, du, dw);
	double dp[3][3] = {
		{ -dd*nn[0] - du[0] - dw[0], -dd*nn[1] - du[1] - dw[1], -dd*nn[2] - du[2] - dw[2] },
		{ du[0], du[1], du[2] },
		{ dw[0], dw[1], dw[2] }
	};
	for (int j = 0; j < 3; ++j)
	{
		double g[3] = { dp[j][0], dp[j][1], dp[j][2] };
		accumulate (adj, node.in[j], g, 3);
	}
}

// Inverse of the 3x3 matrix with quadric-index layout [aa,ab,ac,ad,bb,bc,bd,cc,cd,dd].
// Since the quadric is symmetric, the upper triangle is enough.
void q_inverse3 (const double q[QN], double inv[QN])
{
	double a = q[0], b = q[1], c = q[2];
	double e = q[4], f = q[5];
	double i = q[7];
	double det = a*(e*i - f*f) - b*(b*i - f*c) + c*(b*f - e*c);
	double id = 1.0/det;
	inv[0] =  (e*i - f*f)*id;
	inv[1] = -(b*i - f*c)*id;
	inv[2] =  (b*f - e*c)*id;
	inv[3] = 0.0;
	inv[4] =  (a*i - c*c)*id;
	inv[5] = -(a*f - b*c)*id;
	inv[6] = 0.0;
	inv[7] =  (a*e - b*b)*id;
	inv[8] = 0.0;
	inv[9] = 0.0;
}

// Non-singular solve p(q); also returns the 3x10 jacobian dp/dq.
// The position is -A^-1 b where A is the 3x3 block and b the linear column.
void pos_solve (const double q[QN], double p[3], double J[3][QN])
{
	double inv[QN];
	q_inverse3 (q, inv);
	double bx = q[3], by = q[6], bz = q[8];
	// inv is stored as the symmetric upper triangle; expand the three rows.
	double R[3][3] = {
		{ inv[0], inv[1], inv[2] },
		{ inv[1], inv[4], inv[5] },
		{ inv[2], inv[5], inv[7] }
	};
	for (int r = 0; r < 3; ++r)
		p[r] = -(R[r][0]*bx + R[r][1]*by + R[r][2]*bz);

	// dA/dq and db/dq.  A entries: (0,0)=q0 (0,1)=q1 (0,2)=q2
	//                         (1,1)=q4 (1,2)=q5 (2,2)=q7
	// b = (q3, q6, q8).  dp = -dA^-1 b - A^-1 db, dA^-1 = -A^-1 dA A^-1.
	// For each coefficient k build the derivative matrix dA (symmetric) and db.
	for (int k = 0; k < QN; ++k)
	{
		double dA[3][3] = {{0,0,0},{0,0,0},{0,0,0}};
		double db[3] = {0,0,0};
		switch (k)
		{
		case 0: dA[0][0]=1; break;
		case 1: dA[0][1]=dA[1][0]=1; break;
		case 2: dA[0][2]=dA[2][0]=1; break;
		case 3: db[0]=1; break;
		case 4: dA[1][1]=1; break;
		case 5: dA[1][2]=dA[2][1]=1; break;
		case 6: db[1]=1; break;
		case 7: dA[2][2]=1; break;
		case 8: db[2]=1; break;
		default: break; // q9 is a constant offset, no effect on p
		}
		// dinv = -R * dA * R
		double tmp[3][3], dinv[3][3];
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c)
			{
				double s = 0;
				for (int m = 0; m < 3; ++m) s += dA[r][m]*R[m][c];
				tmp[r][c] = s;
			}
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c)
			{
				double s = 0;
				for (int m = 0; m < 3; ++m) s += R[r][m]*tmp[m][c];
				dinv[r][c] = -s;
			}
		double bvec[3] = { bx, by, bz };
		for (int r = 0; r < 3; ++r)
		{
			double s = 0;
			for (int m = 0; m < 3; ++m) s += dinv[r][m]*bvec[m];
			double t = 0;
			for (int m = 0; m < 3; ++m) t += R[r][m]*db[m];
			J[r][k] = -(s + t);
		}
	}
}

// Adjoint of a TRACE_UV node.
void uv_pullback (const std::vector<Trace::TraceNode> & nodes, int id,
                  const double co[3], Adj & adj)
{
	const Trace::TraceNode & n = nodes[id];
	double wu = n.value[3], wv = n.value[4], ww = n.value[5];

	// uv parents: w_j * cotangent.
	for (int j = 0; j < 3; ++j)
	{
		double w = (j == 0) ? wu : (j == 1 ? wv : ww);
		double g[3] = { w*co[0], w*co[1], w*co[2] };
		accumulate (adj, n.in[4 + j], g, 3);
	}

	// Position parents.
	double a[3], b[3], c[3], pp[3];
	pos_of_node (nodes[n.in[1]], a);
	pos_of_node (nodes[n.in[2]], b);
	pos_of_node (nodes[n.in[3]], c);
	pos_of_node (nodes[n.in[0]], pp);
	double e0[3] = { b[0]-a[0], b[1]-a[1], b[2]-a[2] };
	double e1[3] = { c[0]-a[0], c[1]-a[1], c[2]-a[2] };
	double e2[3] = { pp[0]-a[0], pp[1]-a[1], pp[2]-a[2] };
	double d00 = e0[0]*e0[0]+e0[1]*e0[1]+e0[2]*e0[2];
	double d01 = e0[0]*e1[0]+e0[1]*e1[1]+e0[2]*e1[2];
	double d11 = e1[0]*e1[0]+e1[1]*e1[1]+e1[2]*e1[2];
	double d20 = e2[0]*e0[0]+e2[1]*e0[1]+e2[2]*e0[2];
	double d21 = e2[0]*e1[0]+e2[1]*e1[1]+e2[2]*e1[2];
	double denom = d00*d11-d01*d01;
	if (!(denom != 0.0)) return;

	// Cotangent on weights u = 1-v-w, v, w.
	double cwu = 0, cwv = 0, cww = 0;
	for (int cc = 0; cc < 3; ++cc)
	{
		cwu += co[cc] * nodes[n.in[4]].value[cc];
		cwv += co[cc] * nodes[n.in[5]].value[cc];
		cww += co[cc] * nodes[n.in[6]].value[cc];
	}
	double cv = cwv - cwu;
	double cw = cww - cwu;

	double Nv = d11*d20 - d01*d21;
	double Nw = d00*d21 - d01*d20;
	double invd = 1.0/denom;
	double dv00 = -Nv*invd*invd*d11;
	double dv01 = -d21*invd + 2*d01*Nv*invd*invd;
	double dv11 = d20*invd - Nv*invd*invd*d00;
	double dv20 = d11*invd;
	double dv21 = -d01*invd;
	double dw00 = d21*invd - Nw*invd*invd*d11;
	double dw01 = -d20*invd + 2*d01*Nw*invd*invd;
	double dw11 = -Nw*invd*invd*d00;
	double dw20 = -d01*invd;
	double dw21 = d00*invd;

	double gd00 = cv*dv00 + cw*dw00;
	double gd01 = cv*dv01 + cw*dw01;
	double gd11 = cv*dv11 + cw*dw11;
	double gd20 = cv*dv20 + cw*dw20;
	double gd21 = cv*dv21 + cw*dw21;

	double ge0[3], ge1[3], ge2[3];
	for (int k = 0; k < 3; ++k)
	{
		ge0[k] = 2*gd00*e0[k] + gd01*e1[k] + gd20*e2[k];
		ge1[k] = 2*gd11*e1[k] + gd01*e0[k] + gd21*e2[k];
		ge2[k] = gd20*e0[k] + gd21*e1[k];
	}
	double gp[3], ga[3], gb[3], gc[3];
	for (int k = 0; k < 3; ++k)
	{
		gb[k] = ge0[k];
		gc[k] = ge1[k];
		gp[k] = ge2[k];
		ga[k] = -(ge0[k] + ge1[k] + ge2[k]);
	}
	accumulate (adj, n.in[0], gp, 3); // collapse position
	accumulate (adj, n.in[1], ga, 3); // corner a = triangle v[0]
	accumulate (adj, n.in[2], gb, 3); // corner b = triangle v[1]
	accumulate (adj, n.in[3], gc, 3); // corner c = triangle v[2]
}

// Adjoint of a TRACE_POS node.
void pos_pullback (const std::vector<Trace::TraceNode> & nodes, int id,
                   const double co[3], Adj & adj)
{
	const Trace::TraceNode & n = nodes[id];
	if (n.aux == 0)
	{
		const Trace::TraceNode & qn = nodes[n.in[0]];
		double q[QN];
		for (int k = 0; k < QN; ++k) q[k] = qn.value[k];
		double p[3], J[3][QN];
		pos_solve (q, p, J);
		double dq[QN];
		for (int k = 0; k < QN; ++k)
			dq[k] = co[0]*J[0][k] + co[1]*J[1][k] + co[2]*J[2][k];
		accumulate (adj, n.in[0], dq, QN);
	}
	else if (n.aux == 1) // endpoint i0
	{
		accumulate (adj, n.in[0], co, 3);
	}
	else if (n.aux == 2) // endpoint i1
	{
		accumulate (adj, n.in[1], co, 3);
	}
	else // midpoint
	{
		double g[3] = { 0.5*co[0], 0.5*co[1], 0.5*co[2] };
		accumulate (adj, n.in[0], g, 3);
		accumulate (adj, n.in[1], g, 3);
	}
}

} // namespace

// ------------------------------------------------------------------ recorder
struct TraceRecorder
{
	GradientTape & tape;

	std::vector<int> vert_pos;               // position node per vertex
	std::vector<int> vert_q;                 // quadric node per vertex
	std::vector<std::array<int, 3> > tri_uv; // corner uv nodes per triangle

	explicit TraceRecorder (GradientTape & t)
	: tape (t), vert_pos (), vert_q (), tri_uv ()
	{
		tape.nodes_.clear ();
		tape.out_vertex_.clear ();
		tape.out_uv_.clear ();
		tape.input_vertex_count_ = 0;
		tape.input_triangle_count_ = 0;
	}

	int add (int op, int dim, int aux, int idx, const int * in, int nin)
	{
		return add_node (tape.nodes_, op, dim, aux, idx, in, nin);
	}

	void snapshot ()
	{
		tape.input_vertex_count_ = vertices.size ();
		tape.input_triangle_count_ = triangles.size ();

		vert_pos.resize (vertices.size ());
		vert_q.resize (vertices.size ());
		for (std::size_t i = 0; i < vertices.size (); ++i)
		{
			const vec3f & p = vertices[i].p;
			if (!std::isfinite (p.x) || !std::isfinite (p.y) || !std::isfinite (p.z))
				throw std::runtime_error ("simplify trace: non-finite input vertex");
			int id = add (Trace::TRACE_VERTEX_INIT, 3, 0, (int)i, 0, 0);
			tape.nodes_[id].value[0] = p.x;
			tape.nodes_[id].value[1] = p.y;
			tape.nodes_[id].value[2] = p.z;
			vert_pos[i] = id;

			int qid = add (Trace::TRACE_QINIT, QN, 0, (int)i, 0, 0);
			vert_q[i] = qid;
		}

		tri_uv.resize (triangles.size ());
		for (std::size_t i = 0; i < triangles.size (); ++i)
		{
			const Triangle & t = triangles[i];
			for (int k = 0; k < 3; ++k)
			{
				if (t.v[k] < 0 || (std::size_t)t.v[k] >= vertices.size ())
					throw std::invalid_argument ("simplify trace: corner index out of range");
				const vec3f & uv = t.uvs[k];
				if (!std::isfinite (uv.x) || !std::isfinite (uv.y) || !std::isfinite (uv.z))
					throw std::runtime_error ("simplify trace: non-finite input uv");
				int id = add (Trace::TRACE_UV_INIT, 3, k, (int)i, 0, 0);
				tape.nodes_[id].value[0] = uv.x;
				tape.nodes_[id].value[1] = uv.y;
				tape.nodes_[id].value[2] = uv.z;
				tri_uv[i][k] = id;
			}
		}
	}

	// Initial plane quadrics and per-vertex QEM accumulation.  Called once,
	// immediately after update_mesh(0), matching the original order.
	void init_quadrics ()
	{
		for (std::size_t i = 0; i < triangles.size (); ++i)
		{
			const Triangle & t = triangles[i];
			double p[3][3];
			for (int k = 0; k < 3; ++k)
			{
				const vec3f & q = vertices[t.v[k]].p;
				p[k][0] = q.x; p[k][1] = q.y; p[k][2] = q.z;
			}
			double u[3] = { p[1][0]-p[0][0], p[1][1]-p[0][1], p[1][2]-p[0][2] };
			double w[3] = { p[2][0]-p[0][0], p[2][1]-p[0][1], p[2][2]-p[0][2] };
			double n[3] = { u[1]*w[2]-u[2]*w[1], u[2]*w[0]-u[0]*w[2], u[0]*w[1]-u[1]*w[0] };
			double len = std::sqrt (n[0]*n[0] + n[1]*n[1] + n[2]*n[2]);
			if (!(len > 0.0) || !std::isfinite (len))
				throw std::runtime_error ("simplify trace: degenerate input triangle");
			double inv = 1.0/len;
			double nx = n[0]*inv, ny = n[1]*inv, nz = n[2]*inv;
			double d = -(nx*p[0][0] + ny*p[0][1] + nz*p[0][2]);
			if (!std::isfinite (d))
				throw std::runtime_error ("simplify trace: non-finite plane");

			int parents[3] = { vert_pos[t.v[0]], vert_pos[t.v[1]], vert_pos[t.v[2]] };
			int pid = add (Trace::TRACE_PLANE, QN, 0, (int)i, parents, 3);
			Trace::TraceNode & pn = tape.nodes_[pid];
			pn.value[0] = nx*nx; pn.value[1] = nx*ny; pn.value[2] = nx*nz; pn.value[3] = nx*d;
			pn.value[4] = ny*ny; pn.value[5] = ny*nz; pn.value[6] = ny*d;
			pn.value[7] = nz*nz; pn.value[8] = nz*d;
			pn.value[9] = d*d;

			for (int k = 0; k < 3; ++k)
			{
				int vtx = t.v[k];
				int in[2] = { vert_q[vtx], pid };
				int qid = add (Trace::TRACE_ADDQ, QN, 0, 0, in, 2);
				for (int c = 0; c < QN; ++c)
					tape.nodes_[qid].value[c] = tape.nodes_[in[0]].value[c] + tape.nodes_[in[1]].value[c];
				vert_q[vtx] = qid;
			}
		}
	}

	// TRACE_POS node for calculate_error(i0, i1); qsum_out receives the
	// TRACE_ADDQ id that also serves as the committed quadric.
	int add_pos (int i0, int i1, const vec3f & p_forward, int & qsum_out)
	{
		double q[QN];
		int qin[2] = { vert_q[i0], vert_q[i1] };
		int qsum = add (Trace::TRACE_ADDQ, QN, 0, 0, qin, 2);
		qsum_out = qsum;
		for (int k = 0; k < QN; ++k)
		{
			q[k] = tape.nodes_[qin[0]].value[k] + tape.nodes_[qin[1]].value[k];
			tape.nodes_[qsum].value[k] = q[k];
		}

		bool border = vertices[i0].border & vertices[i1].border;
		// The branch test is taken from the public quadric exactly as the
		// forward calculate_error() does, so the chosen branch is bit-identical.
		SymetricMatrix qm = vertices[i0].q + vertices[i1].q;
		double det = qm.det(0, 1, 2, 1, 4, 5, 2, 5, 7);
		if (det != 0 && !border)
		{
			// Use the primal position the forward pass just computed, so the
			// recorded value is bit-identical to the one committed to the mesh.
			double p[3] = { p_forward.x, p_forward.y, p_forward.z };
			if (!std::isfinite (p[0]) || !std::isfinite (p[1]) || !std::isfinite (p[2]))
				throw std::runtime_error ("simplify trace: non-finite collapse position");
			int in[1] = { qsum };
			int id = add (Trace::TRACE_POS, 3, 0, 0, in, 1); // aux 0: solve
			tape.nodes_[id].value[0] = p[0];
			tape.nodes_[id].value[1] = p[1];
			tape.nodes_[id].value[2] = p[2];
			return id;
		}

		// Singular / border case: replicate the forward candidate comparison on
		// the same public quadric and force-max idiom, so the chosen endpoint or
		// midpoint matches.
		const vec3f & r1 = vertices[i0].p;
		const vec3f & r2 = vertices[i1].p;
		double v1[3] = { r1.x, r1.y, r1.z };
		double v2[3] = { r2.x, r2.y, r2.z };
		double v3[3] = { (v1[0]+v2[0])/2, (v1[1]+v2[1])/2, (v1[2]+v2[2])/2 };
		double error1 = vertex_error (qm, v1[0], v1[1], v1[2]);
		double error2 = vertex_error (qm, v2[0], v2[1], v2[2]);
		double error3 = vertex_error (qm, v3[0], v3[1], v3[2]);
		double error = std::fmin (error1, std::fmin (error2, error3));
		int branch = 1; // endpoint i0
		if (error1 == error) branch = 1;
		if (error2 == error) branch = 2;
		if (error3 == error) branch = 3;
		int in[2] = { vert_pos[i0], vert_pos[i1] };
		int id = add (Trace::TRACE_POS, 3, branch, 0, in, 2);
		tape.nodes_[id].value[0] = p_forward.x;
		tape.nodes_[id].value[1] = p_forward.y;
		tape.nodes_[id].value[2] = p_forward.z;
		return id;
	}

	// Commit: v0.p = p (position node), v0.q = qsum; mirror the graph.
	void commit (int i0, int pnode, int qsum)
	{
		vert_pos[i0] = pnode;
		vert_q[i0] = qsum;
	}

	// update_uvs() for vertex v with collapse position `pnode`, before the
	// position is committed.
	void add_update_uvs (int pnode, const Vertex & v, const std::vector<int> & deleted)
	{
		for (int k = 0; k < v.tcount; ++k)
		{
			const Ref & r = refs[v.tstart + k];
			Triangle & t = triangles[r.tid];
			if (t.deleted) continue;
			if (deleted[k]) continue;

			int corner[3] = { t.v[0], t.v[1], t.v[2] };
			double p1[3], p2[3], p3[3], pp[3];
			pos_of_node (tape.nodes_[vert_pos[corner[0]]], p1);
			pos_of_node (tape.nodes_[vert_pos[corner[1]]], p2);
			pos_of_node (tape.nodes_[vert_pos[corner[2]]], p3);
			pos_of_node (tape.nodes_[pnode], pp);

			double a[3] = { p1[0],p1[1],p1[2] };
			double b[3] = { p2[0],p2[1],p2[2] };
			double c[3] = { p3[0],p3[1],p3[2] };
			double e0[3] = { b[0]-a[0], b[1]-a[1], b[2]-a[2] };
			double e1[3] = { c[0]-a[0], c[1]-a[1], c[2]-a[2] };
			double e2[3] = { pp[0]-a[0], pp[1]-a[1], pp[2]-a[2] };
			double d00 = e0[0]*e0[0]+e0[1]*e0[1]+e0[2]*e0[2];
			double d01 = e0[0]*e1[0]+e0[1]*e1[1]+e0[2]*e1[2];
			double d11 = e1[0]*e1[0]+e1[1]*e1[1]+e1[2]*e1[2];
			double d20 = e2[0]*e0[0]+e2[1]*e0[1]+e2[2]*e0[2];
			double d21 = e2[0]*e1[0]+e2[1]*e1[1]+e2[2]*e1[2];
			double denom = d00*d11-d01*d01;
			if (!(denom != 0.0) || !std::isfinite (denom))
				throw std::runtime_error ("simplify trace: non-finite barycentric system");
			double wv = (d11*d20 - d01*d21)/denom;
			double ww = (d00*d21 - d01*d20)/denom;
			double wu = 1.0 - wv - ww;
			if (!std::isfinite (wu) || !std::isfinite (wv) || !std::isfinite (ww))
				throw std::runtime_error ("simplify trace: non-finite barycentric weight");

			int in[7] = { pnode,
			              vert_pos[corner[0]], vert_pos[corner[1]], vert_pos[corner[2]],
			              tri_uv[r.tid][0], tri_uv[r.tid][1], tri_uv[r.tid][2] };
			int id = add (Trace::TRACE_UV, 3, r.tvertex, r.tid, in, 7);
			Trace::TraceNode & n = tape.nodes_[id];
			for (int cidx = 0; cidx < 3; ++cidx)
			{
				double u0 = tape.nodes_[tri_uv[r.tid][0]].value[cidx];
				double u1 = tape.nodes_[tri_uv[r.tid][1]].value[cidx];
				double u2 = tape.nodes_[tri_uv[r.tid][2]].value[cidx];
				n.value[cidx] = u0*wu + u1*wv + u2*ww;
				if (!std::isfinite (n.value[cidx]))
					throw std::runtime_error ("simplify trace: non-finite uv");
			}
			n.value[3] = wu; n.value[4] = wv; n.value[5] = ww;
			tri_uv[r.tid][r.tvertex] = id;
		}
	}

	// Mirror update_mesh()'s triangle compaction (iteration > 0).
	void compact_triangles_before_update ()
	{
		int dst = 0;
		for (std::size_t i = 0; i < triangles.size (); ++i)
			if (!triangles[i].deleted)
			{
				if (dst != (int)i)
					tri_uv[dst] = tri_uv[i];
				++dst;
			}
		tri_uv.resize (dst);
	}

	// Prepare the final compaction mapping from the pre-compact_mesh state.
	void prepare_final (std::vector<int> & old_to_new)
	{
		compact_triangles_before_update ();
		std::vector<int> mark (vertices.size (), 0);
		for (std::size_t i = 0; i < triangles.size (); ++i)
			if (!triangles[i].deleted)
				for (int k = 0; k < 3; ++k)
					mark[triangles[i].v[k]] = 1;
		old_to_new.assign (vertices.size (), -1);
		int dst = 0;
		for (std::size_t i = 0; i < vertices.size (); ++i)
			if (mark[i]) old_to_new[i] = dst++;
	}

	void finish (const std::vector<int> & old_to_new)
	{
		int n = 0;
		for (std::size_t i = 0; i < old_to_new.size (); ++i)
			if (old_to_new[i] >= 0) ++n;
		std::vector<int> np (n, -1), nq (n, -1);
		for (std::size_t i = 0; i < old_to_new.size (); ++i)
			if (old_to_new[i] >= 0)
			{
				np[old_to_new[i]] = vert_pos[i];
				nq[old_to_new[i]] = vert_q[i];
			}
		tape.out_vertex_.swap (np);
		tape.out_uv_.swap (tri_uv);
	}
};

namespace
{

// ------------------------------------------------------------- the recording
// Run the original loop, mirroring its continuous work into `work`.  The
// public mesh is restored if anything fails so a failed call has no effect.
void run_simplify (int target_count, double agressiveness, bool verbose,
                   GradientTape & work)
{
	GradientTape * const tape = &work;
	TraceRecorder rec (*tape);
	rec.snapshot ();

	loopi(0,triangles.size())
	{
		triangles[i].deleted=0;
	}

	int deleted_triangles=0;
	std::vector<int> deleted0,deleted1;
	int triangle_count=triangles.size();
	for (int iteration = 0; iteration < 100; iteration ++)
	{
		if(triangle_count-deleted_triangles<=target_count)break;

		if(iteration%5==0)
		{
			if(iteration>0) rec.compact_triangles_before_update ();
			update_mesh(iteration);
			if(iteration==0) rec.init_quadrics ();
		}

		loopi(0,triangles.size()) triangles[i].dirty=0;

		double threshold = 0.000000001*pow(double(iteration+3),agressiveness);

		if ((verbose) && (iteration%5==0)) {
			printf("iteration %d - triangles %d threshold %g\n",iteration,triangle_count-deleted_triangles, threshold);
		}

		loopi(0,triangles.size())
		{
			Triangle &t=triangles[i];
			if(t.err[3]>threshold) continue;
			if(t.deleted) continue;
			if(t.dirty) continue;

			loopj(0,3)if(t.err[j]<threshold)
			{
				int i0=t.v[ j     ]; Vertex &v0 = vertices[i0];
				int i1=t.v[(j+1)%3]; Vertex &v1 = vertices[i1];
				if(v0.border != v1.border)  continue;

				vec3f p;
				calculate_error(i0,i1,p);
				int qsum = -1;
				int pnode = rec.add_pos (i0, i1, p, qsum);

				deleted0.resize(v0.tcount);
				deleted1.resize(v1.tcount);
				if( flipped(p,i0,i1,v0,v1,deleted0) ) continue;
				if( flipped(p,i1,i0,v1,v0,deleted1) ) continue;

				if ( (t.attr & TEXCOORD) == TEXCOORD  )
				{
					update_uvs(i0,v0,p,deleted0);
					update_uvs(i0,v1,p,deleted1);
					rec.add_update_uvs (pnode, v0, deleted0);
					rec.add_update_uvs (pnode, v1, deleted1);
				}

				v0.p=p;
				v0.q=v1.q+v0.q;
				rec.commit (i0, pnode, qsum);
				int tstart=refs.size();

				update_triangles(i0,v0,deleted0,deleted_triangles);
				update_triangles(i0,v1,deleted1,deleted_triangles);

				int tcount=refs.size()-tstart;

				if(tcount<=v0.tcount)
				{
					if(tcount)memcpy(&refs[v0.tstart],&refs[tstart],tcount*sizeof(Ref));
				}
				else
					v0.tstart=tstart;

				v0.tcount=tcount;
				break;
			}
			if(triangle_count-deleted_triangles<=target_count)break;
		}
	}

	std::vector<int> old_to_new;
	rec.prepare_final (old_to_new);
	compact_mesh();
	rec.finish (old_to_new);
}

void run_simplify_lossless (bool verbose, GradientTape & work)
{
	GradientTape * const tape = &work;
	TraceRecorder rec (*tape);
	rec.snapshot ();

	loopi(0,triangles.size()) triangles[i].deleted=0;

	int deleted_triangles=0;
	std::vector<int> deleted0,deleted1;
	for (int iteration = 0; iteration < 9999; iteration ++)
	{
		if(iteration>0) rec.compact_triangles_before_update ();
		update_mesh(iteration);
		if(iteration==0) rec.init_quadrics ();
		loopi(0,triangles.size()) triangles[i].dirty=0;

		double threshold = DBL_EPSILON;
		if (verbose) {
			printf("lossless iteration %d\n", iteration);
		}

		loopi(0,triangles.size())
		{
			Triangle &t=triangles[i];
			if(t.err[3]>threshold) continue;
			if(t.deleted) continue;
			if(t.dirty) continue;

			loopj(0,3)if(t.err[j]<threshold)
			{
				int i0=t.v[ j     ]; Vertex &v0 = vertices[i0];
				int i1=t.v[(j+1)%3]; Vertex &v1 = vertices[i1];
				if(v0.border != v1.border)  continue;

				vec3f p;
				calculate_error(i0,i1,p);
				int qsum = -1;
				int pnode = rec.add_pos (i0, i1, p, qsum);

				deleted0.resize(v0.tcount);
				deleted1.resize(v1.tcount);
				if( flipped(p,i0,i1,v0,v1,deleted0) ) continue;
				if( flipped(p,i1,i0,v1,v0,deleted1) ) continue;

				if ( (t.attr & TEXCOORD) == TEXCOORD )
				{
					update_uvs(i0,v0,p,deleted0);
					update_uvs(i0,v1,p,deleted1);
					rec.add_update_uvs (pnode, v0, deleted0);
					rec.add_update_uvs (pnode, v1, deleted1);
				}

				v0.p=p;
				v0.q=v1.q+v0.q;
				rec.commit (i0, pnode, qsum);
				int tstart=refs.size();

				update_triangles(i0,v0,deleted0,deleted_triangles);
				update_triangles(i0,v1,deleted1,deleted_triangles);

				int tcount=refs.size()-tstart;

				if(tcount<=v0.tcount)
				{
					if(tcount)memcpy(&refs[v0.tstart],&refs[tstart],tcount*sizeof(Ref));
				}
				else
					v0.tstart=tstart;

				v0.tcount=tcount;
				break;
			}
		}
		if(deleted_triangles<=0)break;
		deleted_triangles=0;
	}

	std::vector<int> old_to_new;
	rec.prepare_final (old_to_new);
	compact_mesh();
	rec.finish (old_to_new);
}

// Run a recorded pass into a scratch tape, restoring the public mesh if it
// fails, and only then publish the result.  An existing tape's contents are
// never touched by a failed pass.
template <typename Fn>
void run_recorded (GradientTape * tape, Fn fn)
{
	GradientTape work;
	std::vector<Vertex> saved_v (vertices);
	std::vector<Triangle> saved_t (triangles);
	std::vector<Ref> saved_r (refs);
	try
	{
		fn (work);
	}
	catch (...)
	{
		vertices.swap (saved_v);
		triangles.swap (saved_t);
		refs.swap (saved_r);
		throw;
	}
	TracePublisher::publish (*tape, work);
}

struct TraceInstaller
{
	TraceInstaller ()
	{
		Trace::simplify_runner () = &record_simplify_mesh;
		Trace::lossless_runner () = &record_simplify_mesh_lossless;
	}
};

TraceInstaller trace_installer;

} // namespace

// --------------------------------------------------------------- public API
void record_simplify_mesh (int target_count, double agressiveness,
                           bool verbose, GradientTape * tape)
{
	if (!tape) return;
	struct Fn
	{
		int tc; double ag; bool vb;
		void operator () (GradientTape & w) const { run_simplify (tc, ag, vb, w); }
	};
	Fn fn = { target_count, agressiveness, verbose };
	run_recorded (tape, fn);
}

void record_simplify_mesh_lossless (bool verbose, GradientTape * tape)
{
	if (!tape) return;
	struct Fn
	{
		bool vb;
		void operator () (GradientTape & w) const { run_simplify_lossless (vb, w); }
	};
	Fn fn = { verbose };
	run_recorded (tape, fn);
}

GradientTape::GradientTape ()
: nodes_ (), out_vertex_ (), out_uv_ (), input_vertex_count_ (0),
  input_triangle_count_ (0)
{
}

GradientTape::~GradientTape ()
{
}

void GradientTape::reset ()
{
	std::vector<Trace::TraceNode> ().swap (nodes_);
	std::vector<int> ().swap (out_vertex_);
	std::vector<std::array<int, 3> > ().swap (out_uv_);
	input_vertex_count_ = 0;
	input_triangle_count_ = 0;
}

void GradientTape::swap_data (GradientTape & other)
{
	nodes_.swap (other.nodes_);
	out_vertex_.swap (other.out_vertex_);
	out_uv_.swap (other.out_uv_);
	std::swap (input_vertex_count_, other.input_vertex_count_);
	std::swap (input_triangle_count_, other.input_triangle_count_);
}

InputGradient GradientTape::pullback (
	const std::vector<std::array<double, 3> > & position_cotangents,
	const std::vector<std::array<std::array<double, 3>, 3> > & uv_cotangents) const
{
	if (position_cotangents.size () != out_vertex_.size ())
		throw std::invalid_argument ("simplify trace: position cotangent length mismatch");
	if (uv_cotangents.size () != out_uv_.size ())
		throw std::invalid_argument ("simplify trace: uv cotangent length mismatch");

	InputGradient result;
	result.positions.assign (input_vertex_count_, std::array<double, 3> ());
	for (std::size_t i = 0; i < result.positions.size (); ++i)
		result.positions[i][0] = result.positions[i][1] = result.positions[i][2] = 0.0;
	result.uvs.assign (input_triangle_count_, std::array<std::array<double, 3>, 3> ());
	for (std::size_t i = 0; i < result.uvs.size (); ++i)
		for (int j = 0; j < 3; ++j)
			result.uvs[i][j][0] = result.uvs[i][j][1] = result.uvs[i][j][2] = 0.0;

	for (std::size_t i = 0; i < position_cotangents.size (); ++i)
		for (int k = 0; k < 3; ++k)
			if (!std::isfinite (position_cotangents[i][k]))
				throw std::invalid_argument ("simplify trace: non-finite position cotangent");
	for (std::size_t i = 0; i < uv_cotangents.size (); ++i)
		for (int j = 0; j < 3; ++j)
			for (int k = 0; k < 3; ++k)
				if (!std::isfinite (uv_cotangents[i][j][k]))
					throw std::invalid_argument ("simplify trace: non-finite uv cotangent");

	if (nodes_.empty ()) return result;

	const int n = (int)nodes_.size ();
	Adj adj (n);
	for (int i = 0; i < n; ++i) adj[i].fill (0.0);

	for (std::size_t i = 0; i < out_vertex_.size (); ++i)
	{
		double g[3] = { position_cotangents[i][0], position_cotangents[i][1],
		                position_cotangents[i][2] };
		accumulate (adj, out_vertex_[i], g, 3);
	}
	for (std::size_t i = 0; i < out_uv_.size (); ++i)
		for (int j = 0; j < 3; ++j)
		{
			double g[3] = { uv_cotangents[i][j][0], uv_cotangents[i][j][1],
			                uv_cotangents[i][j][2] };
			accumulate (adj, out_uv_[i][j], g, 3);
		}

	for (int id = n - 1; id >= 0; --id)
	{
		const Trace::TraceNode & node = nodes_[id];
		const double * co = adj[id].data ();
		switch (node.op)
		{
		case Trace::TRACE_VERTEX_INIT:
			for (int k = 0; k < 3; ++k)
				result.positions[node.idx][k] += co[k];
			break;
		case Trace::TRACE_QINIT:
			break;
		case Trace::TRACE_PLANE:
			plane_pullback (nodes_, id, co, adj);
			break;
		case Trace::TRACE_ADDQ:
			accumulate (adj, node.in[0], co, QN);
			accumulate (adj, node.in[1], co, QN);
			break;
		case Trace::TRACE_POS:
			pos_pullback (nodes_, id, co, adj);
			break;
		case Trace::TRACE_UV_INIT:
			for (int k = 0; k < 3; ++k)
				result.uvs[node.idx][node.aux][k] += co[k];
			break;
		case Trace::TRACE_UV:
			uv_pullback (nodes_, id, co, adj);
			break;
		default:
			break;
		}
	}
	return result;
}

} // namespace Simplify
