#include <stdbool.h>
#ifndef _LIBLINEAR_H
#define _LIBLINEAR_H

#define LIBLINEAR_VERSION 250

#ifdef __cplusplus
extern "C" {
#endif

extern int liblinear_version;

struct feature_node
{
	int index;
	double value;
};

struct problem
{
	int l, n;
	double *y;
	struct feature_node **x;
	double bias;            /* < 0 if no bias term */
};

enum { L2R_LR, L2R_L2LOSS_SVC_DUAL, L2R_L2LOSS_SVC, L2R_L1LOSS_SVC_DUAL, MCSVM_CS, L1R_L2LOSS_SVC, L1R_LR, L2R_LR_DUAL, L2R_L2LOSS_SVR = 11, L2R_L2LOSS_SVR_DUAL, L2R_L1LOSS_SVR_DUAL, ONECLASS_SVM = 21 }; /* solver_type */

struct parameter
{
	int solver_type;

	/* these are for training only */
	double eps;             /* stopping tolerance */
	double C;
	int nr_weight;
	int *weight_label;
	double* weight;
	double p;
	double nu;
	double *init_sol;
	int regularize_bias;
	bool w_recalc;		/* for -s 1, 3; may be extended to -s 12, 13, 21 */
};

struct model
{
	struct parameter param;
	int nr_class;           /* number of classes */
	int nr_feature;
	double *w;
	int *label;             /* label of each class */
	double bias;
	double rho;             /* one-class SVM only */
};

struct model* train(const struct problem *prob, const struct parameter *param);
void cross_validation(const struct problem *prob, const struct parameter *param, int nr_fold, double *target);
void find_parameters(const struct problem *prob, const struct parameter *param, int nr_fold, double start_C, double start_p, double *best_C, double *best_p, double *best_score);

double predict_values(const struct model *model_, const struct feature_node *x, double* dec_values);
double predict(const struct model *model_, const struct feature_node *x);
double predict_probability(const struct model *model_, const struct feature_node *x, double* prob_estimates);

/*
 * Batch prediction for the Python scoring service.
 *
 * Scores l instances in a single call with the same semantics as
 * predict_values()/predict_probability() (weight layout, feature-index
 * truncation at nr_feature, bias row, one-class rho and label tie-breaking
 * are all identical). Inputs are passed directly as either:
 *   - dense strided arrays (sparse == 0): x_ptr with l*d values of
 *     x_dtype (4 = float, 8 = double); row_stride/feat_stride are byte
 *     strides (supports row-major, column-major and sliced views); d is
 *     the number of columns (columns beyond nr_feature are ignored).
 *   - CSR arrays (sparse != 0): indptr (l+1 entries, indptr_dtype 4/8),
 *     indices (nnz zero-based entries, index_dtype 4/8) and csr_data
 *     (nnz values, data_dtype 4/8). Indices need not be sorted; entries
 *     whose 1-based index exceeds nr_feature are ignored.
 *
 * Outputs are caller-allocated:
 *   dec_out   : l*nr_w doubles (nr_w follows the predict_values rule)
 *   label_out : l doubles, each the label returned by predict_values
 *               (regression/one-class values included, as doubles)
 *   prob_out  : l*nr_class doubles, or NULL; when non-NULL the exact
 *               predict_probability() sigmoid/normalize formulas are applied
 *
 * Returns 0 on success, -1 on invalid arguments.
 */
int batch_predict(const struct model *model_, int l, int sparse,
                  const void *x_ptr, int x_dtype, long long row_stride, long long feat_stride, int d,
                  const void *indptr, int indptr_dtype,
                  const void *indices, int index_dtype,
                  const void *csr_data, int data_dtype,
                  double *dec_out, double *label_out, double *prob_out);

int save_model(const char *model_file_name, const struct model *model_);
struct model *load_model(const char *model_file_name);

int get_nr_feature(const struct model *model_);
int get_nr_class(const struct model *model_);
void get_labels(const struct model *model_, int* label);
double get_decfun_coef(const struct model *model_, int feat_idx, int label_idx);
double get_decfun_bias(const struct model *model_, int label_idx);
double get_decfun_rho(const struct model *model_);

void free_model_content(struct model *model_ptr);
void free_and_destroy_model(struct model **model_ptr_ptr);
void destroy_param(struct parameter *param);

const char *check_parameter(const struct problem *prob, const struct parameter *param);
int check_probability_model(const struct model *model);
int check_regression_model(const struct model *model);
int check_oneclass_model(const struct model *model);
void set_print_string_function(void (*print_func) (const char*));

#ifdef __cplusplus
}
#endif

#endif /* _LIBLINEAR_H */

