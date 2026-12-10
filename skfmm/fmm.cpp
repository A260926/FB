// This file provides the interface between Python and the C++
// implementation of the fast marching method.
//
// NumPy arrays are read through the non-owning views in field_view.h,
// so strided, transposed or single-precision inputs are addressed in
// place without allocating a full-size double copy. Only genuine
// array-likes (e.g. Python lists) fall back to the historical
// PyArray_FROMANY conversion, which is also what produces the original
// type/shape error messages.

#include "Python.h"
#include "numpy/ndarrayobject.h"

#ifndef NPY_IN_ARRAY
#define NPY_IN_ARRAY NPY_ARRAY_IN_ARRAY
#endif

#include "field_view.h"
#include "base_marcher.h"
#include "distance_marcher.h"
#include "travel_time_marcher.h"
#include "extension_velocity_marcher.h"

#include <stdexcept>
#include <vector>

#define DISTANCE              0
#define TRAVEL_TIME           1
#define EXTENSION_VELOCITY    2

static PyObject *distance_method(PyObject *self, PyObject *args);

static PyMethodDef fmm_methods[] =
{
    {"cFastMarcher", (PyCFunction)distance_method, METH_VARARGS,
     "Entry point for scikit-fmm c extension"
     "Use the python wrapper to this function"
    },
    {NULL, NULL, 0, NULL}
};

static struct PyModuleDef moduledef = {
    PyModuleDef_HEAD_INIT,
    "cfmm",                               /* m_name */
    "c extension module for scikit-fmm",  /* m_doc */
    -1,                                   /* m_size */
    fmm_methods,                          /* m_methods */
    NULL,                                 /* m_reload */
    NULL,                                 /* m_traverse */
    NULL,                                 /* m_clear */
    NULL,                                 /* m_free */
};

PyMODINIT_FUNC
PyInit_cfmm(void)
{
  PyObject* m = PyModule_Create(&moduledef);

  if (m == NULL)
    return NULL;

  import_array();
  return m;
}

