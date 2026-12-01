///////////////////////////////////////////////////////////////////////////////
//               Dem Bones - Skinning Decomposition Library                  //
//         Copyright (c) 2019, Electronic Arts. All rights reserved.         //
///////////////////////////////////////////////////////////////////////////////



#ifndef DEM_BONES_DEM_BONES
#define DEM_BONES_DEM_BONES

#include <Eigen/Dense>
#include <Eigen/Sparse>
#include <Eigen/StdVector>
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <set>
#include <stdexcept>
#include <string>
#include "ConvexLS.h"

#ifndef DEM_BONES_MAT_BLOCKS
#include "MatBlocks.h"
#define DEM_BONES_DEM_BONES_MAT_BLOCKS_UNDEFINED
#endif

namespace Dem
{

/** @mainpage Overview
	Main elements:
	- @ref DemBones : base class with the core solver using relative bone transformations DemBones::m
	- @ref DemBonesExt : extended class to handle hierarchical skeleton with local rotations/translations and bind matrices
	- DemBones/MatBlocks.h: macros to access sub-blocks of packing transformation/position matrices for convenience

	Include DemBones/DemBonesExt.h (or DemBones/DemBones.h) with optional DemBones/MatBlocks.h then follow these steps to use the library:
	-# Load required data in the base class:
		- Rest shapes: DemBones::u, DemBones::fv, DemBones::nV
		- Sequence: DemBones::v, DemBones::nF, DemBones::fStart, DemBones::subjectID, DemBones::nS
		- Number of bones DemBones::nB
	-# Load optional data in the base class:
		- Skinning weights DemBones::w and weights soft-lock DemBones::lockW
		- Bone transformations DemBones::m and bones hard-lock DemBones::lockM
	-# [@c optional] Set parameters in the base class: 
		- DemBones::nIters
		- DemBones::nInitIters
		- DemBones::nTransIters, DemBones::transAffine, DemBones::transAffineNorm
		- DemBones::nWeightsIters, DemBones::nnz, DemBones::weightsSmooth, DemBones::weightsSmoothStep, DemBones::weightEps
	-# [@c optional] Setup extended class:
		- Load data: DemBonesExt::parent, DemBonesExt::preMulInv, DemBonesExt::rotOrder, DemBonesExt::orient, DemBonesExt::bind
		- Set parameter DemBonesExt::bindUpdate
	-# [@c optional] Override callback functions (cb...) in the base class @ref DemBones
	-# Call decomposition function DemBones::compute(), DemBones::computeWeights(), DemBones::computeTranformations(), or DemBones::init()
	-# [@c optional] Get local transformations/bind poses with DemBonesExt::computeRTB() 
*/

/** @class DemBones DemBones.h "DemBones/DemBones.h"
	@brief Smooth skinning decomposition with rigid bones and sparse, convex weights
	
	@details Setup the required data, parameters, and call either compute(), computeWeights(), computeTranformations(), or init().
	
	Callback functions and read-only values can be used to report progress and stop on convergence: cbInitSplitBegin(), cbInitSplitEnd(), 
	cbIterBegin(), cbIterEnd(), cbWeightsBegin(), cbWeightsEnd(), cbTranformationsBegin(), cbTransformationsEnd(), cbTransformationsIterBegin(),
	cbTransformationsIterEnd(), cbWeightsIterBegin(), cbWeightsIterEnd(), rmse(), #iter, #iterTransformations, #iterWeights.

	@b _Scalar is the floating-point data type. @b _AniMeshScalar is the floating-point data type of mesh sequence #v.
*/
template<class _Scalar, class _AniMeshScalar>
class DemBones {
public: 
	EIGEN_MAKE_ALIGNED_OPERATOR_NEW

	using MatrixX=Eigen::Matrix<_Scalar, Eigen::Dynamic, Eigen::Dynamic>;
	using Matrix4=Eigen::Matrix<_Scalar, 4, 4>;
	using Matrix3=Eigen::Matrix<_Scalar, 3, 3>;
	using VectorX=Eigen::Matrix<_Scalar, Eigen::Dynamic, 1>;
	using Vector4=Eigen::Matrix<_Scalar, 4, 1>;
	using Vector3=Eigen::Matrix<_Scalar, 3, 1>;
	using SparseMatrix=Eigen::SparseMatrix<_Scalar>;
	using Triplet=Eigen::Triplet<_Scalar>;

	//! [@c parameter] Number of global iterations, @c default = 30
	int nIters;

	//! [@c parameter] Number of clustering update iterations in the initalization, @c default = 10
	int nInitIters;

	//! [@c parameter] Number of bone transformations update iterations per global iteration, @c default = 5
	int nTransIters;
	//! [@c parameter] Translations affinity soft constraint, @c default = 10.0
	_Scalar transAffine;
	//! [@c parameter] p-norm for bone translations affinity soft constraint, @c default = 4.0
	_Scalar transAffineNorm;
	
	//! [@c parameter] Number of weights update iterations per global iteration, @c default = 3
	int nWeightsIters;
	//! [@c parameter] Number of non-zero weights per vertex, @c default = 8
	int nnz;
	//! [@c parameter] Weights smoothness soft constraint, @c default = 1e-4
	_Scalar weightsSmooth;	
	//! [@c parameter] Step size for the weights smoothness soft constraint, @c default = 1.0
	_Scalar weightsSmoothStep;
	//! [@c parameter] Epsilon for weights solver, @c default = 1e-15
	_Scalar weightEps;
	
	/** @brief Constructor and setting default parameters
	*/
	DemBones():	nIters(30), nInitIters(10),
			nTransIters(5),	transAffine(_Scalar(10)), transAffineNorm(_Scalar(4)),
			nWeightsIters(3), nnz(8), weightsSmooth(_Scalar(1e-4)), weightsSmoothStep(_Scalar(1)),
			weightEps(_Scalar(1e-15)),
			iter(_iter), iterTransformations(_iterTransformations), iterWeights(_iterWeights) {
		clear();
	}
	
	//! Number of vertices, typically indexed by @p i
	int nV;
	//! Number of bones, typically indexed by @p j
	int nB;					
	//! Number of subjects, typically indexed by @p s
	int nS;		
	//! Number of total frames, typically indexed by @p k, #nF = #fStart(#nS)
	int nF;	

	//! Start frame indices, @c size = #nS+1, #fStart(@p s), #fStart(@p s+1) are data frames for subject @p s
	Eigen::VectorXi fStart;
	//! Subject index of the frame, @c size = #nF, #subjectID(@p k)=@p s, where #fStart(@p s) <= @p k < #fStart(<tt>s</tt>+1)
	Eigen::VectorXi subjectID;

	//! Geometry at the rest poses, @c size = [3*#nS, #nV], #u.@a col(@p i).@a segment(3*@p s, 3) is the rest pose of vertex @p i of subject @p s
	MatrixX u;

	//! Skinning weights, @c size = [#nB, #nV], #w.@a col(@p i) are the skinning weights of vertex @p i, #w(@p j, @p i) is the influence of bone @p j to vertex @p i
	SparseMatrix w;

	//! Skinning weights lock control, @c size = #nV, #lockW(@p i) is the amount of input skinning weights will be kept for vertex @p i, where 0 (no lock) <= #lockW(@p i) <= 1 (full lock)
	VectorX lockW;

	/** @brief Bone transformations, @c size = [4*#nF*4, 4*#nB], #m.@a blk4(@p k, @p j) is the 4*4 relative transformation matrix of bone @p j at frame @p k
		@details Note that the transformations are relative, that is #m.@a blk4(@p k, @p j) brings the global transformation of bone @p j from the rest pose to the pose at frame @p k.
	*/
	MatrixX m;

	//! Bone transformation lock control, @c size = #nB, #lockM(@p j) is the amount of input transformations will be kept for bone @p j, where #lockM(@p j) = 0 (no lock) or 1 (lock)
	Eigen::VectorXi lockM;

	//! Animated mesh sequence, @c size = [3*#nF, #nV], #v.@a col(@p i).@a segment(3*@p k, 3) is the position of vertex @p i at frame @p k
	Eigen::Matrix<_AniMeshScalar, Eigen::Dynamic, Eigen::Dynamic> v;
	
	//! Mesh topology, @c size=[<tt>number of polygons</tt>], #fv[@p p] is the vector of vertex indices of polygon @p p
	std::vector<std::vector<int>> fv;

	//! [<tt>zero indexed</tt>, <tt>read only</tt>] Current global iteration number that can be used for callback functions
	const int& iter;

	//! [<tt>zero indexed</tt>, <tt>read only</tt>] Current bone transformations update iteration number that can be used for callback functions
	const int& iterTransformations;

	//! [<tt>zero indexed</tt>, <tt>read only</tt>] Current weights update iteration number that can be used for callback functions
	const int& iterWeights;
	
