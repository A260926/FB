// Storage-precision sweep (verification tool only, not part of the product).
// Runs the Rodinia SRAD model twice on the same PGM frame:
//   phase A: state kept in full binary64, gray output stored to a file
//   phase B: state rounded every iteration to a binary64 with a truncated
//            mantissa (f stored fraction bits), gray output compared to A
// All arithmetic is double in both phases; only state storage precision
// differs. Derivatives are recomputed in the update pass to keep the memory
// footprint modest.

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

static uint64_t dbl_bits(double x){ uint64_t b; memcpy(&b, &x, 8); return b; }
static double bits_dbl(uint64_t b){ double x; memcpy(&x, &b, 8); return x; }

static double round_frac(double x, int frac){
	if(x == 0.0) return 0.0;
	uint64_t b = dbl_bits(x);
	int exp = (int)((b >> 52) & 0x7FF);
	if(exp == 0) return x;										// no subnormals in our state
	uint64_t fracmask = (1ULL << 52) - 1;
	uint64_t lowbits = fracmask >> frac;						// bits dropped
	if(lowbits == 0) return x;
	uint64_t f = b & fracmask;
	uint64_t low = f & lowbits;
	uint64_t half = lowbits >> 1;
	uint64_t rounded = f - low;
	int up = 0;
	if(low > half) up = 1;
	else if(low == half && ((f >> (52 - frac)) & 1)) up = 1;	// ties to even
	if(up){
		f = rounded + (lowbits + 1);
		if(f > fracmask){										// mantissa carry into exponent
			f = 0;
			exp++;
		}
	} else {
		f = rounded;
	}
	uint64_t nb = (b & ~(fracmask | (0x7FFULL << 52))) | ((uint64_t)exp << 52) | f;
	return bits_dbl(nb);
}

static unsigned char* read_pgm(const char* path, int* rows, int* cols){
	FILE* f = fopen(path, "rb");
	if(!f){ perror("open"); exit(2); }
	char m[2]; int w,h,mx;
	if(fread(m,1,2,f)!=2 || m[0]!='P' || (m[1]!='2'&&m[1]!='5')) exit(2);
	if(fscanf(f,"%d %d %d",&w,&h,&mx)!=3) exit(2);
	fgetc(f);
	long n=(long)w*h;
	unsigned char* buf=malloc(n);
	if(m[1]=='5'){ if(fread(buf,1,n,f)!=(size_t)n) exit(2); }
	else { for(long i=0;i<n;i++){ int v; if(fscanf(f,"%d",&v)!=1) exit(2); buf[i]=(unsigned char)v; } }
	fclose(f); *rows=h; *cols=w; return buf;
}

static double coeff_at(const double* img, long Nr, long Nc, long i, long j, double q0sqr){
	long k = i + Nr*j;
	double Jc = img[k];
	double Jn = img[(i==0?i:i-1)+Nr*j];
	double Js = img[(i==Nr-1?i:i+1)+Nr*j];
	double Jw = (j==0)?Jc:img[i+Nr*(j-1)];
	double Je = (j==Nc-1)?Jc:img[i+Nr*(j+1)];
	double n=Jn-Jc, s=Js-Jc, w=Jw-Jc, e=Je-Jc;
	double G2=(n*n+s*s+w*w+e*e)/(Jc*Jc);
	double L=(n+s+w+e)/Jc;
	double num=0.5*G2-(1.0/16.0)*L*L;
	double den=1.0+0.25*L;
	double qsqr=num/(den*den);
	double c;
	if(q0sqr == 0.0) c = 1.0;
	else { double d2=(qsqr-q0sqr)/(q0sqr*(1.0+q0sqr)); c=1.0/(1.0+d2); }
	if(c<0.0) c=0.0; else if(c>1.0) c=1.0;
	return c;
}

static void run_phase(const unsigned char* raw, long Nr, long Nc, int niter,
                      double lam, int frac, unsigned char* gray){
	long Ne = Nr*Nc;
	double* img = malloc(sizeof(double)*Ne);
	double* c   = malloc(sizeof(double)*Ne);
	if(!img||!c) exit(2);
	// PGM samples are row major; the model works in column-major layout.
	for(long j=0;j<Nc;j++)
		for(long i=0;i<Nr;i++){
			double v = exp((double)raw[i*Nc+j]/255.0);
			img[i+Nr*j] = (frac >= 52) ? v : round_frac(v, frac);
		}
	for(int it=0; it<niter; it++){
		double sum=0.0, sum2=0.0;
		for(long k=0;k<Ne;k++){ sum+=img[k]; sum2+=img[k]*img[k]; }
		double mean=sum/Ne, var=sum2/Ne-mean*mean, q0sqr=var/(mean*mean);
		for(long j=0;j<Nc;j++)
			for(long i=0;i<Nr;i++)
				c[i+Nr*j]=coeff_at(img,Nr,Nc,i,j,q0sqr);
		for(long j=0;j<Nc;j++){
			for(long i=0;i<Nr;i++){
				long k=i+Nr*j;
				double Jc=img[k];
				double Jn=img[(i==0?i:i-1)+Nr*j];
				double Js=img[(i==Nr-1?i:i+1)+Nr*j];
				double Jw=(j==0)?Jc:img[i+Nr*(j-1)];
				double Je=(j==Nc-1)?Jc:img[i+Nr*(j+1)];
				double cN=c[k];
				double cS=c[(i==Nr-1?i:i+1)+Nr*j];
				double cW=c[k];
				double cE=(j==Nc-1)?c[k]:c[i+Nr*(j+1)];
				double D=cN*(Jn-Jc)+cS*(Js-Jc)+cW*(Jw-Jc)+cE*(Je-Jc);
				double nv = Jc + 0.25*lam*D;
				img[k] = (frac >= 52) ? nv : round_frac(nv, frac);
			}
		}
	}
	for(long k=0;k<Ne;k++){
		long g = lround(log(img[k])*255.0);
		if(g<0) g=0; if(g>255) g=255;
		gray[k]=(unsigned char)g;
	}
	free(img); free(c);
}

int main(int argc, char** argv){
	if(argc < 6){ fprintf(stderr,"usage: %s pgm niter lambda rows cols [frac...]\n", argv[0]); return 2; }
	int rows, cols;
	unsigned char* raw = read_pgm(argv[1], &rows, &cols);
	int niter=atoi(argv[2]); double lam=atof(argv[3]);
	long Nr=atol(argv[4]), Nc=atol(argv[5]);
	if(rows!=Nr||cols!=Nc){ fprintf(stderr,"size mismatch\n"); return 2; }
	long Ne=Nr*Nc;
	unsigned char* refg=malloc(Ne);
	run_phase(raw,Nr,Nc,niter,lam,52,refg);
	for(int a=6;a<argc;a++){
		int frac=atoi(argv[a]);
		unsigned char* g=malloc(Ne);
		run_phase(raw,Nr,Nc,niter,lam,frac,g);
		long off=0; long maxd=0;
		for(long k=0;k<Ne;k++){
			long d=abs((int)g[k]-(int)refg[k]);
			if(d){ off++; if(d>maxd) maxd=d; }
		}
		int bytes=(1+11+frac+7)/8;
		printf("frac=%2d (%d B/value, %5.1f MB/frame): max|d|=%2ld off=%8ld/%ld (%8.5f%%)\n",
		       frac, bytes, Ne*bytes/1048576.0, maxd, off, Ne, 100.0*off/Ne);
		free(g);
	}
	free(raw); free(refg);
	return 0;
}