namespace {

// A view plus an optional temporary array created when the input was not
// already an ndarray (the historical PyArray_FROMANY conversion path).
// tmp must be Py_XDECREF'd once the marcher has finished.
struct DoubleHolder
{
  DoubleField view;
  PyArrayObject *tmp = nullptr;
};

struct MaskHolder
{
  MaskField view;
  PyArrayObject *tmp = nullptr;
};

DoubleField::Kind doubleKind(int typeNum, bool &supported)
{
  supported = true;
  switch (typeNum) {
    case NPY_DOUBLE: return DoubleField::F64;
    case NPY_FLOAT:  return DoubleField::F32;
    case NPY_HALF:   return DoubleField::F16;
    case NPY_INT8:   return DoubleField::I8;
    case NPY_UINT8:  return DoubleField::U8;
    case NPY_INT16:  return DoubleField::I16;
    case NPY_UINT16: return DoubleField::U16;
    case NPY_INT32:  return DoubleField::I32;
    case NPY_UINT32: return DoubleField::U32;
    case NPY_INT64:  return DoubleField::I64;
    case NPY_UINT64: return DoubleField::U64;
    case NPY_BOOL:   return DoubleField::BOOL;
    default:         supported = false; return DoubleField::F64;
  }
}

MaskField::Kind maskKind(int typeNum, bool &supported)
{
  supported = true;
  switch (typeNum) {
    case NPY_BOOL:
    case NPY_UINT8:
    case NPY_INT8:   return MaskField::BYTE;
    case NPY_INT16:
    case NPY_UINT16: return MaskField::INT16;
    case NPY_INT32:
    case NPY_UINT32: return MaskField::INT32;
    case NPY_INT64:
    case NPY_UINT64: return MaskField::INT64;
    case NPY_FLOAT:  return MaskField::FLOAT32;
    case NPY_DOUBLE: return MaskField::FLOAT64;
    default:         supported = false; return MaskField::INT64;
  }
}

// Build a zero-copy view over a numeric ndarray.
DoubleField viewOfDoubleArray(PyArrayObject *arr)
{
  int ndim = PyArray_NDIM(arr);
  int shape[FMM_MAX_DIM];
  int64_t strides[FMM_MAX_DIM];
  for (int i = 0; i < ndim; ++i) {
    shape[i] = static_cast<int>(PyArray_DIM(arr, i));
    strides[i] = static_cast<int64_t>(PyArray_STRIDE(arr, i));
  }
  bool supported;
  DoubleField::Kind kind = doubleKind(PyArray_TYPE(arr), supported);
  if (!supported) {
    // Should not happen: callers fall back to conversion in this case.
    throw std::runtime_error("unsupported array dtype");
  }
  return DoubleField(PyArray_DATA(arr), ndim, shape, strides, kind);
}

// Only native-endian, element-aligned numeric arrays are read in place.
// Byte-swapped or unaligned inputs (e.g. some structured-field views) fall
// back to the historical PyArray_FROMANY conversion, which yields a native,
// aligned copy; ordinary arrays always satisfy both conditions.
bool canViewInPlace(PyArrayObject *arr)
{
  return PyArray_ISNOTSWAPPED(arr) && PyArray_IS_ALIGNED(arr);
}

MaskField viewOfMaskArray(PyArrayObject *arr)
{
  int ndim = PyArray_NDIM(arr);
  int shape[FMM_MAX_DIM];
  int64_t strides[FMM_MAX_DIM];
  for (int i = 0; i < ndim; ++i) {
    shape[i] = static_cast<int>(PyArray_DIM(arr, i));
    strides[i] = static_cast<int64_t>(PyArray_STRIDE(arr, i));
  }
  bool supported;
  MaskField::Kind kind = maskKind(PyArray_TYPE(arr), supported);
  if (!supported) throw std::runtime_error("unsupported mask dtype");
  return MaskField(PyArray_DATA(arr), ndim, shape, strides, kind);
}

// Acquire a double field. Numeric ndarrays are viewed in place; anything
// else is converted exactly as PyArray_FROMANY used to. On failure the
// historical ValueError message is raised and false is returned.
bool acquireDouble(PyObject *obj, int minDim, int maxDim,
                   const char *errMsg, DoubleHolder &out)
{
  if (PyArray_Check(obj)) {
    PyArrayObject *arr = reinterpret_cast<PyArrayObject *>(obj);
    int ndim = PyArray_NDIM(arr);
    bool supported;
    doubleKind(PyArray_TYPE(arr), supported);
    if (supported && ndim >= minDim && ndim <= maxDim &&
        canViewInPlace(arr)) {
      out.view = viewOfDoubleArray(arr);
      return true;
    }
  }
  PyArrayObject *conv = reinterpret_cast<PyArrayObject *>(
      PyArray_FROMANY(obj, NPY_DOUBLE, minDim, maxDim, NPY_IN_ARRAY));
  if (!conv) {
    PyErr_SetString(PyExc_ValueError, errMsg);
    return false;
  }
  out.tmp = conv;
  out.view = viewOfDoubleArray(conv);
  return true;
}

bool acquireMask(PyObject *obj, int minDim, int maxDim,
                 const char *errMsg, MaskHolder &out)
{
  // Python None denotes the all-zero mask used when no cells are masked.
  if (obj == Py_None)
  {
    out.view = MaskField();
    return true;
  }
  if (PyArray_Check(obj)) {
    PyArrayObject *arr = reinterpret_cast<PyArrayObject *>(obj);
    int ndim = PyArray_NDIM(arr);
    bool supported;
    maskKind(PyArray_TYPE(arr), supported);
    if (supported && ndim >= minDim && ndim <= maxDim &&
        canViewInPlace(arr)) {
      out.view = viewOfMaskArray(arr);
      return true;
    }
  }
  PyArrayObject *conv = reinterpret_cast<PyArrayObject *>(
      PyArray_FROMANY(obj, NPY_LONGLONG, minDim, maxDim, NPY_IN_ARRAY));
  if (!conv) {
    PyErr_SetString(PyExc_ValueError, errMsg);
    return false;
  }
  out.tmp = conv;
  out.view = viewOfMaskArray(conv);
  return true;
}

} // namespace