	/** @brief Clear all data
	*/
	void clear() {
		nV=nB=nS=nF=0;
		fStart.resize(0);
		subjectID.resize(0);
		u.resize(0, 0);
		w.resize(0, 0);
		lockW.resize(0);
		m.resize(0, 0);
		lockM.resize(0);
		v.resize(0, 0);
		fv.resize(0);
		modelSize=-1;
		laplacian.resize(0, 0);
	}

	/** @brief Initialize missing skinning weights and/or bone transformations
		@details Depending on the status of #w and #m, this function will:
			- Both #w and #m are already set: do nothing
			- Only one in #w or #m is missing (zero size): initialize missing matrix, i.e. #w (or #m)
			- Both #w and #m are missing (zero size): initialize both with rigid skinning using approximately #nB bones, i.e. values of #w are 0 or 1.
			LBG-VQ clustering is peformed using mesh sequence #v, rest pose geometries #u and topology #fv.
			@b Note: as the initialization does not use exactly #nB bones, the value of #nB could be changed when both #w and #m are missing.
			
		This function is called at the begining of every compute update functions as a safeguard.
	*/
	void init() {
		if (modelSize<0) modelSize=sqrt((u-(u.rowwise().sum()/nV).replicate(1, nV)).squaredNorm()/nV/nS);
		if (laplacian.cols()!=nV) computeSmoothSolver();

		if (((int)w.rows()!=nB)||((int)w.cols()!=nV)) { //No skinning weight
			if (((int)m.rows()!=nF*4)||((int)m.cols()!=nB*4)) { //No transformation
				int targetNB=nB;
				//LBG-VQ
				nB=1;
				label=Eigen::VectorXi::Zero(nV);
				computeTransFromLabel();

				bool cont=true;
				while (cont) {
					cbInitSplitBegin();
					int prev=nB;
					split(targetNB, 3);
					for (int rep=0; rep<nInitIters; rep++) {
						computeTransFromLabel();
						computeLabel();
						pruneBones(3);
					}
					cont=(nB<targetNB)&&(nB>prev);
					cbInitSplitEnd();
				}
				lockM=Eigen::VectorXi::Zero(nB);
				labelToWeights();
			} else initWeights(); //Has transformations
		} else { //Has skinning weights
			if (((int)m.rows()!=nF*4)||((int)m.cols()!=nB*4)) { //No transformation
				m=Matrix4::Identity().replicate(nF, nB);
				lockM=Eigen::VectorXi::Zero(nB);
			}
		}

		if (lockW.size()!=nV) lockW=VectorX::Zero(nV);
		if (lockM.size()!=nB) lockM=Eigen::VectorXi::Zero(nB);
	}

	/** @brief Update bone transformations by running #nTransIters iterations with #transAffine and #transAffineNorm regularizers
		@details Required input data:
			- Rest shapes: #u, #fv, #nV
			- Sequence: #v, #nF, #fStart, #subjectID, #nS
			- Number of bones: #nB

		Optional input data:
			- Skinning weights: #w, #lockW
			- Bone transformations: #m, #lockM

		Output: #m. Missing #w and/or #m (with zero size) will be initialized by init().
	*/
	void computeTranformations() {
		if (nTransIters==0) return;

		init();
		cbTranformationsBegin();

		compute_vuT();
		compute_uuT();

		for (_iterTransformations=0; _iterTransformations<nTransIters; _iterTransformations++) {
			cbTransformationsIterBegin();
			#pragma omp parallel for
			for (int k=0; k<nF; k++)
				for (int j=0; j<nB; j++) 
					if (lockM(j)==0) {
						Matrix4 qpT=vuT.blk4(k, j);
						for (int it=uuT.outerIdx(j); it<uuT.outerIdx(j+1); it++)
							if (uuT.innerIdx(it)!=j) qpT-=m.blk4(k, uuT.innerIdx(it))*uuT.val.blk4(subjectID(k), it);
						qpT2m(qpT, k, j);
					}
			if (cbTransformationsIterEnd()) return;
		}
		
		cbTransformationsEnd();
	}

	/** @brief Update skinning weights by running #nWeightsIters iterations with #weightsSmooth and #weightsSmoothStep regularizers
		@details Required input data:
			- Rest shapes: #u, #fv, #nV
			- Sequence: #v, #nF, #fStart, #subjectID, #nS
			- Number of bones: #nB

		Optional input data:
			- Skinning weights: #w, #lockW
			- Bone transformations: #m, #lockM

		Output: #w. Missing #w and/or #m (with zero size) will be initialized by init().

	*/
	void computeWeights() {
		if (nWeightsIters==0) return;
		
		init();
		cbWeightsBegin();
		
		compute_mTm();

		aTb=MatrixX::Zero(nB, nV);
		wSolver.init(nnz);
		std::vector<Triplet, Eigen::aligned_allocator<Triplet>> trip;
		trip.reserve(nV*nnz);

		for (_iterWeights=0; _iterWeights<nWeightsIters; _iterWeights++) {
			cbWeightsIterBegin();

			compute_ws();
			compute_aTb();

			double reg_scale=pow(modelSize, 2)*nF;

			trip.clear();
			#pragma omp parallel for
			for (int i=0; i<nV; i++) {
				MatrixX aTai;
				compute_aTa(i, aTai);
				aTai=(1-lockW(i))*(aTai/reg_scale+weightsSmooth*MatrixX::Identity(nB, nB))+lockW(i)*MatrixX::Identity(nB, nB);
				VectorX aTbi=(1-lockW(i))*(aTb.col(i)/reg_scale+weightsSmooth*ws.col(i))+lockW(i)*w.col(i);

				VectorX x=(1-lockW(i))*ws.col(i)+lockW(i)*w.col(i);
				Eigen::ArrayXi idx=Eigen::ArrayXi::LinSpaced(nB, 0, nB-1);
				std::sort(idx.data(), idx.data()+nB, [&x](int i1, int i2) { return x(i1)>x(i2); });
				int nnzi=std::min(nnz, nB);
				while (x(idx(nnzi-1))<weightEps) nnzi--;

				VectorX x0=w.col(i).toDense().cwiseMax(0.0);
				x=indexing_vector(x0, idx.head(nnzi));
				_Scalar s=x.sum();
				if (s>_Scalar(0.1)) x/=s; else x=VectorX::Constant(nnzi, _Scalar(1)/nnzi);

				wSolver.solve(indexing_row_col(aTai, idx.head(nnzi), idx.head(nnzi)), indexing_vector(aTbi, idx.head(nnzi)), x, true, true);

				#pragma omp critical
				for (int j=0; j<nnzi; j++)
					if (x(j)!=0) trip.push_back(Triplet(idx[j], i, x(j)));
			}

			w.resize(nB, nV);
			w.setFromTriplets(trip.begin(), trip.end());
			
			if (cbWeightsIterEnd()) return;
		}
		
		cbWeightsEnd();
	}

	/** @brief Skinning decomposition by #nIters iterations of alternative updating weights and bone transformations
		@details Required input data:
			- Rest shapes: #u, #fv, #nV
			- Sequence: #v, #nF, #fStart, #subjectID, #nS
			- Number of bones: #nB

		Optional input data:
			- Skinning weights: #w
			- Bone transformations: #m

		Output: #w, #m. Missing #w and/or #m (with zero size) will be initialized by init().
	*/
	void compute() {
		init();

		for (_iter=0; _iter<nIters; _iter++) {
			cbIterBegin();
			computeTranformations();
			computeWeights();
			if (cbIterEnd()) break;
		}
	}

	/** @brief Observed-data energy and its parts

		@details Result of observedEnergy(): #data is @f$ D @f$, #rotation is @f$\lambda_R T_R@f$, #translation
		is @f$\lambda_T T_T@f$, #total is @f$D+\lambda_R T_R+\lambda_T T_T@f$, and #rmse is
		@f$\sqrt{D/\sum confidence}@f$ (0 when there are no observed entries).
	*/
	struct ObservedEnergyResult {
		//! Observed data term D
		_Scalar data;
		//! Rotation temporal term lambdaR*TR
		_Scalar rotation;
		//! Translation temporal term lambdaT*TT
		_Scalar translation;
		//! Total E = data+rotation+translation
		_Scalar total;
		//! sqrt(data / sum(confidence)), or 0 if sum(confidence)==0
		_Scalar rmse;
	};

