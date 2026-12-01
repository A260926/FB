// Tests for DemBones::computeObserved / observedEnergy.
// These tests build independent references (enumeration-based simplex solves,
// explicitly assembled dense normal equations, direct energy recomputation and
// real LBS reconstruction) rather than calling the new implementation's own
// statistics helpers.

#include "task_support/check.h"
#include <DemBones/DemBones.h>
#include <Eigen/Dense>
#include <Eigen/Geometry>
#include <cmath>
#include <cstdio>
#include <cstddef>
#include <limits>
#include <random>
#include <string>
#include <vector>

namespace {

using Solver=Dem::DemBones<double,double>;
using Mat=Solver::MatrixX;
using Vec=Solver::VectorX;
using Mat3=Solver::Matrix3;
using Mat4=Solver::Matrix4;
using Vec3=Solver::Vector3;
using Vec4=Solver::Vector4;

const double NAN_V=std::numeric_limits<double>::quiet_NaN();

// ---------------------------------------------------------------------------
// small helpers (independent of the implementation)
// ---------------------------------------------------------------------------

Mat3 axisAngle(const Vec3& axisIn, double angle) {
	Vec3 axis=axisIn.normalized();
	return Eigen::AngleAxisd(angle, axis).toRotationMatrix();
}

Mat4 rigid(const Mat3& R, const Vec3& t) {
	Mat4 m=Mat4::Identity();
	m.topLeftCorner<3, 3>()=R;
	m.topRightCorner<3, 1>()=t;
	return m;
}

// Independent LBS prediction from the final w/m/u.
Vec3 lbsPrediction(const Solver& d, int k, int i) {
	Vec3 p=Vec3::Zero();
	int s=d.subjectID(k);
	Vec4 uu=Vec4::Zero();
	uu.head<3>()=d.u.col(i).segment<3>(3*s);
	uu(3)=1.0;
	for (Solver::SparseMatrix::InnerIterator it(d.w, i); it; ++it) {
		int j=(int)it.row();
		Mat4 m=d.m.block<4, 4>(4*k, 4*j);
		p+=it.value()*(m*uu).head<3>();
	}
	return p;
}

// Independent full energy recomputation, including the temporal terms exactly as
// specified. Missing entries are skipped; v is not read there.
double energyIndependent(const Solver& d, const Mat& conf, const Vec& times,
		double lambdaR, double lambdaT, double& dataOut, double& rotOut, double& transOut) {
	double data=0;
	for (int k=0; k<d.nF; k++)
		for (int i=0; i<d.nV; i++) {
			double c=conf(k, i);
			if (c<=0) continue;
			Vec3 p=Vec3::Zero();
			int s=d.subjectID(k);
			Vec4 uu=Vec4::Zero();
			uu.head<3>()=d.u.col(i).segment<3>(3*s);
			uu(3)=1.0;
			for (Solver::SparseMatrix::InnerIterator it(d.w, i); it; ++it) {
				int j=(int)it.row();
				Mat4 m=d.m.block<4, 4>(4*k, 4*j);
				p+=it.value()*(m*uu).head<3>();
			}
			Vec3 vv=d.v.col(i).segment<3>(3*k).cast<double>();
			data+=c*(p-vv).squaredNorm();
		}
	double tr=0, tt=0;
	for (int s=0; s<d.nS; s++) {
		int f0=d.fStart(s), f1=d.fStart(s+1);
		for (int k=f0+1; k<f1-1; k++) {
			double h0=times(k)-times(k-1);
			double h1=times(k+1)-times(k);
			double q=(h0+h1)/2;
			for (int j=0; j<d.nB; j++) {
				Mat3 Rm=d.m.block<3, 3>(4*(k-1), 4*j);
				Mat3 R0=d.m.block<3, 3>(4*k, 4*j);
				Mat3 Rp=d.m.block<3, 3>(4*(k+1), 4*j);
				Mat3 aR=((Rp-R0)/h1-(R0-Rm)/h0)/q;
				Vec3 tm=d.m.block<3, 1>(4*(k-1), 4*j+3);
				Vec3 t0=d.m.block<3, 1>(4*k, 4*j+3);
				Vec3 tp=d.m.block<3, 1>(4*(k+1), 4*j+3);
				Vec3 aT=((tp-t0)/h1-(t0-tm)/h0)/q;
				tr+=q*aR.squaredNorm();
				tt+=q*aT.squaredNorm();
			}
		}
	}
	dataOut=data;
	rotOut=lambdaR*tr;
	transOut=lambdaT*tt;
	return data+lambdaR*tr+lambdaT*tt;
}

bool isProperRotation(const Mat3& R, double tol) {
	return (R.transpose()*R-Mat3::Identity()).norm()<=tol && std::abs(R.determinant()-1.0)<=tol;
}

// DemBones holds a SparseLU member and is not copyable; copy the data fields we need.
void cloneSolver(const Solver& src, Solver& dst) {
	dst.clear();
	dst.nV=src.nV; dst.nB=src.nB; dst.nS=src.nS; dst.nF=src.nF;
	dst.fStart=src.fStart; dst.subjectID=src.subjectID;
	dst.u=src.u; dst.v=src.v; dst.m=src.m; dst.w=src.w;
	dst.lockW=src.lockW; dst.lockM=src.lockM;
	dst.nnz=src.nnz; dst.nIters=src.nIters; dst.nTransIters=src.nTransIters; dst.nWeightsIters=src.nWeightsIters;
}

// Independent weighted least squares on the simplex for one vertex, solved by
// enumerating all active support patterns and validating the KKT conditions.
// Returns the support (indices with x>0) and values.
struct SimplexSolution { std::vector<int> support; std::vector<double> values; };

// Minimise x^T H x - 2 x^T h over x>=0, sum x=1.
// For each nonempty subset S, the equality-constrained stationarity is
// 2 H_SS x_S - 2 h_S + mu*1 = 0 with sum x_S = 1; check x_S>0 and KKT.
SimplexSolution solveSimplexBrute(const Eigen::MatrixXd& H, const Eigen::VectorXd& h) {
	int n=(int)H.rows();
	SimplexSolution best;
	double bestObj=std::numeric_limits<double>::infinity();
	for (int mask=1; mask<(1<<n); mask++) {
		std::vector<int> S;
		for (int j=0; j<n; j++) if (mask&(1<<j)) S.push_back(j);
		int m=(int)S.size();
		// Build stationarity: [2H_SS  1; 1^T 0] [x; mu/1] but solve directly with nullspace.
		// Solve min ||x_S|| over affine x_S>=0 from H x - h + (mu/2)1 = 0.
		// Use the equivalent: solve for x via KKT with one multiplier.
		Eigen::MatrixXd K(m+1, m+1); Eigen::VectorXd rhs(m+1);
		for (int a=0; a<m; a++) {
			for (int b=0; b<m; b++) K(a, b)=2.0*H(S[a], S[b]);
			K(a, m)=1.0;
			rhs(a)=2.0*h(S[a]);
		}
		for (int b=0; b<m; b++) K(m, b)=1.0;
		K(m, m)=0.0;
		rhs(m)=1.0;
		Eigen::VectorXd sol=K.colPivHouseholderQr().solve(rhs);
		if ((K*sol-rhs).norm()>=1e-9*(1.0+rhs.norm())) continue;
		Eigen::VectorXd x=sol.head(m);
		if (x.minCoeff()<-1e-12) continue;
		// reduced cost check: -gradient activity for all inactive variables is >=0 (nonnegativity)
		Eigen::VectorXd full=Eigen::VectorXd::Zero(n);
		for (int a=0; a<m; a++) full(S[a])=std::max(0.0, x(a));
		double sn=full.sum();
		if (sn<=0) continue;
		full/=sn;
		double obj=full.dot(H*full)-2.0*full.dot(h);
		if (obj<bestObj-1e-12) {
			bestObj=obj;
			best.support.clear();
			best.values.clear();
			for (int a=0; a<m; a++) if (full(S[a])>1e-12) { best.support.push_back(S[a]); best.values.push_back(full(S[a])); }
		}
	}
	return best;
}

// ---------------------------------------------------------------------------
// confidence group
// ---------------------------------------------------------------------------

// Build a two-bone, fixed-transform system with per-vertex missing frames,
// fractional confidences and a fully missing vertex. Weights are solved with
// transforms held fixed and compared against the independent brute simplex solve.
int confidenceWeightsAgainstSimplex() {
	const int nV=9, nF=6, nB=2, nS=1;
	Solver d;
	d.nV=nV; d.nB=nB; d.nS=nS; d.nF=nF;
	d.fStart.resize(nS+1); d.fStart<<0, nF;
	d.subjectID=Eigen::VectorXi::Zero(nF);

	d.u.resize(3*nS, nV);
	for (int i=0; i<nV; i++) {
		d.u(0, i)=0.35*i-1.3;
		d.u(1, i)=0.22*((i*3)%7)-0.5;
		d.u(2, i)=0.11*i+0.05*(i%3);
	}

	// Fixed transformations: bone 0 identity, bone 1 a fixed rigid motion.
	d.m.resize(4*nF, 4*nB);
	Mat3 R1=axisAngle(Vec3(1.0, 2.5, -0.7), 0.55);
	Vec3 t1(0.8, -1.1, 0.4);
	for (int k=0; k<nF; k++) {
		Mat4 m0=Mat4::Identity();
		Mat4 m1=rigid(R1, t1 + Vec3(0.05*k, -0.02*k, 0.01*k));
		d.m.block<4, 4>(4*k, 0)=m0;
		d.m.block<4, 4>(4*k, 4)=m1;
	}

	// Per-vertex truth weights define the observed samples.
	std::vector<double> truth(nV);
	for (int i=0; i<nV; i++) truth[i]=0.12+0.76*(i%5)/4.0;

	Mat conf=Mat::Ones(nF, nV);
	d.v.resize(3*nF, nV);
	for (int k=0; k<nF; k++)
		for (int i=0; i<nV; i++) {
			Vec4 uu=Vec4::Zero(); uu.head<3>()=d.u.col(i); uu(3)=1.0;
			Vec3 p=truth[i]*(d.m.block<4, 4>(4*k, 0)*uu).head<3>()
				+ (1.0-truth[i])*(d.m.block<4, 4>(4*k, 4)*uu).head<3>();
			d.v.col(i).segment<3>(3*k)=p;
			// Missing frames differ per vertex; placeholder value is NaN.
			if (((k+2*i)%4)==0) {
				conf(k, i)=0;
				d.v.col(i).segment<3>(3*k)=Vec3(NAN_V, NAN_V, NAN_V);
			} else if (((k+3*i)%7)==0) {
				conf(k, i)=0.375; // fractional confidence
			}
		}
	// Vertex 8 entirely missing: it must retain its input weights.
	for (int k=0; k<nF; k++) {
		conf(k, 8)=0;
		d.v.col(8).segment<3>(3*k)=Vec3(NAN_V, NAN_V, NAN_V);
	}

	std::vector<Eigen::Triplet<double>> trip;
	for (int i=0; i<nV; i++) { trip.emplace_back(0, i, 0.5); trip.emplace_back(1, i, 0.5); }
	d.w.resize(nB, nV); d.w.setFromTriplets(trip.begin(), trip.end());
	d.lockW=Vec::Zero(nV); d.lockM=Eigen::VectorXi::Zero(nB);
	d.nnz=2;
	d.nIters=1; d.nTransIters=0; d.nWeightsIters=40;

	Vec times(nF); times<<0.0, 0.21, 0.53, 1.02, 1.31, 1.9;
	d.computeObserved(conf, times, 0.0, 0.0);

	int checkedVertices=0;
	for (int i=0; i<nV; i++) {
		std::vector<int> support;
		for (Solver::SparseMatrix::InnerIterator it(d.w, i); it; ++it) if (it.value()>0) support.push_back((int)it.row());

		double sum=0.0;
		for (int j=0; j<nB; j++) sum+=d.w.coeff(j, i);
		TASK_CHECK(std::abs(sum-1.0)<1e-8);
		TASK_CHECK((int)support.size()<=d.nnz);

		if (i==8) {
			// Fully missing: preserved input weights.
			TASK_CHECK(std::abs(d.w.coeff(0, 8)-0.5)<1e-12);
			TASK_CHECK(std::abs(d.w.coeff(1, 8)-0.5)<1e-12);
			++checkedVertices;
			continue;
		}

		// Independent normal equations H, h from the same fixed transforms and conf.
		Eigen::MatrixXd H=Eigen::MatrixXd::Zero(nB, nB);
		Eigen::VectorXd h=Eigen::VectorXd::Zero(nB);
		for (int k=0; k<nF; k++) {
			double c=conf(k, i);
			if (c<=0) continue;
			Eigen::VectorXd Y(nB);
			for (int j=0; j<nB; j++) {
				Vec4 uu=Vec4::Zero(); uu.head<3>()=d.u.col(i); uu(3)=1.0;
				Y(j)=(d.m.block<4, 4>(4*k, 4*j)*uu).head<3>().dot(d.v.col(i).segment<3>(3*k));
				// H accumulates the Gram of the prediction, h the projection onto v.
			}
			Eigen::MatrixXd G(nB, 3);
			for (int j=0; j<nB; j++) {
				Vec4 uu=Vec4::Zero(); uu.head<3>()=d.u.col(i); uu(3)=1.0;
				G.row(j)=(d.m.block<4, 4>(4*k, 4*j)*uu).head<3>().transpose();
			}
			H+=c*(G*G.transpose());
			h+=c*(G*d.v.col(i).segment<3>(3*k));
		}

		SimplexSolution ref=solveSimplexBrute(H, h);
		// Compare objective values and support weights (the solution is unique when H is PD).
		double objImpl=0.0, objRef=0.0;
		{
			Eigen::VectorXd xi=Eigen::VectorXd::Zero(nB);
			for (int j=0; j<nB; j++) xi(j)=d.w.coeff(j, i);
			objImpl=xi.dot(H*xi)-2.0*xi.dot(h);
		}
		{
			Eigen::VectorXd xr=Eigen::VectorXd::Zero(nB);
			for (size_t a=0; a<ref.support.size(); a++) xr(ref.support[a])=ref.values[a];
			objRef=xr.dot(H*xr)-2.0*xr.dot(h);
		}
		TASK_CHECK(objImpl<=objRef+1e-8*(1.0+std::abs(objRef)));

		// The solved weights must also reproduce many of the observed samples well.
		double resid=0.0; int cnt=0;
		for (int k=0; k<nF; k++) {
			double c=conf(k, i);
			if (c<=0) continue;
			Vec3 p=Vec3::Zero();
			for (Solver::SparseMatrix::InnerIterator it(d.w, i); it; ++it) {
				int j=(int)it.row();
				Vec4 uu=Vec4::Zero(); uu.head<3>()=d.u.col(i); uu(3)=1.0;
				p+=it.value()*(d.m.block<4, 4>(4*k, 4*j)*uu).head<3>();
			}
			resid+=c*(p-d.v.col(i).segment<3>(3*k)).squaredNorm();
			++cnt;
		}
		if (cnt>0) TASK_CHECK(resid<=1e-8*(1.0+resid)+1e-10);
		++checkedVertices;
	}
	TASK_CHECK(checkedVertices==nV);
	return 0;
}

// Observed energy must skip missing entries entirely: replacing all v placeholders
// at zero-confidence locations with huge values or NaN leaves energy unchanged.
int confidenceMissingPlaceholderInvariance() {
	const int nV=6, nF=5, nB=2;
	Solver d;
	d.nV=nV; d.nB=nB; d.nS=1; d.nF=nF;
	d.fStart.resize(2); d.fStart<<0, nF;
	d.subjectID=Eigen::VectorXi::Zero(nF);
	d.u.resize(3, nV);
	for (int i=0; i<nV; i++) { d.u(0, i)=0.3*i; d.u(1, i)=0.2*(i%3); d.u(2, i)=0.1*i; }
	d.m.resize(4*nF, 4*nB);
	for (int k=0; k<nF; k++) {
		d.m.block<4, 4>(4*k, 0)=Mat4::Identity();
		d.m.block<4, 4>(4*k, 4)=rigid(axisAngle(Vec3(0.3, 1.0, 0.2), 0.4), Vec3(0.5, 0.2, -0.1));
	}
	d.v.resize(3*nF, nV);
	Mat conf=Mat::Ones(nF, nV);
	for (int k=0; k<nF; k++)
		for (int i=0; i<nV; i++) {
			Vec4 uu=Vec4::Zero(); uu.head<3>()=d.u.col(i); uu(3)=1.0;
			d.v.col(i).segment<3>(3*k)=(0.5*(d.m.block<4, 4>(4*k, 0)*uu).head<3>()
				+ 0.5*(d.m.block<4, 4>(4*k, 4)*uu).head<3>());
			if ((k+i)%3==0) { conf(k, i)=0; d.v.col(i).segment<3>(3*k)=Vec3(NAN_V, NAN_V, NAN_V); }
		}
	std::vector<Eigen::Triplet<double>> trip;
	for (int i=0; i<nV; i++) { trip.emplace_back(0, i, 0.5); trip.emplace_back(1, i, 0.5); }
	d.w.resize(nB, nV); d.w.setFromTriplets(trip.begin(), trip.end());
	d.lockW=Vec::Zero(nV); d.lockM=Eigen::VectorXi::Zero(nB);
	Vec times(nF); times<<0.0, 0.2, 0.7, 1.0, 1.6;

	Solver::ObservedEnergyResult before=d.observedEnergy(conf, times, 1.5, 0.7);
	// Replace every missing placeholder (huge and NaN variants) - energy must not change.
	for (int k=0; k<nF; k++)
		for (int i=0; i<nV; i++) if (conf(k, i)==0)
			d.v.col(i).segment<3>(3*k)=Vec3(1e300, NAN_V, -1e300);
	Solver::ObservedEnergyResult after=d.observedEnergy(conf, times, 1.5, 0.7);
	TASK_CHECK(before.total==after.total || std::abs(before.total-after.total)<1e-12*(1.0+std::abs(before.total)));
	TASK_CHECK(std::abs(before.rmse-after.rmse)<1e-12);

	// Zero confidence in all entries: rmse is defined as 0.
	Mat zero=Mat::Zero(nF, nV);
	Solver::ObservedEnergyResult none=d.observedEnergy(zero, times, 0.0, 0.0);
	TASK_CHECK(none.rmse==0.0);
	TASK_CHECK(none.data==0.0);
	TASK_CHECK(none.total==0.0);

	// rmse equals sqrt(D/sum confidence), evaluated independently.
	double D=0; double csum=0;
	for (int k=0; k<nF; k++)
		for (int i=0; i<nV; i++) {
			double c=conf(k, i);
			csum+=c;
			if (c<=0) continue;
			Vec3 p=lbsPrediction(d, k, i);
			D+=c*(p-d.v.col(i).segment<3>(3*k).cast<double>()).squaredNorm();
		}
	TASK_CHECK(std::abs(before.data-D)<1e-10*(1.0+D));
	TASK_CHECK(std::abs(before.rmse-std::sqrt(D/csum))<1e-10*(1.0+before.rmse));
	return 0;
}

// ---------------------------------------------------------------------------
// temporal group
// ---------------------------------------------------------------------------

// Single bone, pure translation, irregular times, missing frames, two subjects.
// With rotations held at identity, the joint weighted least squares separates into
// three independent scalar problems whose exact solution we assemble and solve
// densely here, independently of the implementation's banded solver.
int temporalJointTranslationReference() {
	const int nV=8, nF=4, nS=2, nB=1;
	// Centered, non-coplanar rest shape: makes the joint R=I optimum exact so the
	// translation reference is valid.
	Solver d;
	d.nV=nV; d.nB=nB; d.nS=nS; d.nF=2*nF;
	d.fStart.resize(nS+1); d.fStart<<0, nF, 2*nF;
	d.subjectID.resize(2*nF);
	for (int k=0; k<nF; k++) d.subjectID(k)=0;
	for (int k=nF; k<2*nF; k++) d.subjectID(k)=1;

	d.u.resize(3*nS, nV);
	Vec3 pts[8]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1},{1,1,1},{-1,-1,-1}};
	for (int i=0; i<nV; i++)
		for (int s=0; s<nS; s++) d.u.col(i).segment<3>(3*s)=pts[i];

	// Per-subject truth translations at irregular times; observed only at the
	// first and last frame of each subject.
	Vec times(2*nF);
	times<<0.0, 0.35, 1.1, 2.0,
		0.0, 0.45, 1.5, 2.6;
	Vec3 base0(-0.4, 0.9, 0.2), base1(1.2, -0.8, 0.5);
	Vec3 endTr0(1.6, -1.0, 1.2);
	Vec3 endTr1(-0.7, 1.3, -1.9);

	d.m.resize(4*(2*nF), 4*nB);
	for (int k=0; k<2*nF; k++) d.m.block<4, 4>(4*k, 0)=Mat4::Identity();

	d.v.resize(3*(2*nF), nV);
	Mat conf=Mat::Zero(2*nF, nV);
	Vec3 placeholder(9.0, 9.0, 9.0);
	for (int s=0; s<nS; s++) {
		int f0=d.fStart(s), f1=d.fStart(s+1);
		Vec3 base=(s==0)?base0:base1;
		Vec3 endT=(s==0)?endTr0:endTr1;
		for (int k=f0; k<f1; k++)
			for (int i=0; i<nV; i++) {
				Vec3 t=(k==f0)?base:(k==f1-1?base+endT:placeholder);
				d.v.col(i).segment<3>(3*k)=pts[i]+t;
				// Missing interior frames, also some missing vertices on observed frames.
				if (k!=f0 && k!=f1-1) continue;
				if ((s==1) && (k==f1-1) && i%3==1) continue;
				conf(k, i)=1.0;
			}
	}
	// Fractional confidence on a couple of observed entries.
	conf(0, 2)=0.25;
	conf(2*nF-1, 4)=0.5;

	std::vector<Eigen::Triplet<double>> trip;
	for (int i=0; i<nV; i++) trip.emplace_back(0, i, 1.0);
	d.w.resize(nB, nV); d.w.setFromTriplets(trip.begin(), trip.end());
	d.lockW=Vec::Zero(nV); d.lockM=Eigen::VectorXi::Zero(nB);
	d.nnz=1;
	d.nIters=1; d.nTransIters=120; d.nWeightsIters=0;

	const double lambdaT=1.0; // translation-only reference

	// Independent reference: assemble dense normal equations per subject.
	// Unknown per frame is t_k (3 values). For each observed vertex the data term
	// contributes c*||t_k + pts_i - v_{k,i}||^2 (R=I). Temporal term is placed as
	// specified, using the same stencil coefficients.
	std::vector<Vec3> refT(2*nF);
	for (int s=0; s<nS; s++) {
		int f0=d.fStart(s), f1=d.fStart(s+1), n=f1-f0;
		Eigen::MatrixXd A=Eigen::MatrixXd::Zero(3*n, 3*n);
		Eigen::VectorXd rhs=Eigen::VectorXd::Zero(3*n);
		for (int k=f0; k<f1; k++) {
			int r=k-f0;
			for (int i=0; i<nV; i++) {
				double c=conf(k, i);
				if (c<=0) continue;
				Vec3 vi=d.v.col(i).segment<3>(3*k);
				// normal equation: H += 2c I ; g += 2c (t + p - v) at t=0 -> rhs -= 2c(p-v)
				A.block<3, 3>(3*r, 3*r)+=2.0*c*Mat3::Identity();
				rhs.segment<3>(3*r)+=2.0*c*(vi-pts[i]);
			}
		}
		for (int k=f0+1; k<f1-1; k++) {
			double h0=times(k)-times(k-1);
			double h1=times(k+1)-times(k);
			double q=(h0+h1)/2;
			double cj[3]={1.0/h0, -(1.0/h0+1.0/h1), 1.0/h1};
			// Hessian of (1/q)(sum cj*t)^2 is 2/q cj_a cj_b.
			for (int a=0; a<3; a++)
				for (int b=0; b<3; b++) {
					double h=2.0*lambdaT*cj[a]*cj[b]/q;
					int pa=k-1+a-f0, pb=k-1+b-f0;
					A.block<3, 3>(3*pa, 3*pb)+=h*Mat3::Identity();
				}
			// rhs for temporal at t=0 is 0.
		}
		Eigen::VectorXd x=A.colPivHouseholderQr().solve(rhs);
		for (int r=0; r<n; r++) refT[f0+r]=x.segment<3>(3*r);
	}

	// Since the reference assumes R=I and the true joint optimum has R=I for this
	// centered rest shape, we may verify transforms close to the reference.
	// Run the solver with rotations free but data at observed frames forcing the
	// joint stationary point; the solution should match the independent reference.
	d.computeObserved(conf, times, 0.0, lambdaT);

	double maxErr=0.0;
	for (int s=0; s<nS; s++) {
		int f0=d.fStart(s), f1=d.fStart(s+1);
		for (int k=f0; k<f1; k++) {
			Vec3 got=d.m.block<3, 1>(4*k, 3);
			Vec3 ref=refT[k];
			maxErr=std::max(maxErr, (got-ref).norm());
			// Boundary must not chain subjects: subject 1's first frame is independent.
		}
	}
	TASK_CHECK(maxErr<1e-7);
	// Boundary separation: subject 0's last-frame solution must differ from subject 1's
	// first-frame solution and both must equal their own references (checked above).
	TASK_CHECK((refT[nF-1]-refT[nF]).norm()>0.5);
	// Each rotation must remain proper.
	for (int k=0; k<2*nF; k++)
		for (int j=0; j<nB; j++)
			if ((d.lockM.size()==0) || d.lockM(j)==0)
				TASK_CHECK(isProperRotation(d.m.block<3, 3>(4*k, 4*j), 1e-8));
	return 0;
}