static PyObject *distance_method(PyObject *self, PyObject *args)
{
  // when we get here we should have:
  // -- phi, dx, flag, and speed
  // -- and the input error checking should be done

  PyObject *pphi, *pdx, *pflag, *pspeed, *pext_mask;
  int       self_test, mode, order, periodic;
  PyArrayObject *dx = nullptr, *distance = nullptr, *f_ext = nullptr;
  double narrow=0;
  f_ext    = 0;

  if (!PyArg_ParseTuple(args, "OOOOOiiidi", &pphi, &pdx, &pflag,
                        &pspeed, &pext_mask, &self_test, &mode,
                        &order, &narrow, &periodic))
  {
    return NULL;
  }

  if (! (self_test==0 || self_test==1))
  {
    PyErr_SetString(PyExc_ValueError, "self_test must be 0 or 1");
    return NULL;
  }


  if (! (order==1 || order==2))
  {
    PyErr_SetString(PyExc_ValueError, "order must be 1 or 2");
    return NULL;
  }

  if (! (mode==DISTANCE ||
         mode==TRAVEL_TIME ||
         mode==EXTENSION_VELOCITY))
  {
    PyErr_SetString(PyExc_ValueError, "invalid mode flag");
    return NULL;
  }

  DoubleHolder phiH, speedH;
  MaskHolder flagH, extMaskH;

  if (!acquireDouble(pphi, 1, 10,
                     "phi must be a 1 to 12-D array of doubles", phiH))
    return NULL;

  dx = (PyArrayObject *)PyArray_FROMANY(pdx, NPY_DOUBLE, 1,
                                        1, NPY_IN_ARRAY);
  if (!dx)
  {
    PyErr_SetString(PyExc_ValueError, "dx must be a 1D array of doubles");
    Py_XDECREF(phiH.tmp);
    return NULL;
  }

  if (!acquireMask(pflag, 1, 10,
                   "flag must be a 1D to 12-D array of integers", flagH))
  {
    Py_XDECREF(phiH.tmp);
    Py_DECREF(dx);
    return NULL;
  }

  // ndarray describing the logical phi shape (the original object when it
  // was already an ndarray, otherwise the conversion temporary).
  PyArrayObject *phiArr = PyArray_Check(pphi)
      ? reinterpret_cast<PyArrayObject *>(pphi) : phiH.tmp;
  int ndim = PyArray_NDIM(phiArr);

  if (mode == TRAVEL_TIME || mode == EXTENSION_VELOCITY)
  {
    if (!acquireDouble(pspeed, 1, 10,
                       "speed must be a 1D to 12-D array of doubles",
                       speedH))
    {
      Py_XDECREF(phiH.tmp);
      Py_XDECREF(flagH.tmp);
      Py_DECREF(dx);
      return NULL;
    }

    PyArrayObject *speedArr = PyArray_Check(pspeed)
        ? reinterpret_cast<PyArrayObject *>(pspeed) : speedH.tmp;
    if (! PyArray_SAMESHAPE(phiArr, speedArr))
    {
      PyErr_SetString(PyExc_ValueError,
                      "phi and speed must have the same shape");
      Py_XDECREF(phiH.tmp);
      Py_XDECREF(flagH.tmp);
      Py_XDECREF(speedH.tmp);
      Py_DECREF(dx);
      return NULL;
    }
  }

  if (! (ndim==PyArray_DIM(dx,0)))
  {
    PyErr_SetString(PyExc_ValueError, "dx must be of length len(phi.shape)");
    Py_XDECREF(phiH.tmp);
    Py_XDECREF(flagH.tmp);
    Py_XDECREF(speedH.tmp);
    Py_DECREF(dx);
    return NULL;
  }

  int shape[MaximumDimension];
  npy_intp shape2[MaximumDimension];
  for (int i=0; i<ndim; i++)
  {
    npy_intp dim = PyArray_DIM(phiArr, i);
    shape[i] = static_cast<int>(dim);
    shape2[i] = dim;
  }

  // dx is a tiny 1D array (one entry per dimension, at most 12) so the
  // historical conversion is retained without affecting the budget.
  std::vector<double> dxVec(PyArray_DIM(dx,0));
  for (Py_ssize_t i=0; i<PyArray_DIM(dx,0); i++)
  {
    double d = *reinterpret_cast<double *>(PyArray_GETPTR1(dx,i));
    dxVec[static_cast<std::size_t>(i)] = d;
    if (d<=0.0)
    {
      PyErr_SetString(PyExc_ValueError, "dx must be greater than zero");
      Py_XDECREF(phiH.tmp);
      Py_XDECREF(flagH.tmp);
      Py_XDECREF(speedH.tmp);
      Py_DECREF(dx);
      return NULL;
    }
  }

  PyArrayObject *flagArr = PyArray_Check(pflag)
      ? reinterpret_cast<PyArrayObject *>(pflag) : flagH.tmp;
  // a None flag is the implicit all-zero mask and has no array shape
  if (pflag != Py_None && ! PyArray_SAMESHAPE(phiArr, flagArr))
  {
    PyErr_SetString(PyExc_ValueError, "phi and flag must have the same shape");
    Py_XDECREF(phiH.tmp);
    Py_XDECREF(flagH.tmp);
    Py_XDECREF(speedH.tmp);
    Py_DECREF(dx);
    return NULL;
  }

  // make a new array for the return value
  distance = (PyArrayObject *)PyArray_ZEROS(ndim, shape2, NPY_DOUBLE, 0);
  if (! distance) {
    Py_XDECREF(phiH.tmp);
    Py_XDECREF(flagH.tmp);
    Py_XDECREF(speedH.tmp);
    Py_DECREF(dx);
    return NULL;
  }

  if (mode == EXTENSION_VELOCITY)
  {
    f_ext = (PyArrayObject *)PyArray_ZEROS(ndim, shape2, NPY_DOUBLE, 0);
    if (! f_ext) {
      Py_XDECREF(phiH.tmp);
      Py_XDECREF(flagH.tmp);
      Py_XDECREF(speedH.tmp);
      Py_DECREF(dx);
      Py_XDECREF(distance);
      return NULL;
    }

    if (!acquireMask(pext_mask, 1, 10,
                     "ext_mask must be a 1D, 12-D array of integers",
                     extMaskH))
    {
      Py_XDECREF(phiH.tmp);
      Py_XDECREF(flagH.tmp);
      Py_XDECREF(speedH.tmp);
      Py_DECREF(dx);
      Py_XDECREF(distance);
      Py_XDECREF(f_ext);
      return NULL;
    }
  }

  double * local_distance = (double *) PyArray_DATA(distance);
  double * local_fext = nullptr;
  if (f_ext) local_fext = (double *) PyArray_DATA(f_ext);

  int error = 1;
  baseMarcher *marcher = nullptr;
  switch (mode)
  {
    case DISTANCE:
    {
      marcher = new distanceMarcher(
        phiH.view,
        DoubleField(),
        flagH.view,
        MaskField(),
        dxVec.data(),
        local_distance,
        nullptr,
        ndim,
        shape,
        self_test,
        order,
        narrow,
        periodic);
    }
    break;
    case TRAVEL_TIME:
    {
      marcher = new travelTimeMarcher(
        phiH.view,
        speedH.view,
        flagH.view,
        MaskField(),
        dxVec.data(),
        local_distance,
        nullptr,
        ndim,
        shape,
        self_test,
        order,
        narrow,
        periodic);
    }
    break;
    case EXTENSION_VELOCITY:
    {
      marcher = new extensionVelocityMarcher(
        phiH.view,
        speedH.view,
        flagH.view,
        extMaskH.view,
        dxVec.data(),
        local_distance,
        local_fext,
        ndim,
        shape,
        self_test,
        order,
        narrow,
        periodic);
    }
    break;
  default: error=1;
  }

  try {
      marcher->march();
      error = marcher->getError();
      delete marcher;
    } catch (const std::exception& exn) {
      // propagate error
      delete marcher;
      PyErr_SetString(PyExc_RuntimeError, exn.what());
      Py_XDECREF(phiH.tmp);
      Py_XDECREF(flagH.tmp);
      Py_XDECREF(speedH.tmp);
      Py_XDECREF(extMaskH.tmp);
      Py_DECREF(dx);
      Py_XDECREF(distance);
      Py_XDECREF(f_ext);
      return NULL;
    }

  Py_XDECREF(phiH.tmp);
  Py_XDECREF(flagH.tmp);
  Py_XDECREF(speedH.tmp);
  Py_XDECREF(extMaskH.tmp);
  Py_DECREF(dx);

  switch (error)
  {
  case 0:      // no-error
    break;
  case 1:      // unknown error
    // we should never get here
    PyErr_SetString(PyExc_ValueError,
                    "an unknown error has occurred in the scikit-fmm c "
                    "extension module");
    Py_XDECREF(distance);
    Py_XDECREF(f_ext);
    return NULL;
  case 2:
    PyErr_SetString(PyExc_ValueError,
                    "the array phi contains no zero contour (no zero level set)");
    Py_XDECREF(distance);
    Py_XDECREF(f_ext);
    return NULL;
  }

  if (mode == EXTENSION_VELOCITY)
  {
    return Py_BuildValue("NN", distance, f_ext);
  }
  return (PyObject *)distance;
}
