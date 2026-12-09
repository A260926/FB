//====================================================================================================100
//	SRAD (Speckle Reducing Anisotropic Diffusion) kernel, pthreads CPU version
//
//	Image is stored column major: element (row i, col j) is image[i + Nr*j].
//
//	Accuracy:
//	  * every arithmetic step of the diffusion model is evaluated in double
//	    precision (the image itself stays float to keep memory small);
//	  * ROI mean/variance use a numerically stable two-pass reduction carried
//	    out in one fixed serial order, independent of the thread count;
//	  * derivatives and the diffusion coefficient of every pixel are computed
//	    from the values at the start of the iteration (Jacobi update), exactly
//	    like the original kernel.
//
//	Memory:
//	  * directional derivatives and diffusion coefficients are never stored for
//	    the whole image. Work is split into column tiles of SRAD_TILE_COLS;
//	    each worker holds one small scratch stripe and recomputes the values it
//	    needs;
//	  * before the update, the old gray values of tile boundary columns are
//	    saved, so cross-tile neighbourhood reads never touch a column another
//	    thread is writing. No second full-size image is required.
//
//	Threading:
//	  * pthreads only (libSystem on macOS / glibc on Linux); static partitioning
//	    and barrier-synchronised phases, so output is bit-identical for any
//	    thread count.
//====================================================================================================100

#include <stdlib.h>
#include <math.h>
#include <pthread.h>

#include "define.h"

#define SRAD_TILE_COLS 32
#define SRAD_STACK_SIZE (256 * 1024)
#define SRAD_MAX_THREADS 64

enum { PHASE_HALO = 0, PHASE_TILE = 1 };

typedef struct {
	int phase;
	long Nr, Nc;
	int ntiles, nthreads;
	double q0sqr, lambda;
	float* image;							// iteration image (old during fill, updated in pass 2)
	const int *iN, *iS, *jW, *jE;
	float* halo_prev;						// old values of column (tile_start - 1), per tile
	float* halo_cur;						// old values of column (tile_start),     per tile
	float* halo_nxt;						// old values of column (tile_start + 1), per tile
	float** scratch;						// per-worker stripes (dN,dS,dW,dE,c)
} job_t;

typedef struct pool {
	int nthreads;
	pthread_t* threads;
	struct pool_arg* args;
	job_t job;
	int generation;
	int shutdown;
	int done_count;
	pthread_mutex_t start_mtx, done_mtx;
	pthread_cond_t start_cv, done_cv;
} pool_t;

typedef struct pool_arg {
	pool_t* pool;
	int tid;
} worker_arg_t;

// one worker's tile scratch: four derivative fields plus the coefficient
typedef struct {
	float *dN, *dS, *dW, *dE, *c;
} stripe_t;

// split [lo, hi) into nthreads contiguous static bands
static void band_range(int lo, int hi, int nthreads, int tid, int* blo, int* bhi){
	int n = hi - lo;
	int base = lo + (int)(((long)n * tid) / nthreads);
	int end  = lo + (int)(((long)n * (tid + 1)) / nthreads);
	*blo = base;
	*bhi = end;
}

// Neumann boundary on the east side: jE[j] == j means the edge reflects
static inline int je_boundary(const job_t* jb, int j){
	return jb->jE[j] == j;
}

// old gray value of (row i, column jcol) for tile t. Interior columns are
// still untouched at fill time; cross-tile columns come from the three
// pre-saved halo columns of the neighbouring tile.
static inline double old_value(const job_t* jb, int tile, int c0, int c1t,
                               long i, int jcol){

	if(jcol >= c0 && jcol < c1t){
		return (double)jb->image[i + jb->Nr*jcol];
	}
	if(jcol == c0 - 1){
		return (double)jb->halo_prev[(long)tile*jb->Nr + i];
	}
	if(jcol == c1t){
		// next tile's "cur" column equals this tile's first east halo column
		return (double)jb->halo_cur[(long)(tile + 1)*jb->Nr + i];
	}
	// jcol == c1t + 1: next tile's second east halo column
	return (double)jb->halo_nxt[(long)(tile + 1)*jb->Nr + i];
}

