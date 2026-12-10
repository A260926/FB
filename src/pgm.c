//====================================================================================================100
//	PGM INPUT/OUTPUT (plain "P2" and raw "P5", maxval <= 255)
//====================================================================================================100

#include <stdio.h>
#include <ctype.h>
#include <math.h>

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

int read_graphics_header(const char* filename, int* rows, int* cols){

	int magic, maxval;
	FILE* fid = open_and_parse(filename, &magic, rows, cols, &maxval);
	if(fid == NULL){
		return -1;
	}
	fclose(fid);
	return 0;

}

int read_graphics(	const char* filename,
					fp* input,
					int data_rows,
					int data_cols,
					int major){

	FILE* fid;
	int i, j;
	int temp;
	int magic, rows, cols, maxval;

	fid = open_and_parse(filename, &magic, &rows, &cols, &maxval);
	if(fid == NULL){
		return -1;
	}
	if(rows != data_rows || cols != data_cols){
		printf( "Image size mismatch\n" );
		fclose(fid);
		return -1;
	}

	for(i=0; i<data_rows; i++){
		for(j=0; j<data_cols; j++){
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
			if(major==0){													// row major in memory (C)
				input[i*data_cols+j] = (fp)temp;
			}
			else{															// column major in memory (MATLAB)
				input[j*data_rows+i] = (fp)temp;
			}
		}
	}

	fclose(fid);
	return 0;

}

int read_graphics_u8(const char* filename,
                     unsigned char* input,
                     int data_rows,
                     int data_cols){

	FILE* fid;
	int i, j;
	int temp;
	int magic, rows, cols, maxval;

	fid = open_and_parse(filename, &magic, &rows, &cols, &maxval);
	if(fid == NULL){
		return -1;
	}
	if(rows != data_rows || cols != data_cols){
		printf( "Image size mismatch\n" );
		fclose(fid);
		return -1;
	}

	// raw sample order (row major), one byte per pixel: used by the resize
	// path so the source frame does not need a full fp-sized buffer
	for(i=0; i<data_rows; i++){
		for(j=0; j<data_cols; j++){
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
			input[i*data_cols+j] = (unsigned char)temp;
		}
	}

	fclose(fid);
	return 0;

}

int write_graphics(	const char* filename,
					fp* input,
					int data_rows,
					int data_cols,
					int major,
					int data_range){

	FILE* fid;
	int i, j;

	fid = fopen(filename, "w");
	if( fid == NULL ){
		printf( "The file was not created/opened for writing\n" );
		return -1;
	}

	fprintf(fid, "P2\n");
	fprintf(fid, "%d %d\n", data_cols, data_rows);
	fprintf(fid, "%d\n", data_range);

	if(major==0){
		for(i=0; i<data_rows; i++){
			for(j=0; j<data_cols; j++){
				fprintf(fid, "%d ", (int)lround((double)input[i*data_cols+j]));
			}
			fprintf(fid, "\n");
		}
	}
	else{
		for(i=0; i<data_rows; i++){
			for(j=0; j<data_cols; j++){
				fprintf(fid, "%d ", (int)lround((double)input[j*data_rows+i]));
			}
			fprintf(fid, "\n");
		}
	}

	fclose(fid);
	return 0;

}