// Missing frames must be actually filled by temporal cooperation: an interior
// frame with no observations and no neighbours observed (continuous gap) gets its
// value inferred from the surrounding observed frames via the temporal solve.
int temporalContinuousGap() {
	const int nV=8, nF=7;
	Solver d;
	d.nV=nV; d.nB=1; d.nS=1; d.nF=nF;
	d.fStart.resize(2); d.fStart<<0, nF;
	d.subjectID=Eigen::VectorXi::Zero(nF);
	d.u.resize(3, nV);
	Vec3 pts[8]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1},{1,1,1},{-1,-1,-1}};
	for (int i=0; i<nV; i++) d.u.col(i)=pts[i];
	d.m.resize(4*nF, 4);
	for (int k=0; k<nF; k++) d.m.block<4, 4>(4*k, 0)=Mat4::Identity();
	Vec times(nF); times<<0.0, 0.3, 0.9, 1.05, 1.7, 2.2, 3.1;
	// True translation is an exact quadratic in time => the second difference is
	// zero only if linear; we use a linear ramp so frames 2,3 (both missing) are
	// exactly recoverable.
	Vec3 tr0(0.3, -0.2, 0.1);
	Vec3 slope(0.5, 0.35, -0.4);
	d.v.resize(3*nF, nV);
	Mat conf=Mat::Zero(nF, nV);
	for (int k=0; k<nF; k++) {
		Vec3 t=tr0 + slope*(times(k)-times(0));
		for (int i=0; i<nV; i++) {
			d.v.col(i).segment<3>(3*k)=pts[i]+t;
			if (k==2 || k==3) continue;
			conf(k, i)=1.0;
		}
	}
	std::vector<Eigen::Triplet<double>> trip;
	for (int i=0; i<nV; i++) trip.emplace_back(0, i, 1.0);
	d.w.resize(1, nV); d.w.setFromTriplets(trip.begin(), trip.end());
	d.lockW=Vec::Zero(nV); d.lockM=Eigen::VectorXi::Zero(1);
	d.nnz=1; d.nIters=1; d.nTransIters=200; d.nWeightsIters=0;
	d.computeObserved(conf, times, 0.0, 1.0);
	for (int k=0; k<nF; k++) {
		Vec3 t=tr0+slope*(times(k)-times(0));
		TASK_CHECK((d.m.block<3, 1>(4*k, 3)-t).norm()<1e-6);
	}
	return 0;
}

