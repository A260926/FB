#ifndef COMPAT_CBLAS_H
#define COMPAT_CBLAS_H
enum CBLAS_ORDER { CblasRowMajor = 101, CblasColMajor = 102 };
enum CBLAS_TRANSPOSE { CblasNoTrans = 111, CblasTrans = 112 };
inline void cblas_dgemm(CBLAS_ORDER, CBLAS_TRANSPOSE ta, CBLAS_TRANSPOSE tb, int M, int N, int K, double alpha, const double* A, int lda, const double* B, int ldb, double beta, double* C, int ldc)
{
    for (int i = 0; i < M; i++)
        for (int j = 0; j < N; j++)
        {
            double s = 0;
            for (int k = 0; k < K; k++)
            {
                double a = (ta == CblasNoTrans) ? A[i*lda+k] : A[k*lda+i];
                double b = (tb == CblasNoTrans) ? B[k*ldb+j] : B[j*ldb+k];
                s += a*b;
            }
            C[i*ldc+j] = alpha*s + (beta == 0 ? 0 : beta*C[i*ldc+j]);
        }
}
#endif
