// Compare two P2/P5 PGMs pixel by pixel (test scaffolding).
// Reports total pixels, count at |diff|>=1, count at |diff|>=2, max abs diff.
#include <stdio.h>
#include <stdlib.h>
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
static unsigned char* load(const char* path, int* R, int* C){
	FILE* f = fopen(path,"rb");
	if(!f){ perror(path); exit(2); }
	char m[3];
	if(fread(m,1,2,f)!=2||m[0]!='P'||(m[1]!='2'&&m[1]!='5')){ fprintf(stderr,"fmt\n"); exit(2);}
	int magic=m[1]-'0', rows, cols, mv;
	if(hdr_int(f,&cols)||hdr_int(f,&rows)||hdr_int(f,&mv)) exit(2);
	fgetc(f);
	unsigned char* d = malloc((size_t)rows*cols);
	for(int k=0;k<rows*cols;k++){
		int t;
		if(magic==2){ if(fscanf(f,"%d",&t)!=1) exit(2);}
		else { t=fgetc(f); if(t==EOF) exit(2);}
		d[k]=(unsigned char)t;
	}
	fclose(f);
	*R=rows; *C=cols;
	return d;
}
int main(int argc, char** argv){
	if(argc!=3){ fprintf(stderr,"usage: cmp_pgm a b\n"); return 2; }
	int r1,c1,r2,c2;
	unsigned char* a=load(argv[1],&r1,&c1);
	unsigned char* b=load(argv[2],&r2,&c2);
	if(r1!=r2||c1!=c2){ fprintf(stderr,"size mismatch\n"); return 2; }
	long n=(long)r1*c1, d1=0, d2=0, maxd=0, sum=0;
	for(long k=0;k<n;k++){
		long d = (long)a[k]-(long)b[k]; if(d<0) d=-d;
		if(d>=1) d1++;
		if(d>=2) d2++;
		if(d>maxd) maxd=d;
		sum += d;
	}
	printf("pixels=%ld diff_ge1=%ld (%.4f%%) diff_ge2=%ld maxdiff=%ld meanabs=%.6f\n",
	       n, d1, 100.0*d1/n, d2, maxd, (double)sum/n);
	free(a); free(b);
	return (maxd <= 1 && (double)d1/n <= 0.001) ? 0 : 3;
}
