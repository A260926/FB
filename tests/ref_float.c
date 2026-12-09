// Naive, obviously-correct double-precision SRAD reference (test scaffolding).
// Whole-image arrays, single thread, column major storage. Same model and
// boundary rules as the production tool. Not part of the shipped binary.
// Usage: ref_srad <niter> <lambda> <rows> <cols> <in.pgm> <out.pgm>

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>

static int hdr_int(FILE* f, int* out){
	int ch;
	for(;;){
		ch = fgetc(f);
		if(ch == EOF) return -1;
		if(ch == '#'){ while(ch != '\n' && ch != EOF) ch = fgetc(f); continue; }
		if(!isspace(ch)) break;
	}
	ungetc(ch, f);
	return fscanf(f, "%d", out) == 1 ? 0 : -1;
}

int main(int argc, char** argv){
	if(argc != 7){ fprintf(stderr, "bad args\n"); return 2; }
	int niter = atoi(argv[1]);
	double lambda = atof(argv[2]);
	long Nr = atol(argv[3]), Nc = atol(argv[4]);
	FILE* f = fopen(argv[5], "rb");
	if(!f){ perror("open"); return 1; }
	char m[3];
	if(fread(m,1,2,f)!=2 || m[0]!='P' || (m[1]!='2'&&m[1]!='5')){ fprintf(stderr,"fmt\n"); return 1; }
	int magic = m[1]-'0', rows, cols, maxval;
	if(hdr_int(f,&cols)||hdr_int(f,&rows)||hdr_int(f,&maxval)){ return 1; }
	if(rows != Nr || cols != Nc){ fprintf(stderr,"size mismatch\n"); return 1; }
	fgetc(f);
	long Ne = Nr*Nc;
	float* J = malloc(sizeof(float)*Ne);
	for(long i=0;i<Nr;i++) for(long j=0;j<Nc;j++){
		int t;
		if(magic==2){ if(fscanf(f,"%d",&t)!=1) return 1; }
		else { t=fgetc(f); if(t==EOF) return 1; }
		J[i+Nr*j] = (float)exp((double)t/255.0);
	}
	fclose(f);

	double *dN=malloc(sizeof(double)*Ne), *dS=malloc(sizeof(double)*Ne),
	       *dW=malloc(sizeof(double)*Ne), *dE=malloc(sizeof(double)*Ne),
	       *c =malloc(sizeof(double)*Ne);
	long* iN=malloc(sizeof(long)*Nr), *iS=malloc(sizeof(long)*Nr);
	long* jW=malloc(sizeof(long)*Nc), *jE=malloc(sizeof(long)*Nc);
	for(long i=0;i<Nr;i++){ iN[i]=i-1; iS[i]=i+1; }
	for(long j=0;j<Nc;j++){ jW[j]=j-1; jE[j]=j+1; }
	iN[0]=0; iS[Nr-1]=Nr-1; jW[0]=0; jE[Nc-1]=Nc-1;
	long NeROI = Ne;

	for(int it=0; it<niter; it++){
		double sum=0;
	for(long kk=0;kk<Ne;kk++) sum += (double)J[kk];
				double mean = sum/(double)NeROI;
		double dev2=0;
		for(long k=0;k<Ne;k++){ double d=(double)J[k]-mean; dev2 += d*d; }
		double var = dev2/NeROI;
		double q0sqr = var/(mean*mean);

		for(long j=0;j<Nc;j++) for(long i=0;i<Nr;i++){
			long k=i+Nr*j;
			double Jc=(double)J[k];
			dN[k]=(double)J[iN[i]+Nr*j]-Jc;
			dS[k]=(double)J[iS[i]+Nr*j]-Jc;
			dW[k]=(double)J[i+Nr*jW[j]]-Jc;
			dE[k]=(double)J[i+Nr*jE[j]]-Jc;
			double G2=(dN[k]*dN[k]+dS[k]*dS[k]+dW[k]*dW[k]+dE[k]*dE[k])/(Jc*Jc);
			double L =(dN[k]+dS[k]+dW[k]+dE[k])/Jc;
			double num=0.5*G2-(1.0/16.0)*(L*L);
			double den=1.0+0.25*L;
			double qsqr=num/(den*den);
			double cv;
			if(q0sqr == 0.0){
				cv = 0.0;
			}
			else{
				den=(qsqr-q0sqr)/(q0sqr*(1.0+q0sqr));
				cv=1.0/(1.0+den);
			}
			c[k] = cv<0 ? 0 : (cv>1 ? 1 : cv);
		}
		for(long j=0;j<Nc;j++) for(long i=0;i<Nr;i++){
			long k=i+Nr*j;
			double cN=c[k], cS=c[iS[i]+Nr*j], cW=c[k], cE=c[i+Nr*jE[j]];
			double D=cN*dN[k]+cS*dS[k]+cW*dW[k]+cE*dE[k];
			J[k] = (float)((double)J[k] + 0.25*lambda*D);
		}
	}

	f = fopen(argv[6], "w");
	fprintf(f, "P2\n%ld %ld\n255\n", Nc, Nr);
	for(long i=0;i<Nr;i++){
		for(long j=0;j<Nc;j++){
			double g = log((double)J[i+Nr*j])*255.0;
			long v = (long)floor(g + 0.5);
			if(v<0) v=0; if(v>255) v=255;
			fprintf(f, "%ld ", v);
		}
		fprintf(f,"\n");
	}
	fclose(f);
	return 0;
}
