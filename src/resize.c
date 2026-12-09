#include <math.h>

#include "define.h"

//====================================================================================================100
//	RESIZE FUNCTIONS (column major storage: element (i,j) is data[j*rows+i])
//
//	The original tool tiles (repeats) the input when the output is larger and
//	crops when it is smaller. The wrapping rules are preserved exactly; only
//	the element type changed, plus a variant that fuses resize with the SRAD
//	extract step J = exp(I/255).
//====================================================================================================100

void resize_u8(const unsigned char* input, int input_rows, int input_cols,
               unsigned char* output, int output_rows, int output_cols){

	int i, j;
	int i2, j2;

	for(j=0, j2=0; j<output_cols; j++, j2++){
		if(j2>=input_cols){
			j2 = j2 - input_cols;
		}
		for(i=0, i2=0; i<output_rows; i++, i2++){
			if(i2>=input_rows){
				i2 = i2 - input_rows;
			}
			output[j*output_rows+i] = input[j2*input_rows+i2];
		}
	}

}

void resize_u8_extract(const unsigned char* input, int input_rows, int input_cols,
                       float* output, int output_rows, int output_cols){

	int i, j;
	int i2, j2;

	for(j=0, j2=0; j<output_cols; j++, j2++){
		if(j2>=input_cols){
			j2 = j2 - input_cols;
		}
		for(i=0, i2=0; i<output_rows; i++, i2++){
			if(i2>=input_rows){
				i2 = i2 - input_rows;
			}
			// J = exp(I/255); evaluate the transform in double and store the
			// rounded result, matching a high-precision reference as closely
			// as the float image representation allows
			output[j*output_rows+i] = (float)exp((double)input[j2*input_rows+i2] / 255.0);
		}
	}

}
