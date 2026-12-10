//====================================================================================================100
//	SRAD (Speckle Reducing Anisotropic Diffusion) kernel, OpenMP CPU version
//	Image is stored column major: element (i,j) is image[i + Nr*j]
//
//	Numerics: the image state is kept in fp (float) buffers, but every
//	arithmetic operation of the diffusion model is evaluated in double
//	precision. The per-iteration state rounding to binary32 is the only
//	single-precision step; it is far below the 0-255 gray-level quantisation
//	of the output.
//
//	Memory: each update is a Jacobi step (a new value depends only on the
//	previous iteration). Columns are swept left to right; before a column is
//	overwritten its old values are snapshotted, together with the previous
//	column's. The east neighbour column is still untouched in the image, and
//	with the Rodinia coefficient convention (the north and west faces use the
//	cell's own coefficient) only the current and east coefficient columns are
//	needed. Scratch memory is therefore O(Nr) instead of the original
//	O(Nr*Nc): five full-frame arrays are removed.
//====================================================================================================100

#include <stdlib.h>
#include <math.h>
#ifdef _OPENMP
#include <omp.h>
#endif

#include "define.h"

//================================================================================80
//	SCALE IMAGE DOWN FROM 0-255 TO 0-1 AND EXTRACT
//================================================================================80

void srad_extract(fp* image, long Ne){

	long i;

	#pragma omp parallel for schedule(static)
	for (i=0; i<Ne; i++) {												// do for the number of elements in input IMAGE
		image[i] = (fp)exp((double)image[i]/255.0);						// exponentiate input IMAGE and copy to output image
	}

}

//================================================================================80
//	SCALE IMAGE UP FROM 0-1 TO 0-255 AND COMPRESS
//================================================================================80

void srad_compress(fp* image, long Ne){

	long i;

	#pragma omp parallel for schedule(static)
	for (i=0; i<Ne; i++) {												// do for the number of elements in IMAGE
		image[i] = (fp)(log((double)image[i])*255.0);					// take logarithm of image, log compress
	}

}

//================================================================================80
//	DIFFUSION COEFFICIENT (equ 31/33/35), evaluated entirely in double.
//	Neumann boundary conditions are applied by the caller through clamped
//	neighbour values.
//================================================================================80

static double diffusion_coefficient(	double Jc,
										double Jn,
										double Js,
										double Jw,
										double Je,
										double q0sqr){

	double dN, dS, dW, dE;
	double G2, L, num, den, qsqr, c;

	dN = Jn - Jc;														// north direction derivative
	dS = Js - Jc;														// south direction derivative
	dW = Jw - Jc;														// west direction derivative
	dE = Je - Jc;														// east direction derivative

	// normalized discrete gradient mag squared (equ 52,53)
	G2 = (dN*dN + dS*dS + dW*dW + dE*dE) / (Jc*Jc);

	// normalized discrete laplacian (equ 54)
	L = (dN + dS + dW + dE) / Jc;

	// ICOV (equ 31/35)
	num  = (0.5*G2) - ((1.0/16.0)*(L*L));
	den  = 1 + (.25*L);
	qsqr = num/(den*den);

	// diffusion coefficent (equ 33)
	if(q0sqr == 0.0){
		// perfectly uniform ROI: every derivative is zero, so the value of
		// the coefficient cannot change the update; use 1 to avoid 0.0/0.0
		c = 1.0;
	}
	else{
		den = (qsqr-q0sqr) / (q0sqr * (1.0+q0sqr));
		c   = 1.0 / (1.0+den);
	}

	// saturate diffusion coefficent to 0-1 range
	if (c < 0.0){
		c = 0.0;
	}
	else if (c > 1.0){
		c = 1.0;
	}
	return c;

}

//================================================================================80
//	Diffusion coefficient of a single cell, from old neighbour values.
//	Neumann boundary conditions are applied through clamped neighbour values.
//================================================================================80

static double cell_coefficient(	const fp* image,
								const fp* col,
								const fp* westcol,
								long Nr,
								long Nc,
								long jc,
								long i,
								double q0sqr){

	double Jc, Jn, Js, Jw, Je;
	long in_, is_;

	Jc  = (double)col[i];
	in_ = (i == 0)    ? i : i-1;										// clamped north row (Neumann)
	is_ = (i == Nr-1) ? i : i+1;										// clamped south row (Neumann)
	Jn  = (double)col[in_];
	Js  = (double)col[is_];
	Jw  = (jc == 0)    ? Jc : (double)westcol[i];						// west: old snapshot, clamped at border
	Je  = (jc == Nc-1) ? Jc : (double)image[i + Nr*(jc+1)];			// east column still holds old values, clamped at border

	return diffusion_coefficient(Jc, Jn, Js, Jw, Je, q0sqr);

}

//================================================================================80
//	Compute the diffusion coefficients of one column from old neighbour values.
//================================================================================80

static void column_coefficients(	const fp* image,
									const fp* col,
									const fp* westcol,
									double* coeff,
									long Nr,
									long Nc,
									long jc,
									double q0sqr){

	long i;
	for (i=0; i<Nr; i++) {
		coeff[i] = cell_coefficient(image, col, westcol, Nr, Nc, jc, i, q0sqr);
	}

}

//================================================================================80
//	COMPUTATION
//================================================================================80