	/** @brief Evaluate the complete observed-data objective at the current #w and #m

		@details The objective is @f$E=D+\lambda_R T_R+\lambda_T T_T@f$ with the data term D of
		observedEnergy() and, for every subject and every interior frame @p k,
		@f{eqnarray*}{
			h_0 &=& times(k)-times(k-1),\\ h_1 &=& times(k+1)-times(k),\\ q&=&(h_0+h_1)/2,\\
			a_k(A) &=& \left((A(k+1)-A(k))/h_1-(A(k)-A(k-1))/h_0\right)/q .
		@f}
		Then @f$T_R=\sum_{k,j}q\,\|a_k(R_j)\|_F^2@f$ and @f$T_T=\sum_{k,j}q\,\|a_k(t_j)\|^2@f$.
		Differences of R are taken on the full 3x3 matrices, not on Euler angles or quaternion
		components. Subjects with fewer than three frames have no temporal term and temporal
		differences never cross #fStart. Missing observations and the values of #v at missing
		entries are ignored.

		@param[in] confidence is the nF*nV observation confidence matrix
		@param[in] times is the strictly increasing per-subject frame time vector of size #nF
		@param[in] lambdaR is the non-negative rotation temporal weight
		@param[in] lambdaT is the non-negative translation temporal weight
		@return the energy result
	*/
	ObservedEnergyResult observedEnergy(const MatrixX& confidence, const VectorX& times, _Scalar lambdaR, _Scalar lambdaT) {
		observedValidate(confidence, times, lambdaR, lambdaT, true);
		_Scalar d=observedDataTerm(m, w, confidence);
		_Scalar tr=0, tt=0;
		#pragma omp parallel for reduction(+:tr,tt)
		for (int s=0; s<nS; s++) {
			int f0=fStart(s), f1=fStart(s+1);
			for (int k=f0+1; k<f1-1; k++) {
				_Scalar h0=times(k)-times(k-1);
				_Scalar h1=times(k+1)-times(k);
				_Scalar q=(h0+h1)/2;
				_Scalar coeff=q/(q*q);
				for (int j=0; j<nB; j++) {
					Matrix3 dr=(m.rotMat(k+1, j)-m.rotMat(k, j))/h1-(m.rotMat(k, j)-m.rotMat(k-1, j))/h0;
					Vector3 dt=(m.transVec(k+1, j)-m.transVec(k, j))/h1-(m.transVec(k, j)-m.transVec(k-1, j))/h0;
					tr+=coeff*dr.squaredNorm();
					tt+=coeff*dt.squaredNorm();
				}
			}
		}

		_Scalar csum=confidence.sum();
		ObservedEnergyResult r;
		r.data=d;
		r.rotation=lambdaR*tr;
		r.translation=lambdaT*tt;
		r.total=d+r.rotation+r.translation;
		r.rmse=(csum>_Scalar(0)) ? std::sqrt(d/csum) : _Scalar(0);
		return r;
	}

	/** @brief Alternating fit of skinning weights and rigid bone transformations to partially observed data

		@details This entry point reuses the #u, #v, #w, #m, #fv, #fStart and #subjectID layouts but
		requires #w of size [#nB,#nV] and #m of size [4*#nF,4*#nB] to be provided on input; no
		clustering initialization is performed. #confidence is a nF*nV matrix with finite entries
		in [0,1]: a positive entry is the observation weight of that frame/vertex, 0 marks a missing
		observation. The #v entries at missing observations may be NaN or any placeholder and are
		never read, copied into a zero-filled sample, or used by the fit. The three coordinates
		and all of #u must be finite at positive confidence; #times has one finite, strictly
		non-decreasing (in fact strictly increasing) time per subject frame, and two subjects may
		restart at the same time. Temporal differences never cross #fStart and a subject with fewer
		than three frames has no temporal term.

		Each sub-iteration of #nTransIters solves for rotation and translation increments jointly
		over all frames and subjects, considering the observed data term, the temporal
		regularizers and locked bones at once; each sub-iteration of #nWeightsIters solves the
		per-vertex simplex-constrained weighted least squares with the same #confidence. #nnz
		limits the number of non-zero weights, #lockM (0/1) freezes the input transformations, and
		#lockW (0/1) freezes the input weights. A vertex whose observations are all missing keeps
		its input weights. Accepted sub-iterations never increase the complete objective and
		callbacks observe the committed state; #nIters bounds the number of alternations.
		#transAffine, #weightsSmooth and #weightsSmoothStep are not used by this objective.

		Invalid parameters, sizes, grouping, initial weights, lock values or initial rigid
		transformations are reported with std::invalid_argument before #w, #m or callbacks are
		touched.
	*/
	void computeObserved(const MatrixX& confidence, const VectorX& times, _Scalar lambdaR, _Scalar lambdaT) {
		observedValidate(confidence, times, lambdaR, lambdaT, true);

		for (_iter=0; _iter<nIters; _iter++) {
			cbIterBegin();
			if (nTransIters>0) {
				if (computeObservedTranformations(confidence, times, lambdaR, lambdaT)) return;
			}
			if (nWeightsIters>0) {
				if (computeObservedWeights(confidence)) return;
			}
			if (cbIterEnd()) break;
		}
	}

	//! @return Root mean squared reconstruction error
	_Scalar rmse() {
		_Scalar e=0;
		#pragma omp parallel for
		for (int i=0; i<nV; i++) {
			_Scalar ei=0;
			Matrix4 mki;
			for (int k=0; k<nF; k++) {
				mki.setZero();
				for (typename SparseMatrix::InnerIterator it(w, i); it; ++it) mki+=it.value()*m.blk4(k, it.row());
				ei+=(mki.template topLeftCorner<3, 3>()*u.vec3(subjectID(k), i)+mki.template topRightCorner<3, 1>()-v.vec3(k, i).template cast<_Scalar>()).squaredNorm();
			}
			#pragma omp atomic
			e+=ei;
		}
		return std::sqrt(e/nF/nV);
	}

	//! Callback function invoked before each spliting of bone clusters in initialization
	virtual void cbInitSplitBegin() {}
	//! Callback function invoked after each spliting of bone clusters in initialization
	virtual void cbInitSplitEnd() {}

	//! Callback function invoked before each global iteration update
	virtual void cbIterBegin() {}
	//! Callback function invoked after each global iteration update, stop iteration if return true
	virtual bool cbIterEnd() { return false; }

	//! Callback function invoked before each skinning weights update
	virtual void cbWeightsBegin() {}
	//! Callback function invoked after each skinning weights update
	virtual void cbWeightsEnd() {}

	//! Callback function invoked before each bone transformations update
	virtual void cbTranformationsBegin() {}
	//! Callback function invoked after each bone transformations update
	virtual void cbTransformationsEnd() {}

	//! Callback function invoked before each local bone transformations update iteration
	virtual void cbTransformationsIterBegin() {}
	//! Callback function invoked after each local bone transformations update iteration, stop iteration if return true
	virtual bool cbTransformationsIterEnd() { return false; }

	//! Callback function invoked before each local weights update iteration
	virtual void cbWeightsIterBegin() {}
	//! Callback function invoked after each local weights update iteration, stop iteration if return true
	virtual bool cbWeightsIterEnd() { return false; }

private:
	int _iter, _iterTransformations, _iterWeights;

	using Matrix6=Eigen::Matrix<_Scalar, 6, 6>;
	using Vector6=Eigen::Matrix<_Scalar, 6, 1>;
	using Matrix9=Eigen::Matrix<_Scalar, 9, 9>;
	using Vector9=Eigen::Matrix<_Scalar, 9, 1>;
	using Matrix93=Eigen::Matrix<_Scalar, 9, 3>;
	using Matrix36=Eigen::Matrix<_Scalar, 3, 6>;
	using Matrix39=Eigen::Matrix<_Scalar, 3, 9>;

	static bool observedFinite(_Scalar x) { return std::isfinite((double)x); }

	_Scalar observedLockW(int i) const { return ((int)lockW.size()==nV) ? lockW(i) : _Scalar(0); }
	int observedLockM(int j) const { return ((int)lockM.size()==nB) ? lockM(j) : 0; }

	static Matrix3 observedSkew(const Vector3& a) {
		Matrix3 K;
		K << _Scalar(0), -a(2), a(1),
			 a(2), _Scalar(0), -a(0),
			 -a(1), a(0), _Scalar(0);
		return K;
	}

	/** Rotation direction [omega]*R expressed in a 3-dimensional basis, used to vectorize dR */
	static Matrix93 observedRotationBasis(const Matrix3& R) {
		Matrix93 M;
		for (int c=0; c<3; c++) {
			Vector3 e=Vector3::Zero();
			e(c)=_Scalar(1);
			Matrix3 K=observedSkew(e)*R;
			M.col(c)=Eigen::Map<const Vector9>(K.data());
		}
		return M;
	}

	static Vector9 observedVec9(const Matrix3& A) {
		return Eigen::Map<const Vector9>(A.data());
	}

	/** Proper rotation exp([omega]) */
	static Matrix3 observedExpSO3(const Vector3& omega) {
		_Scalar angle=omega.norm();
		if (angle<_Scalar(1e-14)) return Matrix3::Identity();
		Eigen::AngleAxis<_Scalar> aa(angle, omega/angle);
		return aa.toRotationMatrix();
	}

