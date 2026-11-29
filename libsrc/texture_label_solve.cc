/*
TextureLabelPlan alpha-expansion solver.

Each sweep visits labels 0..K-1 in order.  For a label alpha the binary
problem "keep current label or switch to alpha" is reduced to an s-t min-cut
with the classic Kolmogorov/Zabih construction and solved exactly by Dinic's
algorithm on doubles.  Candidate labelings are rescored with the original
energy before they are accepted.

Uses only the C++11 standard library.
*/

#include "TextureLabelPlan.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace trimesh {

namespace {

const double kFlowEps = 1e-12;

struct FlowArc {
	int to;
	int rev;
	double cap;
	FlowArc(int t, int r, double c) : to(t), rev(r), cap(c) {}
};

class Dinic {
public:
	explicit Dinic(size_t n) : g_(n), level_(n), iter_(n) {}

	void addDirected(int u, int v, double cap)
	{
		if (cap <= 0.0)
			return;
		g_[(size_t) u].push_back(FlowArc(v, (int) g_[(size_t) v].size(),
		                                  cap));
		g_[(size_t) v].push_back(FlowArc(u, (int) g_[(size_t) u].size() - 1,
		                                  0.0));
	}

	double maxflow(int s, int t)
	{
		double flow = 0.0;
		while (bfs(s, t)) {
			std::fill(iter_.begin(), iter_.end(), 0);
			for (;;) {
				double f = dfs(s, t, std::numeric_limits<double>::infinity());
				if (f <= kFlowEps)
					break;
				flow += f;
			}
		}
		return flow;
	}

	// Nodes reachable from the source in the residual graph.
	std::vector<char> sourceSide(int s) const
	{
		std::vector<char> seen(g_.size(), 0);
		std::vector<int> stack;
		seen[(size_t) s] = 1;
		stack.push_back(s);
		while (!stack.empty()) {
			int v = stack.back();
			stack.pop_back();
			const std::vector<FlowArc> &arcs = g_[(size_t) v];
			for (size_t i = 0; i < arcs.size(); i++) {
				if (arcs[i].cap > kFlowEps && !seen[(size_t) arcs[i].to]) {
					seen[(size_t) arcs[i].to] = 1;
					stack.push_back(arcs[i].to);
				}
			}
		}
		return seen;
	}

private:
	bool bfs(int s, int t)
	{
		std::fill(level_.begin(), level_.end(), -1);
		std::vector<int> queue;
		queue.reserve(g_.size());
		level_[(size_t) s] = 0;
		queue.push_back(s);
		for (size_t qi = 0; qi < queue.size(); qi++) {
			int v = queue[qi];
			const std::vector<FlowArc> &arcs = g_[(size_t) v];
			for (size_t i = 0; i < arcs.size(); i++) {
				const FlowArc &a = arcs[i];
				if (a.cap > kFlowEps && level_[(size_t) a.to] < 0) {
					level_[(size_t) a.to] = level_[(size_t) v] + 1;
					queue.push_back(a.to);
				}
			}
		}
		return level_[(size_t) t] >= 0;
	}

	double dfs(int v, int t, double limit)
	{
		if (v == t)
			return limit;
		std::vector<FlowArc> &arcs = g_[(size_t) v];
		for (int &i = iter_[(size_t) v]; i < (int) arcs.size(); i++) {
			FlowArc &a = arcs[(size_t) i];
			if (a.cap <= kFlowEps ||
			    level_[(size_t) a.to] != level_[(size_t) v] + 1)
				continue;
			double f = dfs(a.to, t, std::min(limit, a.cap));
			if (f > kFlowEps) {
				a.cap -= f;
				g_[(size_t) a.to][(size_t) a.rev].cap += f;
				return f;
			}
		}
		return 0.0;
	}

	std::vector<std::vector<FlowArc> > g_;
	std::vector<int> level_;
	std::vector<int> iter_;
};

inline double labelDistance(const std::vector<std::array<double, 3> > &pal,
                            size_t a, size_t b)
{
	if (a == b)
		return 0.0;
	double d = 0.0;
	for (size_t c = 0; c < 3; c++)
		d += std::abs(pal[a][c] - pal[b][c]);
	return d + 0.01;
}

} // namespace

