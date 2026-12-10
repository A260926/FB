//====================================================================================================100
//	SRAD despeckling front end (OpenMP CPU version)
//
//	Usage: srad <niter> <lambda> <rows> <cols> <threads> <input.pgm> <output.pgm>
//	The input image is expanded (by concatenating its parts) or cropped to rows x cols,
//	despeckled with <niter> SRAD iterations and written as a plain PGM.
//====================================================================================================100

#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#ifdef _OPENMP
#include <omp.h>
#endif

#include "define.h"

int main(int argc, char *argv []){

	long long time0, time1, time2, time3, time4, time5;

	fp* image;																// image being processed
	long Nr,Nc;																// IMAGE nbr of rows/cols
	long Ne;																// IMAGE nbr of elements
	int niter;																// nbr of iterations
	fp lambda;																// update step size
	int r1,r2,c1,c2;														// row/col coordinates of uniform ROI
	int threads;															// nbr of threads
	int image_ori_rows;
	int image_ori_cols;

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
	Nr = atoi(argv[3]);
	Nc = atoi(argv[4]);
	threads = atoi(argv[5]);
	if(niter < 0 || !(lambda > 0) || Nr <= 0 || Nc <= 0 || threads <= 0){
		printf("ERROR: bad arguments\n");
		return 1;
	}

#ifdef _OPENMP
	omp_set_num_threads(threads);
#endif

	//================================================================================80
	// 	READ IMAGE
	//================================================================================80

	if(read_graphics_header(argv[6], &image_ori_rows, &image_ori_cols)){
		return 1;
	}

	//================================================================================80
	//	RESIZE IMAGE
	//
	//	When the requested size matches the file, the input is read directly
	//	into the single working buffer. When a resize is required the source is
	//	kept as one byte per pixel and released as soon as the working buffer
	//	has been built, so peak memory stays at one full-frame fp buffer.
	//================================================================================80

	Ne = Nr*Nc;
	image = (fp*)malloc(sizeof(fp) * Ne);
	if(image == NULL){
		printf("ERROR: out of memory\n");
		return 1;
	}

	if(image_ori_rows == Nr && image_ori_cols == Nc){
		if(read_graphics(argv[6], image, Nr, Nc, 1)){
			printf("ERROR: could not read %s\n", argv[6]);
			return 1;
		}
	}
	else{
		long image_ori_elem = (long)image_ori_rows * image_ori_cols;
		unsigned char* image_u8 = (unsigned char*)malloc(image_ori_elem);	// one byte per source pixel
		if(image_u8 == NULL){
			printf("ERROR: out of memory\n");
			return 1;
		}
		if(read_graphics_u8(argv[6], image_u8, image_ori_rows, image_ori_cols)){
			printf("ERROR: could not read %s\n", argv[6]);
			return 1;
		}
		resize_u8(image_u8, image_ori_rows, image_ori_cols, image, Nr, Nc);
		free(image_u8);													// source no longer needed
	}

	time1 = get_time();

	// ROI is the entire image
	r1 = 0;
	r2 = Nr - 1;
	c1 = 0;
	c2 = Nc - 1;

	//================================================================================80
	// 	EXTRACT, COMPUTE, COMPRESS
	//
	//	With zero iterations the output must be the input pixel for pixel, so
	//	the exponential/logarithmic transform is bypassed entirely: the image
	//	keeps its exact integer values and no floating-point round trip occurs.
	//================================================================================80

	if(niter > 0){
		srad_extract(image, Ne);
		time2 = get_time();

		srad_iterate(image, Nr, Nc, niter, lambda, r1, r2, c1, c2);
		time3 = get_time();

		srad_compress(image, Ne);
	}
	else{
		time2 = get_time();
		time3 = time2;
	}
	time4 = get_time();

	//================================================================================80
	// 	WRITE IMAGE AFTER PROCESSING
	//================================================================================80

	if(write_graphics(argv[7], image, Nr, Nc, 1, 255)){
		return 1;
	}

	free(image);

	time5 = get_time();

	printf("%.6f s : READ IMAGE FROM FILE\n",	(float)(time1-time0) / 1000000);
	printf("%.6f s : RESIZE, EXTRACT\n",		(float)(time2-time1) / 1000000);
	printf("%.6f s : COMPUTE\n",				(float)(time3-time2) / 1000000);
	printf("%.6f s : COMPRESS\n",				(float)(time4-time3) / 1000000);
	printf("%.6f s : SAVE IMAGE INTO FILE\n",	(float)(time5-time4) / 1000000);
	printf("Total time: %.6f s\n",				(float)(time5-time0) / 1000000);

	return 0;

}