	/** Validate structure shared by observedEnergy()/computeObserved(); throws before touching w/m */
	void observedValidate(const MatrixX& confidence, const VectorX& times, _Scalar lambdaR, _Scalar lambdaT, bool requirePrepared) const {
		if (nV<=0 || nB<=0 || nS<=0 || nF<=0)
			throw std::invalid_argument("DemBones: invalid nV/nB/nS/nF");
		if (nIters<0 || nTransIters<0 || nWeightsIters<0)
			throw std::invalid_argument("DemBones: invalid iteration count");
		if (nnz<=0)
			throw std::invalid_argument("DemBones: invalid nnz");

		if ((int)fStart.size()<nS+1)
			throw std::invalid_argument("DemBones: fStart size");
		if (fStart(0)!=0 || fStart(nS)!=nF)
			throw std::invalid_argument("DemBones: fStart range");
		for (int s=0; s<nS; s++)
			if (fStart(s+1)<=fStart(s))
				throw std::invalid_argument("DemBones: fStart not increasing");

		if ((int)subjectID.size()<nF)
			throw std::invalid_argument("DemBones: subjectID size");
		for (int k=0; k<nF; k++) {
			int s=subjectID(k);
			if (s<0 || s>=nS || k<fStart(s) || k>=fStart(s+1))
				throw std::invalid_argument("DemBones: subjectID grouping");
		}

		if (!observedFinite(lambdaR) || !observedFinite(lambdaT) || lambdaR<_Scalar(0) || lambdaT<_Scalar(0))
			throw std::invalid_argument("DemBones: invalid lambdaR/lambdaT");

		if ((int)u.rows()<3*nS || (int)u.cols()<nV)
			throw std::invalid_argument("DemBones: u size");
		for (int s=0; s<nS; s++)
			for (int i=0; i<nV; i++)
				for (int c=0; c<3; c++)
					if (!observedFinite(u(3*s+c, i)))
						throw std::invalid_argument("DemBones: non-finite u");

		if ((int)v.rows()<3*nF || (int)v.cols()<nV)
			throw std::invalid_argument("DemBones: v size");

		if ((int)confidence.rows()!=nF || (int)confidence.cols()!=nV)
			throw std::invalid_argument("DemBones: confidence size");
		for (int k=0; k<nF; k++)
			for (int i=0; i<nV; i++) {
				_Scalar c=confidence(k, i);
				if (!observedFinite(c) || c<_Scalar(0) || c>_Scalar(1))
					throw std::invalid_argument("DemBones: confidence value");
			}

		if ((int)times.size()!=nF)
			throw std::invalid_argument("DemBones: times size");
		for (int s=0; s<nS; s++) {
			for (int k=fStart(s); k<fStart(s+1); k++) {
				_Scalar t=times(k);
				if (!observedFinite(t))
					throw std::invalid_argument("DemBones: non-finite time");
				if (k>fStart(s) && !(t>times(k-1)))
					throw std::invalid_argument("DemBones: times not strictly increasing");
			}
		}

		for (int k=0; k<nF; k++)
			for (int i=0; i<nV; i++)
				if (confidence(k, i)>_Scalar(0))
					for (int c=0; c<3; c++)
						if (!observedFinite((_Scalar)v(3*k+c, i)))
							throw std::invalid_argument("DemBones: non-finite observed v");

		if (!requirePrepared) return;

		if ((int)w.rows()!=nB || (int)w.cols()!=nV)
			throw std::invalid_argument("DemBones: w size");
		if ((int)m.rows()!=nF*4 || (int)m.cols()!=nB*4)
			throw std::invalid_argument("DemBones: m size");
		if (lockW.size()!=0 && (int)lockW.size()!=nV)
			throw std::invalid_argument("DemBones: lockW size");
		if (lockM.size()!=0 && (int)lockM.size()!=nB)
			throw std::invalid_argument("DemBones: lockM size");
		for (int i=0; i<(int)lockW.size(); i++)
			if (!(lockW(i)==_Scalar(0) || lockW(i)==_Scalar(1)))
				throw std::invalid_argument("DemBones: lockW must be 0/1");
		for (int j=0; j<(int)lockM.size(); j++)
			if (lockM(j)!=0 && lockM(j)!=1)
				throw std::invalid_argument("DemBones: lockM must be 0/1");

		for (int i=0; i<nV; i++) {
			_Scalar sum=0;
			for (typename SparseMatrix::InnerIterator it(w, i); it; ++it) {
				_Scalar val=it.value();
				if (!observedFinite(val) || val<_Scalar(-1e-12))
					throw std::invalid_argument("DemBones: invalid initial weight");
				if (val>_Scalar(0)) sum+=val;
			}
			if (std::abs((double)(sum-_Scalar(1)))>1e-8)
				throw std::invalid_argument("DemBones: initial weights not normalized");
		}

		for (int k=0; k<nF; k++)
			for (int j=0; j<nB; j++) {
				Matrix3 R=m.template block<3, 3>(4*k, 4*j);
				Matrix3 gram=R.transpose()*R-Matrix3::Identity();
				if (std::abs((double)gram.cwiseAbs().maxCoeff())>1e-8)
					throw std::invalid_argument("DemBones: initial rotation not orthonormal");
				if (std::abs((double)(R.determinant()-_Scalar(1)))>1e-8)
					throw std::invalid_argument("DemBones: initial rotation not proper");
				Vector4 bottom=m.template block<1, 4>(4*k+3, 4*j).transpose();
				if (std::abs((double)bottom(0))>1e-8 || std::abs((double)bottom(1))>1e-8 ||
					std::abs((double)bottom(2))>1e-8 || std::abs((double)(bottom(3)-_Scalar(1)))>1e-8)
					throw std::invalid_argument("DemBones: initial transformation bottom row");
			}
	}

	/** D = sum confidence ||prediction - v||^2, skipping missing entries */
	_Scalar observedDataTerm(const MatrixX& mm, const SparseMatrix& ww, const MatrixX& confidence) const {
		_Scalar e=0;
		for (int i=0; i<nV; i++) {
			for (int k=0; k<nF; k++) {
				_Scalar c=confidence(k, i);
				if (c<=_Scalar(0)) continue;
				int s=subjectID(k);
				Vector3 p=Vector3::Zero();
				for (typename SparseMatrix::InnerIterator jt(ww, i); jt; ++jt) {
					int j=jt.row();
					p+=jt.value()*(mm.template block<3, 3>(4*k, 4*j)*u.vec3(s, i)+mm.template block<3, 1>(4*k, 4*j+3));
				}
				Vector3 vv=v.vec3(k, i).template cast<_Scalar>();
				e+=c*(p-vv).squaredNorm();
			}
		}
		return e;
	}

	/** Full E = D + lambdaR*TR + lambdaT*TT at the given m/w (all missing entries skipped) */
	void observedEnergyParts(const MatrixX& mm, const SparseMatrix& ww, const MatrixX& confidence,
			const VectorX& times, _Scalar lambdaR, _Scalar lambdaT,
			_Scalar& data, _Scalar& rotation, _Scalar& translation) const {
		data=observedDataTerm(mm, ww, confidence);
		rotation=translation=_Scalar(0);
		for (int s=0; s<nS; s++) {
			int f0=fStart(s), f1=fStart(s+1);
			for (int k=f0+1; k<f1-1; k++) {
				_Scalar h0=times(k)-times(k-1);
				_Scalar h1=times(k+1)-times(k);
				_Scalar q=(h0+h1)/_Scalar(2);
				_Scalar cm=_Scalar(1)/h0;
				_Scalar c0=-(_Scalar(1)/h0+_Scalar(1)/h1);
				_Scalar cp=_Scalar(1)/h1;
				_Scalar invq=_Scalar(1)/q;
				for (int j=0; j<nB; j++) {
					Matrix3 Rm=mm.template block<3, 3>(4*(k-1), 4*j);
					Matrix3 R0=mm.template block<3, 3>(4*k, 4*j);
					Matrix3 Rp=mm.template block<3, 3>(4*(k+1), 4*j);
					Matrix3 G=(cm*Rm+c0*R0+cp*Rp);
					Vector3 tm=mm.template block<3, 1>(4*(k-1), 4*j+3);
					Vector3 t0=mm.template block<3, 1>(4*k, 4*j+3);
					Vector3 tp=mm.template block<3, 1>(4*(k+1), 4*j+3);
					Vector3 Gt=(cm*tm+c0*t0+cp*tp);
					rotation+=lambdaR*invq*G.squaredNorm();
					translation+=lambdaT*invq*Gt.squaredNorm();
				}
			}
		}
	}

	_Scalar observedEnergyTotal(const MatrixX& mm, const SparseMatrix& ww, const MatrixX& confidence,
			const VectorX& times, _Scalar lambdaR, _Scalar lambdaT) const {
		_Scalar d, r, t;
		observedEnergyParts(mm, ww, confidence, times, lambdaR, lambdaT, d, r, t);
		return d+r+t;
	}