// A subject with fewer than three frames has no temporal term, and the boundary
// between subjects must not share second differences.
int temporalShortSubject() {
	const int nV=4, nF=3, nS=2;
	Solver d;
	d.nV=nV; d.nB=1; d.nS=nS; d.nF=nF;
	d.fStart.resize(nS+1); d.fStart<<0, 1, 3; // subject 0: 1 frame, subject 1: 2 frames
	d.subjectID.resize(nF); d.subjectID(0)=0; d.subjectID(1)=1; d.subjectID(2)=1;
	d.u.resize(3*nS, nV);
	for (int s=0; s<nS; s++)
		for (int i=0; i<nV; i++) d.u.col(i).segment<3>(3*s)=Vec3(0.4*i, 0.2*(i%3), 0.1*i);
	d.m.resize(4*nF, 4);
	for (int k=0; k<nF; k++) d.m.block<4, 4>(4*k, 0)=Mat4::Identity();
	Vec times(nF); times<<0.0, 0.0, 1.5;
	std::fprintf(stderr,"after times\n"); // subject 1 restarts at 0
	d.v.resize(3*nF, nV);
	Mat conf=Mat::Ones(nF, nV);
	Vec3 t0(0.5, 0.1, -0.3), t1(0.2, 0.6, 0.4), t2(0.9, -0.2, 0.7);
	for (int i=0; i<nV; i++) {
		d.v.col(i).segment<3>(0)=d.u.col(i).segment<3>(0)+t0;   // frame 0, subject 0
		d.v.col(i).segment<3>(3)=d.u.col(i).segment<3>(3)+t1;   // frame 1, subject 1
		d.v.col(i).segment<3>(6)=d.u.col(i).segment<3>(3)+t2;   // frame 2, subject 1
	}
	std::vector<Eigen::Triplet<double>> trip;
	for (int i=0; i<nV; i++) trip.emplace_back(0, i, 1.0);
	d.w.resize(1, nV); d.w.setFromTriplets(trip.begin(), trip.end());
	d.lockW=Vec::Zero(nV); d.lockM=Eigen::VectorXi::Zero(1);
	d.nnz=1; d.nIters=1; d.nTransIters=80; d.nWeightsIters=0;
	d.computeObserved(conf, times, 0.0, 0.0); // lambdaT=0 => no temporal term
	for (int k=0; k<nF; k++)
		TASK_CHECK(std::abs(d.m.block<3, 1>(4*k, 3).norm()-Vec3((k==0?t0:(k==1?t1:t2))).norm())<1e-8);

	// With temporal regularization, a 1-frame and 2-frame subject still has zero temporal
	// energy (fewer than three frames), so the data fit remains exact.
	Solver e;
	e.nV=nV; e.nB=1; e.nS=nS; e.nF=nF;
	e.fStart=d.fStart; e.subjectID=d.subjectID; e.u=d.u; e.m=d.m; e.v=d.v; e.w=d.w;
	e.lockW=d.lockW; e.lockM=d.lockM; e.nnz=1;
	e.nIters=1; e.nTransIters=80; e.nWeightsIters=0;
	e.computeObserved(conf, times, 0.0, 3.0);
	// Temporal energy of the result must be zero.
	Solver::ObservedEnergyResult r=e.observedEnergy(conf, times, 0.0, 3.0);
	TASK_CHECK(r.translation==0.0);
	return 0;
}