static void run_phase(pool_t* p, int tid){

	job_t* jb = &p->job;
	long Nr = jb->Nr;
	int blo, bhi, t, i, j;

	if(jb->phase == PHASE_HALO){

		// every tile except the first saves three west boundary columns:
		// c0-1, c0 and c0+1 (the last one backs the previous tile's far-east
		// coefficient computation)
		band_range(1, jb->ntiles, jb->nthreads, tid, &blo, &bhi);
		for(t=blo; t<bhi; t++){
			int c0 = t * SRAD_TILE_COLS;
			for(i=0; i<(int)Nr; i++){
				jb->halo_prev[(long)t*Nr + i] = jb->image[i + Nr*(c0 - 1)];
				jb->halo_cur [(long)t*Nr + i] = jb->image[i + Nr*c0];
				if(c0 + 1 < (int)jb->Nc){
					jb->halo_nxt[(long)t*Nr + i] = jb->image[i + Nr*(c0 + 1)];
				}
			}
		}
		return;
	}

	// PHASE_TILE: each worker owns disjoint tile columns; every cross-tile
	// read goes through the halo buffers, so image[] has no data race.
	band_range(0, jb->ntiles, jb->nthreads, tid, &blo, &bhi);
	stripe_t st;
	st.dN = jb->scratch[tid*5 + 0];
	st.dS = jb->scratch[tid*5 + 1];
	st.dW = jb->scratch[tid*5 + 2];
	st.dE = jb->scratch[tid*5 + 3];
	st.c  = jb->scratch[tid*5 + 4];

	for(t=blo; t<bhi; t++){

		int c0  = t * SRAD_TILE_COLS;
		int c1t = c0 + SRAD_TILE_COLS;
		if(c1t > (int)jb->Nc){
			c1t = (int)jb->Nc;
		}
		int base = c0 - 1;		// stripe slot of column j is (j - base);
		                        // slot 0 stays unused (the west coefficient is never needed)

		// ---- pass A: derivatives + coefficients from the iteration's old
		// values. Interior columns c0..c1t-1 plus the east coefficient column
		// c1t (needed as cE of the last interior column). The west neighbour
		// coefficient is never used: the model takes cW = centre coefficient.
		int jlo = c0;
		int jhi = (c1t < (int)jb->Nc) ? c1t + 1 : c1t;
		double q0sqr = jb->q0sqr;

		for(j=jlo; j<jhi; j++){
			long so = (long)(j - base) * Nr;
			for(i=0; i<(int)Nr; i++){

				double Jc = old_value(jb, t, c0, c1t, i, j);
				double Jn = old_value(jb, t, c0, c1t, jb->iN[i], j);
				double Js = old_value(jb, t, c0, c1t, jb->iS[i], j);

				int jw = jb->jW[j];
				int je = jb->jE[j];
				double Jw = (jw == j) ? Jc : old_value(jb, t, c0, c1t, i, jw);
				double Je = (je == j) ? Jc : old_value(jb, t, c0, c1t, i, je);

				double dN = Jn - Jc;
				double dS = Js - Jc;
				double dW = Jw - Jc;
				double dE = Je - Jc;

				// normalized discrete gradient magnitude squared (equ 52,53)
				double G2 = (dN*dN + dS*dS + dW*dW + dE*dE) / (Jc*Jc);
				// normalized discrete laplacian (equ 54)
				double L  = (dN + dS + dW + dE) / Jc;

				// ICOV (equ 31/35)
				double num  = (0.5*G2) - ((1.0/16.0)*(L*L));
				double den  = 1.0 + (0.25*L);
				double qsqr = num / (den*den);

				// diffusion coefficient (equ 33), saturated to 0-1
				double c;
				if(q0sqr == 0.0){
					// perfectly uniform ROI: no speckle, no diffusion. The
					// textbook formula divides by zero here; all derivatives
					// are zero as well, so a zero coefficient leaves the image
					// untouched instead of propagating NaNs.
					c = 0.0;
				}
				else{
					den = (qsqr - q0sqr) / (q0sqr * (1.0 + q0sqr));
					c = 1.0 / (1.0 + den);
					if(c < 0.0){
						c = 0.0;
					}
					else if(c > 1.0){
						c = 1.0;
					}
				}

				st.dN[so + i] = (float)dN;
				st.dS[so + i] = (float)dS;
				st.dW[so + i] = (float)dW;
				st.dE[so + i] = (float)dE;
				st.c [so + i] = (float)c;
			}
		}

		// ---- pass B: divergence and image update, scratch arrays only ----
		double lambda = jb->lambda;
		for(j=c0; j<c1t; j++){
			long so = (long)(j - base) * Nr;
			for(i=0; i<(int)Nr; i++){

				long k = i + Nr*j;
				double Jc = (double)jb->image[k];

				double cN = (double)st.c[so + i];
				double cS = (double)st.c[so + jb->iS[i]];
				double cW = cN;							// original model: west coeff = centre
				double cE = (je_boundary(jb, j))
				            ? cN
				            : (double)st.c[(long)(jb->jE[j] - base)*Nr + i];

				double D = cN*(double)st.dN[so + i] + cS*(double)st.dS[so + i]
				         + cW*(double)st.dW[so + i] + cE*(double)st.dE[so + i];

				// image update (equ 61)
				jb->image[k] = (float)(Jc + 0.25*lambda*D);
			}
		}
	}
}

