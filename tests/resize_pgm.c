// Resize a PGM by the original tool's tile/crop wrapping rules (test helper).
// Usage: resize_pgm <in.pgm> <out_rows> <out_cols> <out.pgm>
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
int main(int argc, char** argv){
	if(argc != 5){ fprintf(stderr, "usage: resize_pgm in rows cols out\n"); return 2; }
	int Or, Oc, Nr = atoi(argv[2]), Nc = atoi(argv[3]);
	FILE* f = fopen(argv[1], "rb");
	char m[3];
	if(fread(m,1,2,f)!=2||m[0]!='P'||(m[1]!='2'&&m[1]!='5')){ fprintf(stderr,"fmt\n"); return 1;}
	int magic=m[1]-'0', mv;
	if(hdr_int(f,&Oc)||hdr_int(f,&Or)||hdr_int(f,&mv)) return 1;
	fgetc(f);
	unsigned char* in = malloc((size_t)Or*Oc);
	for(int i=0;i<Or;i++) for(int j=0;j<Oc;j++){
		int t;
		if(magic==2){ if(fscanf(f,"%d",&t)!=1) return 1;} else { t=fgetc(f);}
		in[j*Or+i]=(unsigned char)t;	// column major, matching read_pgm
	}
	fclose(f);
	FILE* o = fopen(argv[4], "w");
	fprintf(o, "P2\n%d %d\n255\n", Nc, Nr);
	for(int i=0;i<Nr;i++){
		int i2 = i % Or;
		for(int j=0;j<Nc;j++){
			int j2 = j % Oc;
			fprintf(o, "%d ", in[j2*Or+i2]);	// column-major source, row-major emit
		}
		fprintf(o, "\n");
	}
	fclose(o);
	return 0;
}