	/** pred.vec3(k,i) = sum_j w(j,i)*(R(k,j)*u(subjectID(k),i)+t(k,j)) */
	void observedPrediction(const MatrixX& mm, const SparseMatrix& ww, MatrixX& pred) const {
		pred.resize(3*nF, nV);
		for (int k=0; k<nF; k++) {
			int s=subjectID(k);
			for (int i=0; i<nV; i++) {
				Vector3 p=Vector3::Zero();
				for (typename SparseMatrix::InnerIterator it(ww, i); it; ++it) {
					int j=it.row();
					p+=it.value()*(mm.template block<3, 3>(4*k, 4*j)*u.vec3(s, i)+mm.template block<3, 1>(4*k, 4*j+3));
				}
				pred.vec3(k, i)=p;
			}
		}
	}

	/** Solve a block pentadiagonal system with 6x6 blocks: D diagonal, U1[i]=A(i,i+1),
		U2[i]=A(i,i+2), L1[i]=A(i,i-1), L2[i]=A(i,i-2). L1/L2 are modified in place. */
	static void observedSolveBanded(std::vector<Matrix6, Eigen::aligned_allocator<Matrix6>>& D,
			std::vector<Matrix6, Eigen::aligned_allocator<Matrix6>>& L1,
			std::vector<Matrix6, Eigen::aligned_allocator<Matrix6>>& U1,
			std::vector<Matrix6, Eigen::aligned_allocator<Matrix6>>& L2,
			std::vector<Matrix6, Eigen::aligned_allocator<Matrix6>>& U2,
			std::vector<Vector6, Eigen::aligned_allocator<Vector6>>& b,
			std::vector<Vector6, Eigen::aligned_allocator<Vector6>>& x) {
		int n=(int)D.size();
		x.resize(n);
		if (n==0) return;
		for (int i=0; i<n; i++) {
			Eigen::FullPivLU<Matrix6> lu(D[i]);
			Vector6 z=lu.solve(b[i]);
			if (i+1<n) {
				Matrix6 Y1=lu.solve(U1[i]);
				D[i+1]-=L1[i+1]*Y1;
				if (i+1<n) U1[i+1]-=L1[i+1]*lu.solve(U2[i]);
				b[i+1]-=L1[i+1]*z;
			}
			if (i+2<n) {
				Matrix6 Y2=lu.solve(U2[i]);
				L1[i+2]-=L2[i+2]*lu.solve(U1[i]);
				D[i+2]-=L2[i+2]*Y2;
				b[i+2]-=L2[i+2]*z;
			}
		}
		x[n-1]=Eigen::FullPivLU<Matrix6>(D[n-1]).solve(b[n-1]);
		if (n>1) x[n-2]=Eigen::FullPivLU<Matrix6>(D[n-2]).solve(b[n-2]-U1[n-2]*x[n-1]);
		for (int i=n-3; i>=0; i--)
			x[i]=Eigen::FullPivLU<Matrix6>(D[i]).solve(b[i]-U1[i]*x[i+1]-U2[i]*x[i+2]);
	}

	/** One accepted Gauss-Newton decrease step for m over data+temporal with locked bones held */
	void observedTransformStep(const MatrixX& confidence, const VectorX& times, _Scalar lambdaR, _Scalar lambdaT) {
		MatrixX pred;
		observedPrediction(m, w, pred);

		std::vector<Vector6, Eigen::aligned_allocator<Vector6>> inc((size_t)nF*nB);
		for (size_t i=0; i<inc.size(); i++) inc[i].setZero();

		for (int s=0; s<nS; s++) {
			int f0=fStart(s), f1=fStart(s+1);
			int N=f1-f0;
			if (N<=0) continue;

			for (int j=0; j<nB; j++) {
				if (observedLockM(j)!=0) continue;

				std::vector<Matrix6, Eigen::aligned_allocator<Matrix6>> D(N), L1(N), U1(N), L2(N), U2(N);
				std::vector<Vector6, Eigen::aligned_allocator<Vector6>> b(N);
				for (int r=0; r<N; r++) { D[r].setZero(); L1[r].setZero(); U1[r].setZero(); L2[r].setZero(); U2[r].setZero(); b[r].setZero(); }

				for (int k=f0; k<f1; k++) {
					int row=k-f0;
					Matrix3 Rk=m.template block<3, 3>(4*k, 4*j);
					for (int i=0; i<nV; i++) {
						_Scalar c=confidence(k, i);
						if (c<=_Scalar(0)) continue;
						_Scalar wj=w.coeff(j, i);
						if (wj<=_Scalar(0)) continue;
						Vector3 uv=u.vec3(s, i);
						Vector3 a=Rk*uv;
						Matrix36 J;
						J.template block<3, 3>(0, 0)=-observedSkew(a);
						J.template block<3, 3>(0, 3)=Matrix3::Identity();
						Vector3 rr=pred.vec3(k, i)-v.vec3(k, i).template cast<_Scalar>();
						Matrix6 H=(c*wj*wj)*(J.transpose()*J);
						Vector6 g=-(c*wj)*(J.transpose()*rr);
						D[row]+=H;
						b[row]+=g;
					}
				}

				for (int k=f0+1; k<f1-1; k++) {
					_Scalar h0=times(k)-times(k-1);
					_Scalar h1=times(k+1)-times(k);
					_Scalar q=(h0+h1)/_Scalar(2);
					_Scalar cm=_Scalar(1)/h0, c0=-(_Scalar(1)/h0+_Scalar(1)/h1), cp=_Scalar(1)/h1;
					_Scalar wR=lambdaR/q, wT=lambdaT/q;

					// E_t = q||a_k||^2 = (1/q)||cm*R(k-1)+c0*R(k)+cp*R(k+1)||_F^2. Gauss-Newton:
					// residual a_k with Jacobian (1/q) times the stencil acting on the increments.
					Matrix3 Rm=m.template block<3, 3>(4*(k-1), 4*j);
					Matrix3 R0=m.template block<3, 3>(4*k, 4*j);
					Matrix3 Rp=m.template block<3, 3>(4*(k+1), 4*j);
					Matrix93 Mm=observedRotationBasis(Rm), M0=observedRotationBasis(R0), Mp=observedRotationBasis(Rp);
					Matrix3 Gm=(cm*Rm+c0*R0+cp*Rp)/q;
					Matrix9 Jr;
					Jr.template block<9, 3>(0, 0)=(cm/q)*Mm;
					Jr.template block<9, 3>(0, 3)=(c0/q)*M0;
					Jr.template block<9, 3>(0, 6)=(cp/q)*Mp;
					Matrix9 Hr=q*lambdaR*(Jr.transpose()*Jr);
					Vector9 ghr=-q*lambdaR*(Jr.transpose()*observedVec9(Gm));

					Vector3 tgm=m.template block<3, 1>(4*(k-1), 4*j+3);
					Vector3 tg0=m.template block<3, 1>(4*k, 4*j+3);
					Vector3 tgp=m.template block<3, 1>(4*(k+1), 4*j+3);
					Vector3 Gt=(cm*tgm+c0*tg0+cp*tgp)/q;
					Matrix39 Jt;
					Jt.template block<3, 3>(0, 0)=(cm/q)*Matrix3::Identity();
					Jt.template block<3, 3>(0, 3)=(c0/q)*Matrix3::Identity();
					Jt.template block<3, 3>(0, 6)=(cp/q)*Matrix3::Identity();
					Matrix9 Ht=q*lambdaT*(Jt.transpose()*Jt);
					Vector9 ght=-q*lambdaT*(Jt.transpose()*Gt);

					for (int ai=0; ai<3; ai++) {
						int p=k-1+ai;
						int rp=p-f0;
						b[rp].template head<3>()+=ghr.template segment<3>(3*ai);
						b[rp].template tail<3>()+=ght.template segment<3>(3*ai);
					}

					for (int ai=0; ai<3; ai++)
						for (int bi=0; bi<3; bi++) {
							int pp=k-1+ai, qq=k-1+bi;
							for (int r=0; r<3; r++)
								for (int c=0; c<3; c++) {
									_Scalar hr=Hr(3*ai+r, 3*bi+c); // already scaled by lambdaR
									_Scalar ht=Ht(3*ai+r, 3*bi+c); // already scaled by lambdaT
									if (pp==qq) { D[pp-f0](r, c)+=hr; D[pp-f0](3+r, 3+c)+=ht; }
									else if (qq==pp-1) { L1[pp-f0](r, c)+=hr; L1[pp-f0](3+r, 3+c)+=ht; }
									else if (qq==pp+1) { U1[pp-f0](r, c)+=hr; U1[pp-f0](3+r, 3+c)+=ht; }
									else if (qq==pp-2) { L2[pp-f0](r, c)+=hr; L2[pp-f0](3+r, 3+c)+=ht; }
									else if (qq==pp+2) { U2[pp-f0](r, c)+=hr; U2[pp-f0](3+r, 3+c)+=ht; }
								}
						}
				}

				_Scalar maxDiag=0;
				for (int r=0; r<N; r++) {
					maxDiag=std::max(maxDiag, D[r].cwiseAbs().maxCoeff());
					maxDiag=std::max(maxDiag, L1[r].cwiseAbs().maxCoeff());
					maxDiag=std::max(maxDiag, U1[r].cwiseAbs().maxCoeff());
					maxDiag=std::max(maxDiag, L2[r].cwiseAbs().maxCoeff());
					maxDiag=std::max(maxDiag, U2[r].cwiseAbs().maxCoeff());
				}
				_Scalar damp=_Scalar(1e-12)*std::max(_Scalar(1), maxDiag);
				for (int r=0; r<N; r++) D[r].diagonal().array()+=damp;

				std::vector<Vector6, Eigen::aligned_allocator<Vector6>> x;
				observedSolveBanded(D, L1, U1, L2, U2, b, x);
				for (int r=0; r<N; r++) {
					Vector6 d=x[r];
					for (int c=0; c<6; c++) if (!observedFinite(d(c))) d(c)=_Scalar(0);
					inc[(size_t)(f0+r)*nB+j]=d;
				}
			}
		}

		_Scalar ecur=observedEnergyTotal(m, w, confidence, times, lambdaR, lambdaT);
		_Scalar step=_Scalar(1);
		for (int trial=0; trial<24; trial++) {
			MatrixX cand=m;
			for (int k=0; k<nF; k++)
				for (int j=0; j<nB; j++) {
					if (observedLockM(j)!=0) continue;
					Vector6 d=inc[(size_t)k*nB+j];
					if (d.norm()==_Scalar(0)) continue;
					Matrix3 dR=observedExpSO3(step*d.template head<3>());
					cand.template block<3, 3>(4*k, 4*j)=dR*m.template block<3, 3>(4*k, 4*j);
					cand.template block<3, 1>(4*k, 4*j+3)=m.template block<3, 1>(4*k, 4*j+3)+step*d.template tail<3>();
				}
			_Scalar ecand=observedEnergyTotal(cand, w, confidence, times, lambdaR, lambdaT);
			if (observedFinite(ecand) && ecand<=ecur+_Scalar(1e-12)*(_Scalar(1)+std::abs(ecur))) {
				m=cand;
				return;
			}
			step/=_Scalar(2);
		}
	}

