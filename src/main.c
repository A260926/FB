//====================================================================================================100
//	SRAD despeckling front end (pthreads CPU version)
//
//	Usage: srad <niter> <lambda> <rows> <cols> <threads> <input.pgm> <output.pgm>
//	The input image is expanded (by concatenating its parts) or cropped to rows x cols,
//	despeckled with <niter> SRAD iterations and written as a plain PGM.
//
//	With niter == 0 the pixels are passed through as raw gray levels: no
//	exponential/logarithmic round trip is performed, so every output pixel is
//	bit-identical to the corresponding input pixel.
//====================================================================================================100

#include <stdlib.h>
#include <stdio.h>
#include <math.h>

#include "define.h"

int main(int argc, char *argv []){

	long long time0, time1, time2, time3, time4, time5;

	unsigned char* image_ori;											// original input image (raw gray levels)
	int image_ori_rows;
	int image_ori_cols;
	long image_ori_elem;

	unsigned char* image_u8;											// working image at 8 bit (resize/passthrough)
	float* image;														// working image in the SRAD domain
	long Nr,Nc;															// IMAGE nbr of rows/cols
	long Ne;															// IMAGE nbr of elements
	int niter;															// nbr of iterations
	double lambda;														// update step size
	int r1,r2,c1,c2;													// row/col coordinates of uniform ROI
	int threads;														// nbr of threads

	time0 = get_time();

	//================================================================================80
	// 	GET INPUT PARAMETERS
	//================================================================================80

	if(argc != 8){
		printf("Usage: %s <niter> <lambda> <rows> <cols> <threads> <input.pgm> <output.pgm>\n", argv[0]);
		return 1;
	}
	niter = atoi(argv[1]);
	lambda = atof(argv[2]);
	Nr = atol(argv[3]);
	Nc = atol(argv[4]);
	threads = atoi(argv[5]);
	if(niter < 0 || !(lambda > 0) || Nr <= 0 || Nc <= 0 || threads <= 0){
		printf("ERROR: bad arguments\n");
		return 1;
	}

	//================================================================================80
	// 	READ IMAGE (RAW 8-BIT GRAY LEVELS, COLUMN MAJOR)
	//================================================================================80

	int hdr_rows, hdr_cols, hdr_maxval;
	if(read_pgm(argv[6], NULL, &hdr_rows, &hdr_cols, &hdr_maxval)){
		return 1;
	}
	image_ori_rows = hdr_rows;
	image_ori_cols = hdr_cols;
	image_ori_elem = (long)image_ori_rows * image_ori_cols;
	image_ori = (unsigned char*)malloc((size_t)image_ori_elem);
	if(image_ori == NULL){
		printf("ERROR: out of memory\n");
		return 1;
	}
	if(read_pgm(argv[6], image_ori, &hdr_rows, &hdr_cols, NULL)){
		printf("ERROR: could not read %s\n", argv[6]);
		return 1;
	}

	time1 = get_time();

	//================================================================================80
	// 	RESIZE IMAGE (COLUMN MAJOR STORAGE)
	//================================================================================80

	Ne = Nr*Nc;

	// ROI is the entire image
	r1 = 0;
	r2 = (int)Nr - 1;
	c1 = 0;
	c2 = (int)Nc - 1;

	if(niter == 0){

		// identity path: resize on raw bytes only, no floating point at all
		image_u8 = (unsigned char*)malloc((size_t)Ne);
		if(image_u8 == NULL){
			printf("ERROR: out of memory\n");
			return 1;
		}
		resize_u8(image_ori, image_ori_rows, image_ori_cols, image_u8, (int)Nr, (int)Nc);
		time2 = get_time();
		time3 = time2;
		time4 = time2;

		if(write_pgm(argv[7], image_u8, (int)Nr, (int)Nc, 255)){
			return 1;
		}

		free(image_u8);
		free(image_ori);

		time5 = get_time();
		printf("%.6f s : READ IMAGE FROM FILE\n",	(float)(time1-time0) / 1000000);
		printf("%.6f s : RESIZE, EXTRACT\n",		(float)(time2-time1) / 1000000);
		printf("%.6f s : COMPUTE\n",				(float)(time3-time2) / 1000000);
		printf("%.6f s : COMPRESS\n",				(float)(time4-time3) / 1000000);
		printf("%.6f s : SAVE IMAGE INTO FILE\n",	(float)(time5-time4) / 1000000);
		printf("Total time: %.6f s\n",				(float)(time5-time0) / 1000000);
		return 0;
	}

	// fused resize + extract: J = exp(I/255)
	image = (float*)malloc(sizeof(float) * Ne);
	if(image == NULL){
		printf("ERROR: out of memory\n");
		return 1;
	}
	resize_u8_extract(image_ori, image_ori_rows, image_ori_cols, image, (int)Nr, (int)Nc);
	free(image_ori);
	time2 = get_time();

	//================================================================================80
	// 	COMPUTE, COMPRESS
	//================================================================================80

	srad_iterate(image, Nr, Nc, niter, lambda, r1, r2, c1, c2, threads);
	time3 = get_time();

	image_u8 = (unsigned char*)malloc((size_t)Ne);
	if(image_u8 == NULL){
		printf("ERROR: out of memory\n");
		return 1;
	}
	srad_compress(image, image_u8, Ne);
	free(image);
	time4 = get_time();

	//================================================================================80
	// 	WRITE IMAGE AFTER PROCESSING
	//================================================================================80

	if(write_pgm(argv[7], image_u8, (int)Nr, (int)Nc, 255)){
		return 1;
	}

	free(image_u8);

	time5 = get_time();

	printf("%.6f s : READ IMAGE FROM FILE\n",	(float)(time1-time0) / 1000000);
	printf("%.6f s : RESIZE, EXTRACT\n",		(float)(time2-time1) / 1000000);
	printf("%.6f s : COMPUTE\n",				(float)(time3-time2) / 1000000);
	printf("%.6f s : COMPRESS\n",				(float)(time4-time3) / 1000000);
	printf("%.6f s : SAVE IMAGE INTO FILE\n",	(float)(time5-time4) / 1000000);
	printf("Total time: %.6f s\n",				(float)(time5-time0) / 1000000);

	return 0;

}
