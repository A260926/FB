// Independent high-accuracy SRAD reference for verification only.
// Same Rodinia model as the production tool (including its coefficient
// convention), but every state value lives in a full double array and the
// full-frame coefficient/derivative arrays are materialised, so there is no
// storage rounding and no rolling-buffer logic to share with the product.
//
// Usage: ref_srad <niter> <lambda> <rows> <cols> <input.pgm> <output.pgm>

#include <stdio.h>
#include <stdlib.h>
#include <math.h>

static int read_pgm(const char* path, int* rows, int* cols, unsigned char** out){
	FILE* f = fopen(path, "rb");
	if(!f) return -1;
	char magic[2];
	int w, h, maxv, ch;
	if(fread(magic, 1, 2, f) != 2 || magic[0] != 'P' ||
	   (magic[1] != '2' && magic[1] != '5')) return -1;
	if(fscanf(f, "%d %d %d", &w, &h, &maxv) != 3) return -1;
	ch = fgetc(f); (void)ch;
	long n = (long)w*h;
	unsigned char* buf = malloc(n);
	if(!buf) return -1;
	if(magic[1] == '5'){
		if((long)fread(buf, 1, n, f) != n) return -1;
	} else {
		for(long i=0;i<n;i++){ int v; if(fscanf(f, "%d", &v)!=1) return -1; buf[i]=(unsigned char)v; }
	}
	fclose(f);
	*rows = h; *cols = w; *out = buf;
	return 0;
}

static int write_pgm(const char* path, int rows, int cols, const double* gray){
	FILE* f = fopen(path, "w");
	if(!f) return -1;
	fprintf(f, "P2\n%d %d\n255\n", cols, rows);
	for(int i=0;i<rows;i++){
		for(int j=0;j<cols;j++){
			long v = lround(gray[i + (long)rows*j]);
			if(v < 0) v = 0; if(v > 255) v = 255;
			fprintf(f, "%ld ", v);
		}
		fprintf(f, "\n");
	}
	fclose(f);
	return 0;
}

int main(int argc, char** argv){
	if(argc != 7){ fprintf(stderr, "args\n"); return 2; }
	int niter = atoi(argv[1]);
	double lam = atof(argv[2]);
	int Nr = atoi(argv[3]), Nc = atoi(argv[4]);
	int rows, cols; unsigned char* raw;
	if(read_pgm(argv[5], &rows, &cols, &raw) || rows != Nr || cols != Nc){
		fprintf(stderr, "read fail\n"); return 2;
	}
	long Ne = (long)Nr*Nc;
	double* img = malloc(sizeof(double)*Ne);
	double* c   = malloc(sizeof(double)*Ne);
	double* dN  = malloc(sizeof(double)*Ne);
	double* dS  = malloc(sizeof(double)*Ne);
	double* dW  = malloc(sizeof(double)*Ne);
	double* dE  = malloc(sizeof(double)*Ne);
	if(!img || !c || !dN || !dS || !dW || !dE) return 2;

	// PGM samples are row major; the model works in column-major layout,
	// so transpose on load and on write-back.
	for(int j=0;j<Nc;j++)
		for(int i=0;i<Nr;i++)
			img[i + (long)Nr*j] = exp((double)raw[i*Nc + j]/255.0);

	for(int it=0; it<niter; it++){
		double sum=0.0, sum2=0.0;
		for(long k=0;k<Ne;k++){ sum += img[k]; sum2 += img[k]*img[k]; }
		double mean = sum/Ne;
		double var  = sum2/Ne - mean*mean;
		double q0sqr = var/(mean*mean);

		for(int j=0;j<Nc;j++){
			for(int i=0;i<Nr;i++){
				long k = i + (long)Nr*j;
				double Jc = img[k];
				double Jn = img[(i==0?i:i-1) + (long)Nr*j];
				double Js = img[(i==Nr-1?i:i+1) + (long)Nr*j];
				double Jw = (j==0)?Jc:img[i + (long)Nr*(j-1)];
				double Je = (j==Nc-1)?Jc:img[i + (long)Nr*(j+1)];
				double n = Jn-Jc, s = Js-Jc, w = Jw-Jc, e = Je-Jc;
				dN[k]=n; dS[k]=s; dW[k]=w; dE[k]=e;
				double G2 = (n*n+s*s+w*w+e*e)/(Jc*Jc);
				double L  = (n+s+w+e)/Jc;
				double num = 0.5*G2 - (1.0/16.0)*L*L;
				double den = 1.0 + 0.25*L;
				double qsqr = num/(den*den);
				double cc;
				if(q0sqr == 0.0){
					cc = 1.0;										// uniform ROI: derivatives are zero, coefficient immaterial
				} else {
					double d2 = (qsqr-q0sqr)/(q0sqr*(1.0+q0sqr));
					cc = 1.0/(1.0+d2);
				}
				if(cc < 0.0) cc = 0.0; else if(cc > 1.0) cc = 1.0;
				c[k] = cc;
			}
		}
		for(int j=0;j<Nc;j++){
			for(int i=0;i<Nr;i++){
				long k = i + (long)Nr*j;
				double cN = c[k];
				double cS = c[(i==Nr-1?i:i+1) + (long)Nr*j];
				double cW = c[k];
				double cE = (j==Nc-1)?c[k]:c[i + (long)Nr*(j+1)];
				double D = cN*dN[k] + cS*dS[k] + cW*dW[k] + cE*dE[k];
				img[k] = img[k] + 0.25*lam*D;
			}
		}
	}

	double* gray = malloc(sizeof(double)*Ne);
	for(long k=0;k<Ne;k++) gray[k] = log(img[k])*255.0;
	int rc = write_pgm(argv[6], Nr, Nc, gray);
	free(raw); free(img); free(c); free(dN); free(dS); free(dW); free(dE); free(gray);
	return rc ? 2 : 0;
}