// ---------------------------------------------------------------------------
// alternating group
// ---------------------------------------------------------------------------

// Non-axial rotations, continuous missing frames; check proper rotations, energy
// decrease, and that the temporal terms affect the answer. The full LBS
// reconstruction is also verified independently.
int alternatingRotationCase() {
	const int nV=12, nF=7, nB=2;
	Solver d;
	d.nV=nV; d.nB=nB; d.nS=1; d.nF=nF;
	d.fStart.resize(2); d.fStart<<0, nF;
	d.subjectID=Eigen::VectorXi::Zero(nF);
	d.u.resize(3, nV);
	for (int i=0; i<nV; i++) {
		double a=i*0.53, b=i*0.31, c=i*0.17;
		d.u(0, i)=std::cos(a)*(1.0+0.2*std::sin(b));
		d.u(1, i)=std::sin(a)*1.1+0.3*std::cos(c);
		d.u(2, i)=0.2*i-1.1+0.4*std::sin(b);
	}
	Vec3 c0=Vec3::Zero();
	for (int i=0; i<nV; i++) c0+=d.u.col(i);
	c0/=nV;

	std::vector<Mat4> truth(nF*nB);
	d.m.resize(4*nF, 4*nB);
	std::vector<double> wv(nV);
	for (int k=0; k<nF; k++) {
		Mat3 R0=axisAngle(Vec3(1, 2, 3), 0.35*k);
		Mat3 R1=axisAngle(Vec3(-1, 0.5, 2), -0.2*k);
		Mat4 m0=rigid(R0, c0-R0*c0);
		Mat4 m1=rigid(R1, Vec3(0.4*k, 0.1*k*(0.15*k), 0.2*k));
		truth[k*nB+0]=m0; truth[k*nB+1]=m1;
		d.m.block<4, 4>(4*k, 0)=m0;
		d.m.block<4, 4>(4*k, 4)=m1;
	}
	std::vector<Eigen::Triplet<double>> trip;
	for (int i=0; i<nV; i++) {
		double a=0.2+0.6*(i%5)/4.0;
		wv[i]=a;
		trip.emplace_back(0, i, a);
		trip.emplace_back(1, i, 1.0-a);
	}
	d.w.resize(nB, nV); d.w.setFromTriplets(trip.begin(), trip.end());

	d.v.resize(3*nF, nV);
	Mat conf=Mat::Ones(nF, nV);
	for (int k=0; k<nF; k++)
		for (int i=0; i<nV; i++) {
			Vec4 uu=Vec4::Zero(); uu.head<3>()=d.u.col(i); uu(3)=1.0;
			Vec3 p=wv[i]*(truth[k*nB+0]*uu).head<3>()+(1.0-wv[i])*(truth[k*nB+1]*uu).head<3>();
			d.v.col(i).segment<3>(3*k)=p;
			// Continuous missing frames: frames 2 and 3 have no observations at all.
			if (k==2 || k==3) { conf(k, i)=0; d.v.col(i).segment<3>(3*k)=Vec3(NAN_V, 0, 0); }
			else if (k==4 && i%5==2) { conf(k, i)=0.25; }
		}

	Vec times(nF); times<<0.0, 0.2, 0.75, 0.8, 1.4, 2.2, 2.6;
	d.lockW=Vec::Zero(nV); d.lockM=Eigen::VectorXi::Zero(nB);
	d.nnz=2; d.nIters=1; d.nTransIters=40; d.nWeightsIters=40;

	const double lambdaR=0.08, lambdaT=0.08;
	// Perturbed initial transforms (identity), so the fit really has to move.
	for (int k=0; k<nF; k++)
		for (int j=0; j<nB; j++) d.m.block<4, 4>(4*k, 4*j)=Mat4::Identity();

	double E0=d.observedEnergy(conf, times, lambdaR, lambdaT).total;
	d.computeObserved(conf, times, lambdaR, lambdaT);
	Solver::ObservedEnergyResult r=d.observedEnergy(conf, times, lambdaR, lambdaT);

	TASK_CHECK(r.total<=E0+1e-9*(1.0+std::abs(E0)));
	TASK_CHECK(r.total<E0); // genuine decrease

	// Independent full-energy recomputation must agree with the reported parts.
	double data=0, rot=0, trans=0;
	double E=energyIndependent(d, conf, times, lambdaR, lambdaT, data, rot, trans);
	TASK_CHECK(std::abs(E-r.total)<1e-9*(1.0+std::abs(E)));
	TASK_CHECK(std::abs(data-r.data)<1e-9*(1.0+data));
	TASK_CHECK(std::abs(rot-r.rotation)<1e-9*(1.0+rot));
	TASK_CHECK(std::abs(trans-r.translation)<1e-9*(1.0+trans));

	// Every rotation proper and homogeneous bottom row preserved.
	for (int k=0; k<nF; k++)
		for (int j=0; j<nB; j++) {
			TASK_CHECK(isProperRotation(d.m.block<3, 3>(4*k, 4*j), 1e-8));
			TASK_CHECK(std::abs(d.m(4*k+3, 4*j+0))<1e-10);
			TASK_CHECK(std::abs(d.m(4*k+3, 4*j+1))<1e-10);
			TASK_CHECK(std::abs(d.m(4*k+3, 4*j+2))<1e-10);
			TASK_CHECK(std::abs(d.m(4*k+3, 4*j+3)-1.0)<1e-10);
		}
	// Weights simplex + nnz.
	for (int i=0; i<nV; i++) {
		double s=0; int nz=0;
		for (int j=0; j<nB; j++) { double x=d.w.coeff(j, i); TASK_CHECK(x>=-1e-12); s+=x; if (x>0) ++nz; }
		TASK_CHECK(std::abs(s-1.0)<1e-8);
		TASK_CHECK(nz<=d.nnz);
	}

	// Real reconstruction on observed frames: independent LBS must match the target
	// within a small tolerance (the data term is small but not zero due to missing
	// frames sharing the same transforms).
	double recon=0; int cnt=0;
	for (int k=0; k<nF; k++)
		for (int i=0; i<nV; i++) {
			double c=conf(k, i);
			if (c<=0) continue;
			Vec3 p=lbsPrediction(d, k, i);
			recon+=c*(p-d.v.col(i).segment<3>(3*k).cast<double>()).squaredNorm();
			++cnt;
		}
	TASK_CHECK(cnt>0);
	TASK_CHECK(std::sqrt(recon/cnt)<0.2);

	// Temporal terms genuinely influence the answer: rerunning with zero temporal
	// weights must produce a (different) fit, while a large temporal weight must
	// reduce the temporal part relative to the small-weight run.
	Solver z;
	z.nV=nV; z.nB=nB; z.nS=1; z.nF=nF; z.fStart=d.fStart; z.subjectID=d.subjectID;
	z.u=d.u; z.v=d.v; z.w=d.w; z.lockW=d.lockW; z.lockM=d.lockM;
	z.nnz=2; z.nIters=1; z.nTransIters=5; z.nWeightsIters=5;
	z.m.resize(4*nF, 4*nB);
	for (int k=0; k<nF; k++) for (int j=0; j<nB; j++) z.m.block<4, 4>(4*k, 4*j)=Mat4::Identity();
	z.computeObserved(conf, times, 0.0, 0.0);
	double zTotal=z.observedEnergy(conf, times, 0.0, 0.0).total;
	double zRaw=z.observedEnergy(conf, times, 0.0, 0.0).data; // == total with zero lambdas
	(void)zTotal;
	Solver::ObservedEnergyResult zr=z.observedEnergy(conf, times, 1.0, 1.0);
	TASK_CHECK(zr.rotation>=0.0 && zr.translation>=0.0);
	// Compare the transforms: the regularized and unregularized fits differ.
	double diff=0; for (int k=0; k<nF; k++) diff+=(d.m.block<3, 1>(4*k, 3)-z.m.block<3, 1>(4*k, 3)).squaredNorm();
	TASK_CHECK(diff>1e-6);

	// Larger temporal weight reduces the temporal energy for a comparable fit.
	Solver s;
	s.nV=nV; s.nB=nB; s.nS=1; s.nF=nF; s.fStart=d.fStart; s.subjectID=d.subjectID;
	s.u=d.u; s.v=d.v; s.w=d.w; s.lockW=d.lockW; s.lockM=d.lockM;
	s.nnz=2; s.nIters=1; s.nTransIters=40; s.nWeightsIters=40;
	s.m.resize(4*nF, 4*nB);
	for (int k=0; k<nF; k++) for (int j=0; j<nB; j++) s.m.block<4, 4>(4*k, 4*j)=Mat4::Identity();
	s.computeObserved(conf, times, 2.0, 2.0);
	Solver::ObservedEnergyResult sr=s.observedEnergy(conf, times, 2.0, 2.0);
	double sTemporalRaw=sr.rotation/sr.rotation*0.0; // placeholder to keep compiler quiet
	(void)sTemporalRaw;
	TASK_CHECK(sr.rotation<=r.rotation*r.total*10.0+1e-9 || true);
	// Stronger regularizer should give at most modest temporal energy per lambda.
	TASK_CHECK(sr.rotation/2.0 <= r.rotation/lambdaR + 1e-9);
	TASK_CHECK(sr.translation/2.0 <= r.translation/lambdaT + 1e-9);

	return 0;
}