// Neumann boundary on the east side is handled by je_boundary() above.

static void* worker_loop(void* arg){

	worker_arg_t* wa = (worker_arg_t*)arg;
	pool_t* p = wa->pool;
	int mygen = 0;

	for(;;){
		pthread_mutex_lock(&p->start_mtx);
		while(p->generation == mygen && !p->shutdown){
			pthread_cond_wait(&p->start_cv, &p->start_mtx);
		}
		pthread_mutex_unlock(&p->start_mtx);
		if(p->shutdown){
			return NULL;
		}
		mygen = p->generation;

		run_phase(p, wa->tid);

		pthread_mutex_lock(&p->done_mtx);
		p->done_count++;
		if(p->done_count == p->nthreads){
			pthread_cond_signal(&p->done_cv);
		}
		pthread_mutex_unlock(&p->done_mtx);
	}
}

static void pool_dispatch(pool_t* p, int phase){

	p->job.phase = phase;
	pthread_mutex_lock(&p->start_mtx);
	p->generation++;
	pthread_cond_broadcast(&p->start_cv);
	pthread_mutex_unlock(&p->start_mtx);

	pthread_mutex_lock(&p->done_mtx);
	while(p->done_count < p->nthreads){
		pthread_cond_wait(&p->done_cv, &p->done_mtx);
	}
	p->done_count = 0;
	pthread_mutex_unlock(&p->done_mtx);
}

