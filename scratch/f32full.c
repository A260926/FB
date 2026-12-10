// Write the gray output of a single storage-fraction run to a PGM,
// for direct comparison with the production binary.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

static uint64_t dbl_bits(double x){ uint64_t b; memcpy(&b,&x,8); return b; }
static double bits_dbl(uint64_t b){ double x; memcpy(&x,&b,8); return x; }
static double round_frac(double x, int frac){
	if(x==0.0) return 0.0;
	uint64_t b=dbl_bits(x); int exp=(int)((b>>52)&0x7FF);
	if(exp==0) return x;
	uint64_t fm=(1ULL<<52)-1; uint64_t lowbits=fm>>frac;
	if(!lowbits) return x;
	uint64_t f=b&fm; uint64_t low=f&lowbits; uint64_t half=lowbits>>1;
	uint64_t rounded=f-low; int up=0;
	if(low>half) up=1; else if(low==half && ((f>>(52-frac))&1)) up=1;
	if(up){ f=rounded+(lowbits+1); if(f>fm){ f=0; exp++; } } else f=rounded;
	return bits_dbl((b&~(fm|(0x7FFULL<<52)))|((uint64_t)exp<<52)|f);
}
static unsigned char* read_pgm(const char* p,int* rows,int* cols){
	FILE* f=fopen(p,"rb"); char m[2]; int w,h,mx;
	if(fread(m,1,2,f)!=2||m[0]!='P'||(m[1]!='2'&&m[1]!='5')) exit(2);
	if(fscanf(f,"%d %d %d",&w,&h,&mx)!=3) exit(2); fgetc(f);
	long n=(long)w*h; unsigned char* b=malloc(n);
	if(m[1]=='5'){ if(fread(b,1,n,f)!=(size_t)n) exit(2); }
	else for(long i=0;i<n;i++){ int v; if(fscanf(f,"%d",&v)!=1) exit(2); b[i]=(unsigned char)v; }
	fclose(f); *rows=h; *cols=w; return b;
}
static double coeff_at(const double* img,long Nr,long Nc,long i,long j,double q0){
	long k=i+Nr*j; double Jc=img[k];
	double Jn=img[(i==0?i:i-1)+Nr*j], Js=img[(i==Nr-1?i:i+1)+Nr*j];
	double Jw=(j==0)?Jc:img[i+Nr*(j-1)], Je=(j==Nc-1)?Jc:img[i+Nr*(j+1)];
	double n=Jn-Jc,s=Js-Jc,w=Jw-Jc,e=Je-Jc;
	double G2=(n*n+s*s+w*w+e*e)/(Jc*Jc), L=(n+s+w+e)/Jc;
	double qs=(0.5*G2-(1.0/16.0)*L*L)/((1+0.25*L)*(1+0.25*L));
	double c; if(q0==0.0) c=1.0; else c=1.0/(1.0+(qs-q0)/(q0*(1+q0)));
	if(c<0)c=0; if(c>1)c=1; return c;
}
int main(int argc,char**argv){
	if(argc!=7){ fprintf(stderr,"usage: %s in.pgm niter lambda rows cols out.pgm\n",argv[0]); return 2; }
	int rows,cols; unsigned char* raw=read_pgm(argv[1],&rows,&cols);
	int niter=atoi(argv[2]); double lam=atof(argv[3]);
	long Nr=atol(argv[4]),Nc=atol(argv[5]); long Ne=Nr*Nc;
	double* img=malloc(Ne*sizeof(double)); double* c=malloc(Ne*sizeof(double));
	// PGM samples are row major; the model works in column-major layout.
	for(long j=0;j<Nc;j++)
		for(long i=0;i<Nr;i++)
			img[i+Nr*j]=round_frac(exp((double)raw[i*Nc+j]/255.0),23);
	for(int it=0;it<niter;it++){
		double sum=0,sum2=0;
		for(long k=0;k<Ne;k++){ sum+=img[k]; sum2+=img[k]*img[k]; }
		double mean=sum/Ne,var=sum2/Ne-mean*mean,q0=var/(mean*mean);
		for(long j=0;j<Nc;j++) for(long i=0;i<Nr;i++) c[i+Nr*j]=coeff_at(img,Nr,Nc,i,j,q0);
		for(long j=0;j<Nc;j++) for(long i=0;i<Nr;i++){
			long k=i+Nr*j; double Jc=img[k];
			double Jn=img[(i==0?i:i-1)+Nr*j], Js=img[(i==Nr-1?i:i+1)+Nr*j];
			double Jw=(j==0)?Jc:img[i+Nr*(j-1)], Je=(j==Nc-1)?Jc:img[i+Nr*(j+1)];
			double cN=c[k],cS=c[(i==Nr-1?i:i+1)+Nr*j],cW=c[k],
			       cE=(j==Nc-1)?c[k]:c[i+Nr*(j+1)];
			double D=cN*(Jn-Jc)+cS*(Js-Jc)+cW*(Jw-Jc)+cE*(Je-Jc);
			img[k]=round_frac(Jc+0.25*lam*D,23);
		}
	}
	FILE* f=fopen(argv[6],"w"); fprintf(f,"P2\n%ld %ld\n255\n",Nc,Nr);
	for(long i=0;i<Nr;i++){ for(long j=0;j<Nc;j++){
		long g=lround(log(img[i+Nr*j])*255.0); if(g<0)g=0; if(g>255)g=255;
		fprintf(f,"%ld ",g);
	} fprintf(f,"\n"); }
	fclose(f); return 0;
}