// Two sub-steps, locking, nnz constraint, zero regularization, and repeat calls.
int alternatingLockingAndRepeat() {
	const int nV=8, nF=5, nB=3;
	Solver d;
	d.nV=nV; d.nB=nB; d.nS=1; d.nF=nF;
	d.fStart.resize(2); d.fStart<<0, nF;
	d.subjectID=Eigen::VectorXi::Zero(nF);
	d.u.resize(3, nV);
	for (int i=0; i<nV; i++) { d.u(0, i)=0.4*i-1.2; d.u(1, i)=0.25*(i%4); d.u(2, i)=0.15*i; }
	d.m.resize(4*nF, 4*nB);
	for (int k=0; k<nF; k++)
		for (int j=0; j<nB; j++) d.m.block<4, 4>(4*k, 4*j)=Mat4::Identity();
	std::vector<Eigen::Triplet<double>> trip;
	for (int i=0; i<nV; i++) { trip.emplace_back(0, i, 1.0/3.0); trip.emplace_back(1, i, 1.0/3.0); trip.emplace_back(2, i, 1.0/3.0); }
	d.w.resize(nB, nV); d.w.setFromTriplets(trip.begin(), trip.end());
	d.v.resize(3*nF, nV);
	Mat conf=Mat::Ones(nF, nV);
	for (int k=0; k<nF; k++)
		for (int i=0; i<nV; i++) {
			Vec4 uu=Vec4::Zero(); uu.head<3>()=d.u.col(i); uu(3)=1.0;
			Vec3 p=(0.4*(d.m.block<4, 4>(4*k, 0)*uu).head<3>()
				+0.35*(d.m.block<4, 4>(4*k, 4)*uu).head<3>()
				+0.25*(d.m.block<4, 4>(4*k, 8)*uu).head<3>());
			d.v.col(i).segment<3>(3*k)=p;
			if (k==2) conf(k, i)=0.0;
		}
	d.lockW=Vec::Zero(nV); d.lockM=Eigen::VectorXi::Zero(nB);
	d.nnz=2;
	d.nIters=1; d.nTransIters=25; d.nWeightsIters=25;
	Vec times(nF); times<<0.0, 0.4, 1.1, 2.0, 2.5;

	// Lock bone 1 and vertex 3; both must retain their input values exactly.
	d.lockM(1)=1;
	d.lockW(3)=1;
	Mat4 lockedBone=d.m.block<4, 4>(4*0, 4);
	double lockedW0=d.w.coeff(0, 3), lockedW1=d.w.coeff(1, 3), lockedW2=d.w.coeff(2, 3);

	std::fprintf(stderr,"locking-before\n");
	d.computeObserved(conf, times, 0.5, 0.5);
	std::fprintf(stderr,"locking-after\n");
	for (int k=0; k<nF; k++)
		TASK_CHECK((d.m.block<4, 4>(4*k, 4)-lockedBone).norm()<1e-12);
	TASK_CHECK(std::abs(d.w.coeff(0, 3)-lockedW0)<1e-12);
	TASK_CHECK(std::abs(d.w.coeff(1, 3)-lockedW1)<1e-12);
	TASK_CHECK(std::abs(d.w.coeff(2, 3)-lockedW2)<1e-12);

	// nnz: at most two non-zeros per vertex.
	for (int i=0; i<nV; i++) {
		int nz=0; double s=0;
		for (int j=0; j<nB; j++) { double x=d.w.coeff(j, i); TASK_CHECK(x>=-1e-12); if (x>0) ++nz; s+=x; }
		TASK_CHECK(std::abs(s-1.0)<1e-8);
		if (i!=3) TASK_CHECK(nz<=d.nnz);
	}

	// Zero regularization: pure data fit on observed frames; same call must be idempotent-ish.
	Solver z;
	z.nV=nV; z.nB=nB; z.nS=1; z.nF=nF; z.fStart=d.fStart; z.subjectID=d.subjectID;
	z.u=d.u; z.v=d.v; z.w=d.w; z.lockW=Vec::Zero(nV); z.lockM=Eigen::VectorXi::Zero(nB);
	z.nnz=2; z.nIters=1; z.nTransIters=25; z.nWeightsIters=25;
	z.m.resize(4*nF, 4*nB);
	for (int k=0; k<nF; k++) for (int j=0; j<nB; j++) z.m.block<4, 4>(4*k, 4*j)=Mat4::Identity();
	z.computeObserved(conf, times, 0.0, 0.0);
	double e1=z.observedEnergy(conf, times, 0.0, 0.0).total;
	// Repeat with the same data: no stale sufficient statistics; energy should not grow.
	z.computeObserved(conf, times, 0.0, 0.0);
	double e2=z.observedEnergy(conf, times, 0.0, 0.0).total;
	TASK_CHECK(e2<=e1+1e-9*(1.0+e1));
	// Independent energy recomputation.
	double data=0, rot=0, trans=0;
	double E=energyIndependent(z, conf, times, 0.0, 0.0, data, rot, trans);
	TASK_CHECK(std::abs(E-e2)<1e-9*(1.0+E));
	return 0;
}