void srad_iterate(	fp* image,
					long Nr,
					long Nc,
					int niter,
					fp lambda,
					int r1,
					int r2,
					int c1,
					int c2){

	int iter;																// primary loop
	long i, j;																// image row/col
	long k;																	// image single index
	long NeROI;																// ROI nbr of elements

	double meanROI, varROI, q0sqr;											// local region statistics
	double sum, sum2, tmp;
	double lam;

	fp *bufA, *bufB;														// two rolling old-column snapshots
	fp *west, *cur;															// previous / current column old values
	double *cA, *cB;														// two rolling coefficient columns
	double *ccur, *ceast;													// coefficients of columns j and j+1

	NeROI = (long)(r2-r1+1)*(c2-c1+1);										// number of elements in ROI, ROI size
	lam   = (double)lambda;

	bufA = (fp*)malloc(sizeof(fp)*Nr);
	bufB = (fp*)malloc(sizeof(fp)*Nr);
	cA   = (double*)malloc(sizeof(double)*Nr);
	cB   = (double*)malloc(sizeof(double)*Nr);
	if(bufA == NULL || bufB == NULL || cA == NULL || cB == NULL){
		free(bufA); free(bufB); free(cA); free(cB);
		return;
	}

	// primary loop
	for (iter=0; iter<niter; iter++){										// do for the number of iterations input parameter

		// ROI statistics for entire ROI (single number for ROI).
		// Reduced serially in a fixed order so the result is bit-identical
		// no matter how many threads are used.
		sum  = 0.0;
		sum2 = 0.0;
		for (j=c1; j<=c2; j++) {											// do for the range of columns in ROI
			for (i=r1; i<=r2; i++) {										// do for the range of rows in ROI
				tmp   = (double)image[i + Nr*j];							// get coresponding value in IMAGE
				sum  += tmp;												// take corresponding value and add to sum
				sum2 += tmp*tmp;											// take square of corresponding value and add to sum2
			}
		}
		meanROI = sum / (double)NeROI;										// gets mean (average) value of element in ROI
		varROI  = (sum2 / (double)NeROI) - meanROI*meanROI;					// gets variance of ROI
		q0sqr   = varROI / (meanROI*meanROI);								// gets standard deviation of ROI

		// prime the rolling buffers with column 0 (still entirely old data)
		for (i=0; i<Nr; i++) {
			bufA[i] = image[i];											// column 0 snapshot
		}
		west  = NULL;
		cur   = bufA;
		ccur  = cA;
		ceast = cB;
		column_coefficients(image, cur, NULL, ccur, Nr, Nc, 0, q0sqr);

		// One parallel region per iteration: the team is created once and the
		// threads cooperate through worksharing constructs with implicit
		// barriers, instead of entering/exiting a region for every column.
		// In a serial build the pragmas are ignored and the same code runs
		// on one thread, producing identical results.
		#pragma omp parallel private(i, k)
		{
			// sweep columns left to right. Only columns 0..j-1 are overwritten
			// at this point; columns j and j+1 still hold previous-iteration data.
			for (j=0; j<Nc; j++) {

				// each row computes its own east-neighbour coefficient from
				// old values, then updates its own cell; no cross-row sharing
				#pragma omp for schedule(static)
				for (i=0; i<Nr; i++) {
					double Jc, Jn, Js, Jw, Je;
					double dN, dS, dW, dE;
					double cN, cS, cW, cE, D;
					long in_, is_;

					k  = i + Nr*j;
					Jc = (double)cur[i];
					in_ = (i == 0)    ? i : i-1;
					is_ = (i == Nr-1) ? i : i+1;
					Jn = (double)cur[in_];
					Js = (double)cur[is_];
					Jw = (j == 0)    ? Jc : (double)west[i];
					Je = (j == Nc-1) ? Jc : (double)image[i + Nr*(j+1)];

					dN = Jn - Jc;
					dS = Js - Jc;
					dW = Jw - Jc;
					dE = Je - Jc;

					if(j < Nc-1){
						// coefficient of the east neighbour cell (i,j+1)
						ceast[i] = cell_coefficient(image, &image[Nr*(j+1)], cur,
						                            Nr, Nc, j+1, i, q0sqr);
					}

					// diffusion coefficents (equ 58), Rodinia convention:
					// north and west faces take this cell's own coefficient,
					// south and east faces the neighbour's coefficient, with the
					// clamped border indices resolving back to this cell.
					cN = ccur[i];
					cS = (i == Nr-1) ? ccur[i] : ccur[i+1];
					cW = ccur[i];
					cE = (j == Nc-1) ? ccur[i] : ceast[i];

					// divergence (equ 58)
					D = cN*dN + cS*dS + cW*dW + cE*dE;

					// image update (equ 61)
					image[k] = (fp)(Jc + 0.25*lam*D);
				}

				// rotate rolling buffers to prepare column j+1:
				//  - the current column's old values become the west ones
				//  - the previous west buffer is recycled as the new snapshot
				//  - the east coefficients become the current coefficients
				#pragma omp single
				{
					if (j < Nc-1) {
						fp *oldwest = west;

						west = cur;
						cur  = (oldwest == NULL) ? bufB : oldwest;
						for (i=0; i<Nr; i++) {
							cur[i] = image[i + Nr*(j+1)];					// snapshot next column before it is updated
						}

						{
							double *tmpc = ccur;
							ccur  = ceast;
							ceast = tmpc;
						}
					}
				}
			}
		}

	}

	free(bufA); free(bufB);													// deallocate rolling column memory
	free(cA); free(cB);														// deallocate coefficient memory

}