	/** One accepted per-vertex simplex constrained weighted least squares step for w */
	void observedWeightStep(const MatrixX& confidence) {
		wSolver.init(nB);
		std::vector<Triplet, Eigen::aligned_allocator<Triplet>> trip;
		trip.reserve((size_t)nV*nnz);

		for (int i=0; i<nV; i++) {
			VectorX x0=VectorX::Zero(nB);
			for (typename SparseMatrix::InnerIterator it(w, i); it; ++it) x0(it.row())=it.value();

			bool observed=false;
			for (int k=0; k<nF; k++) if (confidence(k, i)>_Scalar(0)) { observed=true; break; }

			if (observedLockW(i)!=_Scalar(0) || !observed) {
				for (int j=0; j<nB; j++) if (x0(j)>_Scalar(0)) trip.push_back(Triplet(j, i, x0(j)));
				continue;
			}

			MatrixX H=MatrixX::Zero(nB, nB);
			VectorX rhs=VectorX::Zero(nB);
			_Scalar cbb=0;
			for (int k=0; k<nF; k++) {
				_Scalar c=confidence(k, i);
				if (c<=_Scalar(0)) continue;
				int s=subjectID(k);
				Vector3 uv=u.vec3(s, i);
				Vector3 vv=v.vec3(k, i).template cast<_Scalar>();
				MatrixX Y(3, nB);
				for (int j=0; j<nB; j++)
					Y.col(j)=m.template block<3, 3>(4*k, 4*j)*uv+m.template block<3, 1>(4*k, 4*j+3);
				H+=c*(Y.transpose()*Y);
				rhs+=c*(Y.transpose()*vv);
				cbb+=c*vv.squaredNorm();
			}

			Eigen::ArrayXi idx=Eigen::ArrayXi::LinSpaced(nB, 0, nB-1);
			std::sort(idx.data(), idx.data()+nB, [&x0](int i1, int i2) { return x0(i1)>x0(i2); });
			int nnzi=std::min(nnz, nB);
			while (nnzi>1 && x0(idx(nnzi-1))<weightEps) nnzi--;

			VectorX x=indexing_vector(x0, idx.head(nnzi));
			_Scalar s0=x.sum();
			if (s0>_Scalar(0.1)) x/=s0; else x=VectorX::Constant(nnzi, _Scalar(1)/nnzi);

			MatrixX Hsub=indexing_row_col(H, idx.head(nnzi), idx.head(nnzi));
			VectorX rsub=indexing_vector(rhs, idx.head(nnzi));
			wSolver.solve(Hsub, rsub, x, true, true);

			VectorX xnew=VectorX::Zero(nB);
			for (int a=0; a<nnzi; a++) xnew(idx(a))=std::max(_Scalar(0), x(a));
			_Scalar sn=xnew.sum();
			if (sn>_Scalar(1e-12)) xnew/=sn;
			else { xnew.setZero(); xnew(idx(0))=1; }

			_Scalar eold=x0.dot(H*x0)-_Scalar(2)*x0.dot(rhs)+cbb;
			_Scalar enew=xnew.dot(H*xnew)-_Scalar(2)*xnew.dot(rhs)+cbb;
			if (enew>eold+_Scalar(1e-10)*(_Scalar(1)+std::abs(eold))) {
				for (int j=0; j<nB; j++) if (x0(j)>_Scalar(0)) trip.push_back(Triplet(j, i, x0(j)));
			} else {
				for (int j=0; j<nB; j++) if (xnew(j)>_Scalar(0)) trip.push_back(Triplet(j, i, xnew(j)));
			}
		}

		w.resize(nB, nV);
		w.setFromTriplets(trip.begin(), trip.end());
	}

	/** Run nTransIters accepted joint transformation sub-iterations; return true if callback asked to stop */
	bool computeObservedTranformations(const MatrixX& confidence, const VectorX& times, _Scalar lambdaR, _Scalar lambdaT) {
		cbTranformationsBegin();
		for (_iterTransformations=0; _iterTransformations<nTransIters; _iterTransformations++) {
			cbTransformationsIterBegin();
			observedTransformStep(confidence, times, lambdaR, lambdaT);
			if (cbTransformationsIterEnd()) return true;
		}
		cbTransformationsEnd();
		return false;
	}

	/** Run nWeightsIters accepted weight sub-iterations; return true if callback asked to stop */
	bool computeObservedWeights(const MatrixX& confidence) {
		cbWeightsBegin();
		wSolver.init(nB);
		for (_iterWeights=0; _iterWeights<nWeightsIters; _iterWeights++) {
			cbWeightsIterBegin();
			observedWeightStep(confidence);
			if (cbWeightsIterEnd()) return true;
		}
		cbWeightsEnd();
		return false;
	}

	/** Best rigid transformation from covariance matrix
		@param _qpT is the 4*4 covariance matrix
		@param k is the frame number
		@param j is the bone index
	*/
	void qpT2m(const Matrix4& _qpT, int k, int j) {
		if (_qpT(3, 3)!=0) {
			Matrix4 qpT=_qpT/_qpT(3, 3);
			Eigen::JacobiSVD<Matrix3> svd(qpT.template topLeftCorner<3, 3>()-qpT.template topRightCorner<3, 1>()*qpT.template bottomLeftCorner<1, 3>(), Eigen::ComputeFullU|Eigen::ComputeFullV);
			Matrix3 d=Matrix3::Identity();
			d(2, 2)=(svd.matrixU()*svd.matrixV().transpose()).determinant();
			m.rotMat(k, j)=svd.matrixU()*d*svd.matrixV().transpose();
			m.transVec(k, j)=qpT.template topRightCorner<3, 1>()-m.rotMat(k, j)*qpT.template bottomLeftCorner<1, 3>().transpose();
		}
	}

	/** Fitting error
		@param i is the vertex index
		@param j is the bone index
	*/
	_Scalar errorVtxBone(int i, int j, bool par=true) {
		_Scalar e=0;
		#pragma omp parallel for if(par)
		for (int k=0; k<nF; k++)
			#pragma omp atomic
			e+=(m.rotMat(k, j)*u.vec3(subjectID(k), i)+m.transVec(k, j)-v.vec3(k, i).template cast<_Scalar>()).squaredNorm();
		return e;
	}