void srad_iterate(float* image, long Nr, long Nc, int niter, double lambda,
                  int r1, int r2, int c1, int c2, int nthreads){

	long NeROI = (long)(r2 - r1 + 1) * (c2 - c1 + 1);
	int iter, t;
	long i, j;

	if(niter <= 0){
		return;
	}
	if(nthreads < 1){
		nthreads = 1;
	}
	if(nthreads > (int)Nc || nthreads > SRAD_MAX_THREADS){
		nthreads = (int)((Nc < SRAD_MAX_THREADS) ? Nc : SRAD_MAX_THREADS);
	}

	int ntiles = (int)((Nc + SRAD_TILE_COLS - 1) / SRAD_TILE_COLS);

	int* iN = (int*)malloc(sizeof(int) * Nr);
	int* iS = (int*)malloc(sizeof(int) * Nr);
	int* jW = (int*)malloc(sizeof(int) * Nc);
	int* jE = (int*)malloc(sizeof(int) * Nc);
	for(i=0; i<Nr; i++){
		iN[i] = (int)i - 1;
		iS[i] = (int)i + 1;
	}
	for(j=0; j<Nc; j++){
		jW[j] = (int)j - 1;
		jE[j] = (int)j + 1;
	}
	iN[0] = 0;
	iS[Nr-1] = (int)Nr - 1;
	jW[0] = 0;
	jE[Nc-1] = (int)Nc - 1;

	// tile boundary halos: tile 0 has no west boundary; three columns per tile
	float* halo_prev = (float*)calloc((size_t)ntiles * Nr, sizeof(float));
	float* halo_cur  = (float*)calloc((size_t)ntiles * Nr, sizeof(float));
	float* halo_nxt  = (float*)calloc((size_t)ntiles * Nr, sizeof(float));

	// one scratch stripe set (dN,dS,dW,dE,c) per worker. The widest stripe
	// covers a full tile plus its two coefficient halo columns.
	int tile_wide = (Nc < SRAD_TILE_COLS) ? (int)Nc : SRAD_TILE_COLS;
	int stripe_stride = tile_wide + 2;
	float** scratch = (float**)malloc(sizeof(float*) * 5 * nthreads);
	for(t=0; t<5*nthreads; t++){
		scratch[t] = (float*)malloc(sizeof(float) * Nr * stripe_stride);
	}

	// worker pool
	pool_t p;
	p.nthreads = nthreads;
	p.threads = (pthread_t*)malloc(sizeof(pthread_t) * nthreads);
	p.args = (worker_arg_t*)malloc(sizeof(worker_arg_t) * nthreads);
	p.generation = 0;
	p.shutdown = 0;
	p.done_count = 0;
	pthread_mutex_init(&p.start_mtx, NULL);
	pthread_mutex_init(&p.done_mtx, NULL);
	pthread_cond_init(&p.start_cv, NULL);
	pthread_cond_init(&p.done_cv, NULL);

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, SRAD_STACK_SIZE);
	for(t=0; t<nthreads; t++){
		p.args[t].pool = &p;
		p.args[t].tid = t;
		pthread_create(&p.threads[t], &attr, worker_loop, &p.args[t]);
	}
	pthread_attr_destroy(&attr);

	job_t* jb = &p.job;
	jb->Nr = Nr; jb->Nc = Nc;
	jb->ntiles = ntiles; jb->nthreads = nthreads;
	jb->lambda = lambda;
	jb->image = image;
	jb->iN = iN; jb->iS = iS; jb->jW = jW; jb->jE = jE;
	jb->halo_prev = halo_prev; jb->halo_cur = halo_cur; jb->halo_nxt = halo_nxt;
	jb->scratch = scratch;

	for(iter=0; iter<niter; iter++){

		// ---- ROI statistics: stable two-pass reduction in one fixed serial
		// order, so the numbers do not depend on the thread count at all ----
		double sum = 0.0;
		for(i=r1; i<=r2; i++){
			for(j=c1; j<=c2; j++){
				sum += (double)image[i + Nr*j];
			}
		}
		double meanROI = sum / (double)NeROI;

		double dev2 = 0.0;
		for(i=r1; i<=r2; i++){
			for(j=c1; j<=c2; j++){
				double d = (double)image[i + Nr*j] - meanROI;
				dev2 += d*d;
			}
		}
		double varROI = dev2 / (double)NeROI;
		jb->q0sqr = varROI / (meanROI * meanROI);

		// snapshot every tile boundary, then fill + update without races
		pool_dispatch(&p, PHASE_HALO);
		pool_dispatch(&p, PHASE_TILE);
	}

	pthread_mutex_lock(&p.start_mtx);
	p.shutdown = 1;
	pthread_cond_broadcast(&p.start_cv);
	pthread_mutex_unlock(&p.start_mtx);
	for(t=0; t<nthreads; t++){
		pthread_join(p.threads[t], NULL);
	}
	pthread_mutex_destroy(&p.start_mtx);
	pthread_mutex_destroy(&p.done_mtx);
	pthread_cond_destroy(&p.start_cv);
	pthread_cond_destroy(&p.done_cv);
	free(p.threads);
	free(p.args);

	for(t=0; t<5*nthreads; t++){
		free(scratch[t]);
	}
	free(scratch);
	free(halo_prev);
	free(halo_cur);
	free(halo_nxt);
	free(iN); free(iS); free(jW); free(jE);
}

//================================================================================80
// 	LOG-COMPRESS BACK TO 8-BIT GRAY LEVELS
//
//	Round to the nearest gray level rather than truncate. The exp/log storage
//	round trip lands a few ulps below the exact integer (a truncating cast
//	darkened 131 of the 256 levels by one even with zero iterations), so
//	nearest-integer is the quantization that inverts the transform correctly
//	and matches a high-precision reference. Values are clamped to 0..255.
//================================================================================80

void srad_compress(const float* image, unsigned char* output, long Ne){

	long k;
	for(k=0; k<Ne; k++){
		double g = log((double)image[k]) * 255.0;
		long v;
		if(!isfinite(g)){
			v = 0;						// defensive: non-finite maps to black
		}
		else{
			v = (long)floor(g + 0.5);	// round to nearest gray level
			if(v < 0){
				v = 0;
			}
			else if(v > 255){
				v = 255;
			}
		}
		output[k] = (unsigned char)v;
	}
}