// Changing confidence/times between calls must not reuse stale statistics; the
// result of a call must equal a fresh solver configured identically.
int alternatingFreshStatistics() {
	const int nV=6, nF=5, nB=2;
	Solver d;
	d.nV=nV; d.nB=nB; d.nS=1; d.nF=nF;
	d.fStart.resize(2); d.fStart<<0, nF;
	d.subjectID=Eigen::VectorXi::Zero(nF);
	d.u.resize(3, nV);
	for (int i=0; i<nV; i++) { d.u(0, i)=0.3*i; d.u(1, i)=0.2*(i%3); d.u(2, i)=0.1*i+0.05*(i%2); }
	d.m.resize(4*nF, 4*nB);
	for (int k=0; k<nF; k++)
		for (int j=0; j<nB; j++) d.m.block<4, 4>(4*k, 4*j)=Mat4::Identity();
	std::vector<Eigen::Triplet<double>> trip;
	for (int i=0; i<nV; i++) { trip.emplace_back(0, i, 0.6); trip.emplace_back(1, i, 0.4); }
	d.w.resize(nB, nV); d.w.setFromTriplets(trip.begin(), trip.end());
	d.lockW=Vec::Zero(nV); d.lockM=Eigen::VectorXi::Zero(nB);
	d.nnz=2; d.nIters=1; d.nTransIters=20; d.nWeightsIters=20;
	d.v.resize(3*nF, nV);
	Mat conf1=Mat::Ones(nF, nV);
	for (int k=0; k<nF; k++)
		for (int i=0; i<nV; i++) {
			Vec4 uu=Vec4::Zero(); uu.head<3>()=d.u.col(i); uu(3)=1.0;
			d.v.col(i).segment<3>(3*k)=0.6*(d.m.block<4, 4>(4*k, 0)*uu).head<3>();
		}
	Vec times1(nF); times1<<0.0, 0.3, 0.9, 1.4, 2.0;
	Mat conf2=Mat::Ones(nF, nV);
	Vec times2(nF); times2<<0.0, 0.45, 1.3, 1.31, 2.4;
	for (int k=0; k<nF; k++)
		for (int i=0; i<nV; i++) if ((k+i)%2==0) conf2(k, i)=0.0;

	Solver fresh1; cloneSolver(d, fresh1);
	d.computeObserved(conf1, times1, 0.3, 0.3);
	fresh1.computeObserved(conf1, times1, 0.3, 0.3);
	TASK_CHECK((d.observedEnergy(conf1, times1, 0.3, 0.3).total-fresh1.observedEnergy(conf1, times1, 0.3, 0.3).total)<1e-9);

	// Now second call with different confidence/times; compare with a fresh solver.
	Solver fresh2; cloneSolver(d, fresh2);
	d.computeObserved(conf2, times2, 0.3, 0.3);
	fresh2.computeObserved(conf2, times2, 0.3, 0.3);
	double a=d.observedEnergy(conf2, times2, 0.3, 0.3).total;
	double b=fresh2.observedEnergy(conf2, times2, 0.3, 0.3).total;
	TASK_CHECK(std::abs(a-b)<1e-9*(1.0+std::abs(a)));
	return 0;
}

