//====================================================================================================100
//	PGM INPUT/OUTPUT (plain "P2" and raw "P5", maxval <= 255)
//	Pixels are kept as raw unsigned char gray levels, column major in memory.
//====================================================================================================100

#include <stdio.h>
#include <ctype.h>
#include <stdlib.h>

#include "define.h"

static int next_header_int(FILE* fid, int* out){

	int ch;

	// skip whitespace and comment lines
	for(;;){
		ch = fgetc(fid);
		if(ch == EOF){
			return -1;
		}
		if(ch == '#'){
			while(ch != '\n' && ch != EOF){
				ch = fgetc(fid);
			}
			continue;
		}
		if(!isspace(ch)){
			break;
		}
	}
	ungetc(ch, fid);
	return fscanf(fid, "%d", out) == 1 ? 0 : -1;

}

static FILE* open_and_parse(const char* filename, int* magic, int* rows, int* cols, int* maxval){

	FILE* fid;
	char m[3] = {0, 0, 0};

	fid = fopen(filename, "rb");
	if( fid == NULL ){
		printf( "The file was not opened for reading\n" );
		return NULL;
	}

	if(fread(m, 1, 2, fid) != 2 || m[0] != 'P' || (m[1] != '2' && m[1] != '5')){
		printf( "Unsupported image format (need P2 or P5 PGM)\n" );
		fclose(fid);
		return NULL;
	}
	*magic = m[1] - '0';

	if(next_header_int(fid, cols) || next_header_int(fid, rows) || next_header_int(fid, maxval)
		|| *cols <= 0 || *rows <= 0 || *maxval <= 0 || *maxval > 255){
		printf( "Bad PGM header\n" );
		fclose(fid);
		return NULL;
	}
	fgetc(fid);	// single whitespace after maxval

	return fid;

}

int read_pgm(const char* filename, unsigned char* data,
             int* out_rows, int* out_cols, int* out_maxval){

	FILE* fid;
	int i, j;
	int temp;
	int magic, rows, cols, maxval;

	fid = open_and_parse(filename, &magic, &rows, &cols, &maxval);
	if(fid == NULL){
		return -1;
	}

	for(i=0; i<rows; i++){
		for(j=0; j<cols; j++){
			if(magic == 2){
				if(fscanf(fid, "%d", &temp) != 1){
					fclose(fid);
					return -1;
				}
			}
			else{
				temp = fgetc(fid);
				if(temp == EOF){
					fclose(fid);
					return -1;
				}
			}
			// column major in memory (MATLAB layout used by the original tool)
			if(data != NULL){
				data[j*rows+i] = (unsigned char)temp;
			}
		}
	}

	fclose(fid);
	*out_rows = rows;
	*out_cols = cols;
	if(out_maxval != NULL){
		*out_maxval = maxval;
	}
	return 0;

}

int write_pgm(const char* filename, const unsigned char* data,
              int rows, int cols, int data_range){

	FILE* fid;
	int i, j;
	// one output row is at most 4 chars per gray level ("%d ")
	char* linebuf;
	size_t pos;

	fid = fopen(filename, "w");
	if( fid == NULL ){
		printf( "The file was not created/opened for writing\n" );
		return -1;
	}
	// keep the output buffered so we do not pay one fprintf call per pixel
	setvbuf(fid, NULL, _IOFBF, 1 << 16);

	fprintf(fid, "P2\n");
	fprintf(fid, "%d %d\n", cols, rows);
	fprintf(fid, "%d\n", data_range);

	linebuf = (char*)malloc((size_t)cols * 4 + 1);
	if(linebuf == NULL){
		fclose(fid);
		return -1;
	}

	for(i=0; i<rows; i++){
		pos = 0;
		for(j=0; j<cols; j++){
			int v = data[j*rows+i];
			// hand-rolled itoa: values are guaranteed in 0..255
			if(v >= 100){
				linebuf[pos++] = (char)('0' + v/100);
				linebuf[pos++] = (char)('0' + (v/10)%10);
				linebuf[pos++] = (char)('0' + v%10);
			}
			else if(v >= 10){
				linebuf[pos++] = (char)('0' + v/10);
				linebuf[pos++] = (char)('0' + v%10);
			}
			else{
				linebuf[pos++] = (char)('0' + v);
			}
			linebuf[pos++] = ' ';
		}
		linebuf[pos++] = '\n';
		fwrite(linebuf, 1, pos, fid);
	}

	free(linebuf);
	fclose(fid);
	return 0;

}