TextureLabelResult TextureLabelPlan::solve(const std::vector<double> &unary,
                                           const std::vector<unsigned> &initial,
                                           size_t max_sweeps) const
{
	const size_t N = nodes_.size();
	const size_t K = palette_.size();
	const std::vector<TextureEdge> &edges = edges_;

	if (max_sweeps < 1 || max_sweeps > 128)
		throw std::invalid_argument(
			"TextureLabelPlan::solve: max_sweeps must lie in 1..128");
	if (unary.size() != N * K)
		throw std::invalid_argument(
			"TextureLabelPlan::solve: unary cost must hold N*K entries");
	for (size_t i = 0; i < unary.size(); i++) {
		if (!std::isfinite(unary[i]) || unary[i] < 0.0)
			throw std::invalid_argument(
				"TextureLabelPlan::solve: unary costs must be finite and "
				"non-negative");
	}
	if (initial.size() != N)
		throw std::invalid_argument(
			"TextureLabelPlan::solve: initial labeling must hold N entries");
	for (size_t i = 0; i < N; i++) {
		if ((size_t) initial[i] >= K)
			throw std::invalid_argument(
				"TextureLabelPlan::solve: initial label out of range");
	}

	// Pairwise distance table for the fixed palette.
	std::vector<std::vector<double> > D(K, std::vector<double>(K, 0.0));
	for (size_t a = 0; a < K; a++)
		for (size_t b = 0; b < K; b++)
			D[a][b] = labelDistance(palette_, a, b);

	// Energy of any labeling, evaluated from the original terms.
	std::vector<unsigned> labels(initial);
	struct EnergyFn {
		const std::vector<double> &unary;
		const std::vector<TextureEdge> &edges;
		const std::vector<std::vector<double> > &D;
		size_t K;
		double operator()(const std::vector<unsigned> &lab) const
		{
			double e = 0.0;
			for (size_t p = 0; p < lab.size(); p++)
				e += unary[p * K + lab[p]];
			for (size_t i = 0; i < edges.size(); i++)
				e += edges[i].weight *
				     D[lab[edges[i].a]][lab[edges[i].b]];
			return e;
		}
	};
	EnergyFn energy = { unary, edges, D, K };

	TextureLabelResult result;
	double E = energy(labels);
	result.energy_trace.push_back(E);

	// Solve one alpha-expansion with a real max-flow computation and return
	// the candidate labeling together with its exact (rescored) energy.
	struct Ctx {
		const std::vector<unsigned> &cur;
		const std::vector<double> &unary;
		const std::vector<TextureEdge> &edges;
		const std::vector<std::vector<double> > &D;
		const EnergyFn &energy;
		size_t n;
		size_t K;
		double run(unsigned alpha, std::vector<unsigned> &cand) const
		{
			// Node p sits on the source side when it switches to alpha.
			// Unary cost as a function of that bit: u0 + (u1-u0) x, plus
			// the unary offsets produced by expanding each pairwise term
			// (see below).  The constant part is irrelevant for the argmin
			// but keeps the network consistent.
			std::vector<double> coef(n, 0.0);
			for (size_t p = 0; p < n; p++)
				coef[p] = unary[p * K + alpha] - unary[p * K + cur[p]];

			// Pairwise term V(x_p,x_q), x=1 meaning "switch to alpha":
			//   V(0,0)=A=d(cur_p,cur_q), V(1,0)=B=d(alpha,cur_q),
			//   V(0,1)=C=d(cur_p,alpha), V(1,1)=0.
			// Since d is a metric, B+C-A >= 0 and the term is submodular.
			// Exact representation with one directed arc q->p (capacity
			// B+C-A, cut exactly when x_q=1 and x_p=0):
			//   V = A + (B-A) x_p - B x_q + (B+C-A) x_q (1-x_p).
			const int S = (int) n, T = (int) n + 1;
			Dinic din(n + 2);
			for (size_t i = 0; i < edges.size(); i++) {
				size_t p = edges[i].a, q = edges[i].b;
				double w = edges[i].weight;
				double A = D[cur[p]][cur[q]];
				double B = D[alpha][cur[q]];
				double C = D[cur[p]][alpha];
				coef[p] += w * (B - A);
				coef[q] += w * (-B);
				din.addDirected((int) q, (int) p, w * (B + C - A));
			}
			for (size_t p = 0; p < n; p++) {
				if (coef[p] >= 0.0)
					din.addDirected((int) p, T, coef[p]);
				else
					din.addDirected(S, (int) p, -coef[p]);
			}
			din.maxflow(S, T);
			std::vector<char> side = din.sourceSide(S);
			cand.resize(n);
			for (size_t p = 0; p < n; p++)
				cand[p] = side[p] ? alpha : cur[p];
			return energy(cand);
		}
	};
	Ctx ctx = { labels, unary, edges, D, energy, N, K };

	std::vector<unsigned> candidate;
	bool converged = false;

	for (size_t sweep = 0; sweep < max_sweeps && !converged; sweep++) {
		bool accepted_any = false;
		for (unsigned alpha = 0; alpha < (unsigned) K; alpha++) {
			double e_cand = ctx.run(alpha, candidate);
			double eps = 1e-10 * std::max(1.0, E);
			if (E - e_cand > eps) {
				labels.swap(candidate);
				E = energy(labels);
				result.energy_trace.push_back(E);
				accepted_any = true;
			}
		}
		if (!accepted_any)
			converged = true;
	}

	// Independent verification: every alpha-expansion from the final
	// labeling must be no better than the final labeling beyond tolerance.
	double max_decrease = 0.0;
	for (unsigned alpha = 0; alpha < (unsigned) K; alpha++) {
		double e_cand = ctx.run(alpha, candidate);
		double dec = E - e_cand;
		if (dec > max_decrease)
			max_decrease = dec;
	}

	result.labels = labels;
	result.converged = converged;
	result.max_expansion_decrease = max_decrease;
	result.colors.resize(N);
	for (size_t p = 0; p < N; p++) {
		unsigned lb = labels[p];
		for (size_t c = 0; c < 3; c++)
			result.colors[p][c] = palette_[lb][c];
	}
	return result;
}

} // namespace trimesh