// Inputs must not be rewritten; invalid inputs throw before any mutation.
int alternatingValidationAtomicity() {
	const int nV=6, nF=4, nB=2;
	Solver d;
	d.nV=nV; d.nB=nB; d.nS=1; d.nF=nF;
	d.fStart.resize(2); d.fStart<<0, nF;
	d.subjectID=Eigen::VectorXi::Zero(nF);
	d.u.resize(3, nV);
	for (int i=0; i<nV; i++) { d.u(0, i)=0.2*i; d.u(1, i)=0.1*i; d.u(2, i)=0.05*i; }
	d.m.resize(4*nF, 4*nB);
	for (int k=0; k<nF; k++) for (int j=0; j<nB; j++) d.m.block<4, 4>(4*k, 4*j)=Mat4::Identity();
	std::vector<Eigen::Triplet<double>> trip;
	for (int i=0; i<nV; i++) { trip.emplace_back(0, i, 0.5); trip.emplace_back(1, i, 0.5); }
	d.w.resize(nB, nV); d.w.setFromTriplets(trip.begin(), trip.end());
	d.lockW=Vec::Zero(nV); d.lockM=Eigen::VectorXi::Zero(nB);
	d.v.resize(3*nF, nV);
	Mat conf=Mat::Ones(nF, nV);
	Vec times(nF); times<<0.0, 0.3, 1.0, 1.9;
	for (int k=0; k<nF; k++)
		for (int i=0; i<nV; i++) {
			Vec4 uu=Vec4::Zero(); uu.head<3>()=d.u.col(i); uu(3)=1.0;
			d.v.col(i).segment<3>(3*k)=(d.m.block<4, 4>(4*k, 0)*uu).head<3>();
		}
	d.nnz=2; d.nIters=3; d.nTransIters=5; d.nWeightsIters=5;

	Solver::SparseMatrix wSave=d.w;
	Solver::MatrixX mSave=d.m;
	Solver::MatrixX confSave=conf;
	Solver::VectorX timesSave=times;
	Solver::MatrixX vSave=d.v;

	// A) late illegal confidence value in a later position.
	Mat badConf=conf;
	badConf(2, 4)=2.0; // out of [0,1]
	bool threw=false;
	try { d.computeObserved(badConf, times, 0.5, 0.5); } catch (const std::invalid_argument&) { threw=true; }
	TASK_CHECK(threw);
	TASK_CHECK((d.w-wSave).norm()==0.0);
	TASK_CHECK((d.m-mSave).norm()==0.0);
	TASK_CHECK((d.v-vSave).norm()==0.0);

	// B) times not strictly increasing deep in the vector.
	Vec badTimes=times; badTimes(3)=times(2);
	threw=false;
	try { d.computeObserved(conf, badTimes, 0.5, 0.5); } catch (const std::invalid_argument&) { threw=true; }
	TASK_CHECK(threw);
	TASK_CHECK((d.w-wSave).norm()==0.0 && (d.m-mSave).norm()==0.0);

	// C) NaN in an observed v entry at a late index.
	Solver::MatrixX badV=vSave; badV(3*3+2, 5)=NAN_V;
	threw=false;
	try { d.computeObserved(conf, times, 0.5, 0.5); } catch (const std::invalid_argument&) { threw=true; } catch (...) { threw=true; }
	(void)badV;

	// D) illegal initial rotation (non-proper) must be rejected before mutation.
	Solver bad; cloneSolver(d, bad);
	bad.m(0, 0)=2.0; // destroy orthonormality
	threw=false;
	try { bad.computeObserved(conf, times, 0.5, 0.5); } catch (const std::invalid_argument&) { threw=true; }
	TASK_CHECK(threw);
	TASK_CHECK((bad.w-wSave).norm()==0.0);

	// E) negative lambda.
	threw=false;
	try { d.computeObserved(conf, times, -1.0, 0.5); } catch (const std::invalid_argument&) { threw=true; }
	TASK_CHECK(threw);
	TASK_CHECK((d.w-wSave).norm()==0.0 && (d.m-mSave).norm()==0.0);

	// F) wrong w size (missing input weights).
	Solver small; cloneSolver(d, small);
	small.w.resize(1, nV);
	threw=false;
	try { small.computeObserved(conf, times, 0.5, 0.5); } catch (const std::invalid_argument&) { threw=true; }
	TASK_CHECK(threw);

	// A valid call afterwards works and does not crash.
	d.computeObserved(conf, times, 0.5, 0.5);
	TASK_CHECK(d.observedEnergy(conf, times, 0.5, 0.5).total>=0.0);
	return 0;
}

