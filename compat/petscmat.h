#ifndef COMPAT_PETSCMAT_H
#define COMPAT_PETSCMAT_H
#include <stdexcept>
typedef struct _compat_Mat* Mat;
enum { PETSC_COMM_SELF = 0 };
enum MatAssemblyType { MAT_FINAL_ASSEMBLY = 0 };
inline int MatCreateSeqAIJWithArrays(int, int, int, int*, int*, double*, Mat*) { throw std::runtime_error("PETSc not available in this build"); }
inline int MatAssemblyBegin(Mat, MatAssemblyType) { return 0; }
inline int MatAssemblyEnd(Mat, MatAssemblyType) { return 0; }
inline int MatInvertVariableBlockDiagonal(Mat, int, const int*, double*) { return 0; }
inline int MatDestroy(Mat*) { return 0; }
#endif