	//! label(i) is the index of the bone associated with vertex i
	Eigen::VectorXi label;

	//! Comparator for heap with smallest values on top
	struct TripletLess {
		bool operator() (const Triplet& t1, const Triplet& t2) {
			return t1.value()>t2.value();
		}
	};

	/** Update labels of vertices
	*/
	void computeLabel() {
		VectorX ei(nV);
		Eigen::VectorXi seed=Eigen::VectorXi::Constant(nB, -1);
		VectorX gMin(nB);
		#pragma omp parallel for
		for (int i=0; i<nV; i++) {
			int j=label(i);
			if (j!=-1) {
				ei(i)=errorVtxBone(i, j, false);
				if ((seed(j)==-1)||(ei(i)<gMin(j))) {
					#pragma omp critical
					if ((seed(j)==-1)||(ei(i)<gMin(j))) {
						gMin(j)=ei(i);
						seed(j)=i;
					}
				}
			}
		}

		std::priority_queue<Triplet, std::vector<Triplet, Eigen::aligned_allocator<Triplet>>, TripletLess> heap;
		for (int j=0; j<nB; j++) if (seed(j)!=-1) heap.push(Triplet(j, seed(j), ei(seed(j))));

		if (laplacian.cols()!=nV) computeSmoothSolver();

		std::vector<bool> dirty(nV, true);
		while (!heap.empty()) {
			Triplet top=heap.top();
			heap.pop();
			int i=(int)top.col();
			int j=(int)top.row();
			if (dirty[i]) {
				label(i)=j;
				ei(i)=top.value();
				dirty[i]=false;
				for (typename SparseMatrix::InnerIterator it(laplacian, i); it; ++it) {
					int i2=(int)it.row();
					if (dirty[i2]) {
						double tmp=(label(i2)==j)?ei(i2):errorVtxBone(i2, j);
						heap.push(Triplet(j, i2, tmp));
					}
				}
			}
		}

		#pragma omp parallel for
		for (int i=0; i<nV; i++) 
			if (label(i)==-1) {
				_Scalar gMin;
				for (int j=0; j<nB; j++) {
					_Scalar ej=errorVtxBone(i, j, false);
					if ((label(i)==-1)||(gMin>ej)) {
						gMin=ej;
						label(i)=j;
					}
				}
			}
	}

	/** Update bone transformation from label
	*/
	void computeTransFromLabel() {
		m=Matrix4::Identity().replicate(nF, nB);
		#pragma omp parallel for
		for (int k=0; k<nF; k++) {
			MatrixX qpT=MatrixX::Zero(4, 4*nB);
			for (int i=0; i<nV; i++) 
				if (label(i)!=-1) qpT.blk4(0, label(i))+=Vector4(v.vec3(k, i).template cast<_Scalar>().homogeneous())*u.vec3(subjectID(k), i).homogeneous().transpose();
			for (int j=0; j<nB; j++) qpT2m(qpT.blk4(0, j), k, j);
		}
	}

	/** Set matrix w from label
	*/
	void labelToWeights() {
		std::vector<Triplet, Eigen::aligned_allocator<Triplet>> trip(nV);
		for (int i=0; i<nV; i++) trip[i]=Triplet(label(i), i, _Scalar(1));
		w.resize(nB, nV);
		w.setFromTriplets(trip.begin(), trip.end());
		lockW=VectorX::Zero(nV);
	}

	/** Split bone clusters
		@param maxB is the maximum number of bones
		@param threshold*2 is the minimum size of the bone cluster to be splited 
	*/
	void split(int maxB, int threshold) {
		//Centroids
		MatrixX cu=MatrixX::Zero(3*nS, nB);
		Eigen::VectorXi s=Eigen::VectorXi::Zero(nB);
		for (int i=0; i<nV; i++) {
			cu.col(label(i))+=u.col(i);
			s(label(i))++;
		}
		for (int j=0; j<nB; j++) if (s(j)!=0) cu.col(j)/=_Scalar(s(j));

		//Distance to centroid & error
		VectorX d(nV), e(nV);
		VectorX minD=VectorX::Constant(nB, std::numeric_limits<_Scalar>::max());
		VectorX minE=VectorX::Constant(nB, std::numeric_limits<_Scalar>::max());
		VectorX ce=VectorX::Zero(nB);

		#pragma omp parallel for
		for (int i=0; i<nV; i++) {
			int j=label(i);
			d(i)=(u.col(i)-cu.col(j)).norm();
			e(i)=sqrt(errorVtxBone(i, j, false));
			if (d(i)<minD(j)) {
				#pragma omp critical
				minD(j)=std::min(minD(j), d(i));
			}
			if (e(i)<minE(j)) {
				#pragma omp critical
				minE(j)=std::min(minE(j), e(i));
			}
			#pragma omp atomic
			ce(j)+=e(i);
		}

		//Seed
		Eigen::VectorXi seed=Eigen::VectorXi::Constant(nB, -1);
		VectorX gMax(nB);

		#pragma omp parallel for
		for (int i=0; i<nV; i++) {
			int j=label(i);
			double tmp=abs((e(i)-minE(j))*(d(i)-minD(j)));

			if ((seed(j)==-1)||(tmp>gMax(j))) {
				#pragma omp critical
				if ((seed(j)==-1)||(tmp>gMax(j))) {
					gMax(j)=tmp;
					seed(j)=i;
				}
			}
		}

		int countID=nB;
		_Scalar avgErr=ce.sum()/nB;
		for (int j=0; j<nB; j++)
			if ((countID<maxB)&&(s(j)>threshold*2)&&(ce(j)>avgErr/100)) {
				int newLabel=countID++;
				int i=seed(j);
				for (typename SparseMatrix::InnerIterator it(laplacian, i); it; ++it) label(it.row())=newLabel;
			}
		nB=countID;
	}

	/** Remove bones with small number of associated vertices
		@param threshold is the minimum number of vertices assigned to a bone
	*/
	void pruneBones(int threshold) {
		Eigen::VectorXi s=Eigen::VectorXi::Zero(nB);
		#pragma omp parallel for
		for (int i=0; i<nV; i++) {
			#pragma omp atomic
			s(label(i))++;
		}

		Eigen::VectorXi newID(nB);
		int countID=0;
		for (int j=0; j<nB; j++)
			if (s(j)<threshold) newID(j)=-1; else newID(j)=countID++;

		if (countID==nB) return;

		for (int j=0; j<nB; j++)
			if (newID(j)!=-1) m.template middleCols<4>(newID(j)*4)=m.template middleCols<4>(j*4);

		#pragma omp parallel for
		for (int i=0; i<nV; i++) label(i)=newID(label(i));

		nB=countID;
		m.conservativeResize(nF*4, nB*4);
		computeLabel();
	}

	/** Initialize skinning weights with rigid bind to the best bone
	*/
	void initWeights() {
		label=Eigen::VectorXi::Constant(nV, -1);
		#pragma omp parallel for
		for (int i=0; i<nV; i++) {
			_Scalar gMin;
			for (int j=0; j<nB; j++) {
				_Scalar ej=errorVtxBone(i, j, false);
				if ((label(i)==-1)||(gMin>ej)) {
					gMin=ej;
					label(i)=j;
				}
			}
		}
		computeLabel();
		labelToWeights();
	}

	//! vuT.blk4(k, j) = \sum_{i=0}^{nV-1}  w(j, i)*v.vec3(k, i).homogeneous()*u.vec3(subjectID(k), i).homogeneous()^T
	MatrixX vuT;

	/** Pre-compute vuT with bone translations affinity soft constraint
	*/
	void compute_vuT() {
		vuT=MatrixX::Zero(nF*4, nB*4);
		#pragma omp parallel for
		for (int k=0; k<nF; k++) {
			MatrixX vuTp=MatrixX::Zero(4, nB*4);
			for (int i=0; i<nV; i++)
				for (typename SparseMatrix::InnerIterator it(w, i); it; ++it) {
					Matrix4 tmp=Vector4(v.vec3(k, i).template cast<_Scalar>().homogeneous())*u.vec3(subjectID(k), i).homogeneous().transpose();
					vuT.blk4(k, it.row())+=it.value()*tmp;
					vuTp.blk4(0, it.row())+=pow(it.value(), transAffineNorm)*tmp;
				}
			for (int j=0; j<nB; j++)
				if (vuTp(3, j*4+3)!=0)
					vuT.blk4(k, j)+=(transAffine*vuT(k*4+3, j*4+3)/vuTp(3, j*4+3))*vuTp.blk4(0, j);
		}
	}
	
	//! uuT is a sparse block matrix, uuT(j, k).block<4, 4>(s*4, 0) = \sum{i=0}{nV-1} w(j, i)*w(k, i)*u.col(i).segment<3>(s*3).homogeneous().transpose()*u.col(i).segment<3>(s*3).homogeneous()
	struct SparseMatrixBlock {
		EIGEN_MAKE_ALIGNED_OPERATOR_NEW
		MatrixX val;
		Eigen::VectorXi innerIdx, outerIdx;
	} uuT;