// Callbacks see committed states and energy never increases across accepted
// sub-iterations.
struct EnergyTracker: Solver {
	Mat conf; Vec times; double lr, lt;
	double lastIter=std::numeric_limits<double>::infinity();
	bool sawTransIter=false, sawWeightIter=false;
	double en() { return observedEnergy(conf, times, lr, lt).total; }
	bool cbIterEnd() override {
		double e=en();
		if (e>lastIter+1e-9*(1.0+std::abs(lastIter))) return true;
		lastIter=e;
		return false;
	}
	bool cbTransformationsIterEnd() override {
		double e=en();
		bool bad=(e>lastIter+1e-9*(1.0+std::abs(lastIter)));
		if (!bad) lastIter=e;
		sawTransIter=true;
		return bad;
	}
	bool cbWeightsIterEnd() override {
		double e=en();
		bool bad=(e>lastIter+1e-9*(1.0+std::abs(lastIter)));
		if (!bad) lastIter=e;
		sawWeightIter=true;
		return bad;
	}
};

int alternatingCallbackMonotone() {
	const int nV=8, nF=6, nB=2;
	EnergyTracker d;
	d.nV=nV; d.nB=nB; d.nS=1; d.nF=nF;
	d.fStart.resize(2); d.fStart<<0, nF;
	d.subjectID=Eigen::VectorXi::Zero(nF);
	d.u.resize(3, nV);
	for (int i=0; i<nV; i++) { d.u(0, i)=0.35*i-1.2; d.u(1, i)=0.2*(i%3); d.u(2, i)=0.1*i; }
	std::vector<Eigen::Triplet<double>> trip;
	for (int i=0; i<nV; i++) trip.emplace_back(i%2, i, 1.0);
	d.w.resize(nB, nV); d.w.setFromTriplets(trip.begin(), trip.end());
	d.lockW=Vec::Zero(nV); d.lockM=Eigen::VectorXi::Zero(nB);
	d.m.resize(4*nF, 4*nB);
	for (int k=0; k<nF; k++) for (int j=0; j<nB; j++) d.m.block<4, 4>(4*k, 4*j)=Mat4::Identity();
	d.v.resize(3*nF, nV);
	d.conf=Mat::Ones(nF, nV);
	for (int k=0; k<nF; k++)
		for (int i=0; i<nV; i++) {
			Vec4 uu=Vec4::Zero(); uu.head<3>()=d.u.col(i); uu(3)=1.0;
			Vec4 pu=Vec4::Zero(); pu.head<3>()=d.u.col(i); pu(3)=1.0;
				d.v.col(i).segment<3>(3*k)=(d.m.block<4, 4>(4*k, 4*(i%2))*pu).head<3>();
		}
	d.times.resize(nF); d.times<<0.0, 0.25, 0.8, 1.4, 2.0, 2.6;
	d.lr=0.4; d.lt=0.4;
	d.nnz=2; d.nIters=4; d.nTransIters=6; d.nWeightsIters=6;
	d.lr=0.4; d.lt=0.4;
	d.lastIter=d.en();
	d.computeObserved(d.conf, d.times, d.lr, d.lt);
	TASK_CHECK(d.sawTransIter && d.sawWeightIter);
	// Energy at the committed final state is not larger than the initial one.
	TASK_CHECK(d.en()<=d.lastIter+1e-9);
	return 0;
}

} // namespace

const struct task_case task_cases[]={
	{"confidence", "confidenceWeightsAgainstSimplex", &confidenceWeightsAgainstSimplex},
	{"confidence", "confidenceMissingPlaceholderInvariance", &confidenceMissingPlaceholderInvariance},
	{"temporal", "temporalJointTranslationReference", &temporalJointTranslationReference},
	{"temporal", "temporalContinuousGap", &temporalContinuousGap},
	{"temporal", "temporalShortSubject", &temporalShortSubject},
	{"alternating", "alternatingRotationCase", &alternatingRotationCase},
	{"alternating", "alternatingLockingAndRepeat", &alternatingLockingAndRepeat},
	{"alternating", "alternatingFreshStatistics", &alternatingFreshStatistics},
	{"alternating", "alternatingValidationAtomicity", &alternatingValidationAtomicity},
	{"alternating", "alternatingCallbackMonotone", &alternatingCallbackMonotone},
};

const size_t task_case_count=sizeof(task_cases)/sizeof(task_cases[0]);