	/** Pre-compute uuT for bone transformations update
	*/
	void compute_uuT() {
		Eigen::MatrixXi pos=Eigen::MatrixXi::Constant(nB, nB, -1);
		#pragma omp parallel for
		for (int i=0; i<nV; i++)
			for (typename SparseMatrix::InnerIterator it(w, i); it; ++it)
				for (typename SparseMatrix::InnerIterator jt(w, i); jt; ++jt)
					pos(it.row(), jt.row())=1;

		uuT.outerIdx.resize(nB+1);
		uuT.innerIdx.resize(nB*nB);
		int nnz=0;
		for (int j=0; j<nB; j++) {
			uuT.outerIdx(j)=nnz;
			for (int i=0; i<nB; i++)
				if (pos(i, j)!=-1) {
					uuT.innerIdx(nnz)=i;
					pos(i, j)=nnz++;
				}
		}
		uuT.outerIdx(nB)=nnz;
		uuT.innerIdx.conservativeResize(nnz);
		uuT.val=MatrixX::Zero(nS*4, nnz*4);

		#pragma omp parallel for
		for (int i=0; i<nV; i++)
			for (typename SparseMatrix::InnerIterator it(w, i); it; ++it)
				for (typename SparseMatrix::InnerIterator jt(w, i); jt; ++jt)
					if (it.row()>=jt.row()) {
						double _w=it.value()*jt.value();
						MatrixX _uuT(4*nS, 4);
						Vector4 _u;
						for (int s=0; s<nS; s++) {
							_u=u.vec3(s, i).homogeneous();
							_uuT.blk4(s, 0)=_w*_u*_u.transpose();
						}
						int p=pos(it.row(), jt.row())*4;
						for (int c=0; c<4; c++)
							for (int r=0; r<4*nS; r++)
								#pragma omp atomic
								uuT.val(r, p+c)+=_uuT(r, c);
					}

		for (int i=0; i<nB; i++)
			for (int j=i+1; j<nB; j++)
				if (pos(i, j)!=-1)
					uuT.val.middleCols(pos(i, j)*4, 4)=uuT.val.middleCols(pos(j, i)*4, 4);
	}



	//! mTm.size = (4*nS*nB, 4*nB), where mTm.block<4, 4>(s*nB+i, j) = \sum_{k=fStart(s)}^{fStart(s+1)-1} m.block<3, 4>(k*4, i*4)^T*m.block<3, 4>(k*4, j*4)
	MatrixX mTm;

	/** Pre-compute mTm for weights update
	*/
	void compute_mTm() {
		Eigen::MatrixXi idx(2, nB*(nB+1)/2);
		int nPairs=0;
		for (int i=0; i<nB; i++)
			for (int j=i; j<nB; j++) {
				idx(0, nPairs)=i;
				idx(1, nPairs)=j;
				nPairs++;
			}

		mTm=MatrixX::Zero(nS*nB*4, nB*4);
		#pragma omp parallel for
		for (int p=0; p<nPairs; p++) {
			int i=idx(0, p);
			int j=idx(1, p);
			for (int k=0; k<nF; k++)
				mTm.blk4(subjectID(k)*nB+i, j)+=m.blk4(k, i).template topRows<3>().transpose()*m.blk4(k, j).template topRows<3>();
			if (i!=j) for (int s=0; s<nS; s++) mTm.blk4(s*nB+j, i)=mTm.blk4(s*nB+i, j);
		}
	}

	//! aTb.col(i) is the A^Tb for vertex i, where A.size = (3*nF, nB), A.col(j).segment<3>(f*3) is the transformed position of vertex i by bone j at frame f, b = v.col(i).
	MatrixX aTb;

	/** Pre-compute aTb for weights update
	*/
	void compute_aTb() {
		#pragma omp parallel for
		for (int i=0; i<nV; i++)
			for (int j=0; j<nB; j++)
				if ((aTb(j, i)==0)&&(ws(j, i)>weightEps))
					for (int k=0; k<nF; k++)
						aTb(j, i)+=v.vec3(k, i).template cast<_Scalar>().dot(m.blk4(k, j).template topRows<3>()*u.vec3(subjectID(k), i).homogeneous());
	}

	//! Size of the model=RMS distance to centroid
	_Scalar modelSize;
	
	//! Laplacian matrix
	SparseMatrix laplacian;

	//! LU factorization of Laplacian
	Eigen::SparseLU<SparseMatrix> smoothSolver;

	/** Pre-compute Laplacian and LU factorization
	*/
	void computeSmoothSolver() {
		int nFV=(int)fv.size();

		_Scalar epsDis=0;
		for (int f=0; f<nFV; f++) {
			int nf=(int)fv[f].size();
			for (int g=0; g<nf; g++) {
				int i=fv[f][g];
				int j=fv[f][(g+1)%nf];
				epsDis+=(u.col(i)-u.col(j)).norm();
			}
		}
		epsDis=epsDis*weightEps/(_Scalar)nS;

		std::vector<Triplet, Eigen::aligned_allocator<Triplet>> triplet;
		VectorX d=VectorX::Zero(nV);
		std::vector<std::set<int>> isComputed(nV);

		#pragma omp parallel for
		for (int f=0; f<nFV; f++) {
			int nf=(int)fv[f].size();
			for (int g=0; g<nf; g++) {
				int i=fv[f][g];
				int j=fv[f][(g+1)%nf];

				bool needCompute=false;
				#pragma omp critical 
				if (isComputed[i].find(j)==isComputed[i].end()) {
					needCompute=true;
					isComputed[i].insert(j);
					isComputed[j].insert(i);
				}

				if (needCompute) {
					double val=0;
					for (int s=0; s<nS; s++) {
						double du=(u.vec3(s, i)-u.vec3(s, j)).norm();
						for (int k=fStart(s); k<fStart(s+1); k++)
							val+=pow((v.vec3(k, i).template cast<_Scalar>()-v.vec3(k, j).template cast<_Scalar>()).norm()-du, 2);
					}
					val=1/(sqrt(val/nF)+epsDis);

					#pragma omp critical
					triplet.push_back(Triplet(i, j, -val));
					#pragma omp atomic
					d(i)+=val;

					#pragma omp critical
					triplet.push_back(Triplet(j, i, -val));
					#pragma omp atomic
					d(j)+=val;
				}
			}
		}

		for (int i=0; i<nV; i++)
			triplet.push_back(Triplet(i, i, d(i)));

		laplacian.resize(nV, nV);
		laplacian.setFromTriplets(triplet.begin(), triplet.end());

		for (int i=0; i<nV; i++)
			if (d(i)!=0) laplacian.row(i)/=d(i);

		laplacian=weightsSmoothStep*laplacian+SparseMatrix((VectorX::Ones(nV)).asDiagonal());
		smoothSolver.compute(laplacian);
	}

	//! Smoothed skinning weights
	MatrixX ws;

	/** Implicit skinning weights Laplacian smoothing
	*/
	void compute_ws() {
		ws=w.transpose();
		#pragma omp parallel for
		for (int j=0; j<nB; j++) ws.col(j)=smoothSolver.solve(ws.col(j));
		ws.transposeInPlace();

		#pragma omp parallel for
		for (int i=0; i<nV; i++) {
			ws.col(i)=ws.col(i).cwiseMax(0.0);
			_Scalar si=ws.col(i).sum();
			if (si<_Scalar(0.1)) ws.col(i)=VectorX::Constant(nB, _Scalar(1)/nB); else ws.col(i)/=si;
		}
	}

	//! Per-vertex weights solver
	ConvexLS<_Scalar> wSolver;

	/** Pre-compute aTa for weights update on one vertex
		@param i is the vertex index.
		@param aTa is the by-reference output of A^TA for vertex i, where A.size = (3*nF, nB), A.col(j).segment<3>(f*3) is the transformed position of vertex i by bone j at frame f.
	*/
	void compute_aTa(int i, MatrixX& aTa) {
		aTa=MatrixX::Zero(nB, nB);
		for (int j1=0; j1<nB; j1++)
			for (int j2=j1; j2<nB; j2++) {
				for (int s=0; s<nS; s++) aTa(j1, j2)+=u.vec3(s, i).homogeneous().dot(mTm.blk4(s*nB+j1, j2)*u.vec3(s, i).homogeneous());
				if (j1!=j2) aTa(j2, j1)=aTa(j1, j2);
			}
	}
};
	
}

#ifdef DEM_BONES_DEM_BONES_MAT_BLOCKS_UNDEFINED
#undef blk4
#undef rotMat
#undef transVec
#undef vec3
#undef DEM_BONES_MAT_BLOCKS
#endif

#endif
