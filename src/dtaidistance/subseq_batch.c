/*!
@file subseq_batch.c
@brief Python binding for the batch subsequence k-best search
       (dd_subseq.h / dd_subseq.c).

This is a small, self-contained Python C-API extension. It accepts the query
and the library as buffer-protocol objects (numpy.float64 arrays,
array.array('d'), ...) and a list/tuple of per-segment buffers, runs
dtw_subsequence_kbest() once, and returns the k-best list of
``(distance, index)`` tuples.

It is intentionally thin: all search semantics live in dd_subseq.c and the
Python orchestration in
``dtaidistance/subsequence/subsequencesearch.py``.

@author DTAI Research Group
@copyright Copyright © 2026 KU Leuven, DTAI Research Group. Apache License, Version 2.0.
*/

#define PY_SSIZE_T_CLEAN
#include <Python.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "dd_subseq.h"


/* Acquire a C-contiguous float64 buffer. The caller owns the view and must
   call PyBuffer_Release() once when view->obj != NULL. Returns 0 on
   success, -1 (with a Python exception set) on failure. */
static int
get_double_view(PyObject *obj, Py_buffer *view, int writable, int ndim_expected,
                Py_ssize_t *length_out) {
    int flags = PyBUF_ND | PyBUF_FORMAT | PyBUF_C_CONTIGUOUS;
    if (writable) {
        flags |= PyBUF_WRITABLE;
    }
    if (PyObject_GetBuffer(obj, view, flags) != 0) {
        return -1;
    }
    if (view->itemsize != (Py_ssize_t)sizeof(double) ||
        view->format == NULL ||
        (strcmp(view->format, "d") != 0 && strcmp(view->format, "@d") != 0)) {
        PyErr_SetString(PyExc_TypeError,
                        "subseq_batch expects float64 (double) C-contiguous buffers");
        return -1;
    }
    if (ndim_expected == 1) {
        if (view->ndim != 1) {
            PyErr_SetString(PyExc_ValueError,
                            "expected a 1-dimensional query/segment for ndim=1");
            return -1;
        }
        *length_out = view->shape[0];
    } else {
        if (view->ndim != 2 || view->shape[1] != (Py_ssize_t)ndim_expected) {
            PyErr_Format(PyExc_ValueError,
                         "expected a 2-dimensional buffer with last dimension %d",
                         ndim_expected);
            return -1;
        }
        *length_out = view->shape[0];
    }
    return 0;
}


static PyObject *
subseq_batch_search(PyObject *self, PyObject *args) {
    (void)self;

    PyObject *query_obj = NULL;
    PyObject *series_obj = NULL;
    PyObject *dist_obj = NULL;
    Py_ssize_t k = 0;
    int use_lb = 0;
    int ndim = 1;
    Py_ssize_t window = 0;
    double max_dist = 0.0;
    double max_step = 0.0;
    Py_ssize_t max_length_diff = 0;
    double penalty = 0.0;
    Py_ssize_t psi_1b = 0, psi_1e = 0, psi_2b = 0, psi_2e = 0;
    int use_pruning = 0;
    int inner_dist = 0;

    if (!PyArg_ParseTuple(args,
            "OOniOinddndnnnnii",
            &query_obj, &series_obj, &k, &use_lb, &dist_obj, &ndim,
            &window, &max_dist, &max_step, &max_length_diff, &penalty,
            &psi_1b, &psi_1e, &psi_2b, &psi_2e,
            &use_pruning, &inner_dist)) {
        return NULL;
    }
    if (k < 0) {
        PyErr_SetString(PyExc_ValueError, "k must be >= 0");
        return NULL;
    }
    if (ndim <= 0) {
        PyErr_SetString(PyExc_ValueError, "ndim must be >= 1");
        return NULL;
    }

    PyObject *fast_series = PySequence_Fast(series_obj,
                                            "series must be a sequence of buffers");
    if (fast_series == NULL) {
        return NULL;
    }
    Py_ssize_t n = PySequence_Fast_GET_SIZE(fast_series);
    if (n < 0) {
        Py_DECREF(fast_series);
        return NULL;
    }

    Py_buffer query_view;
    memset(&query_view, 0, sizeof(query_view));
    Py_ssize_t qlen = 0;
    if (get_double_view(query_obj, &query_view, 0, ndim, &qlen) != 0) {
        if (query_view.obj != NULL) {
            PyBuffer_Release(&query_view);
        }
        Py_DECREF(fast_series);
        return NULL;
    }

    Py_buffer dist_view;
    memset(&dist_view, 0, sizeof(dist_view));
    int have_dist = 0;
    if (dist_obj != Py_None) {
        Py_ssize_t dlen = 0;
        if (get_double_view(dist_obj, &dist_view, 1, 1, &dlen) != 0) {
            if (dist_view.obj != NULL) {
                PyBuffer_Release(&dist_view);
            }
            PyBuffer_Release(&query_view);
            Py_DECREF(fast_series);
            return NULL;
        }
        have_dist = 1;
    }

    seq_t **ptrs = NULL;
    int *lengths = NULL;
    seq_t *kb_d = NULL;
    idx_t *kb_i = NULL;
    PyObject *result = NULL;
    idx_t count = 0;

    /* Only the pointer/length arrays are kept for the kernel call. Each
       segment buffer is acquired just long enough to read its address; the
       segment objects remain referenced by ``fast_series`` (the caller's
       library sequence), so the data stays valid and immobile during the
       synchronous search. This avoids one Py_buffer per library element.
       Lengths are stored as 32-bit ints to keep the per-library metadata
       footprint small (segment lengths are time-point counts). */
    ptrs = (seq_t **)malloc((size_t)(n > 0 ? n : 1) * sizeof(seq_t *));
    lengths = (int *)malloc((size_t)(n > 0 ? n : 1) * sizeof(int));
    if (ptrs == NULL || lengths == NULL) {
        PyErr_NoMemory();
        goto cleanup;
    }

    for (Py_ssize_t i = 0; i < n; i++) {
        PyObject *seg = PySequence_Fast_GET_ITEM(fast_series, i);  /* borrowed */
        Py_buffer seg_view;
        memset(&seg_view, 0, sizeof(seg_view));
        Py_ssize_t slen = 0;
        if (get_double_view(seg, &seg_view, 0, ndim, &slen) != 0) {
            if (seg_view.obj != NULL) {
                PyBuffer_Release(&seg_view);
            }
            goto cleanup;
        }
        if (slen > (Py_ssize_t)INT32_MAX) {
            PyBuffer_Release(&seg_view);
            PyErr_SetString(PyExc_OverflowError,
                            "segment length exceeds the supported 32-bit range");
            goto cleanup;
        }
        ptrs[i] = (seq_t *)seg_view.buf;
        lengths[i] = (int)slen;
        PyBuffer_Release(&seg_view);
    }

    DTWSettings settings = dtw_settings_default();
    settings.window = (idx_t)window;
    settings.max_dist = (seq_t)max_dist;
    settings.max_step = (seq_t)max_step;
    settings.max_length_diff = (idx_t)max_length_diff;
    settings.penalty = (seq_t)penalty;
    settings.psi_1b = (idx_t)psi_1b;
    settings.psi_1e = (idx_t)psi_1e;
    settings.psi_2b = (idx_t)psi_2b;
    settings.psi_2e = (idx_t)psi_2e;
    settings.use_pruning = use_pruning ? true : false;
    settings.inner_dist = inner_dist;

    if (k > 0) {
        kb_d = (seq_t *)malloc((size_t)k * sizeof(seq_t));
        kb_i = (idx_t *)malloc((size_t)k * sizeof(idx_t));
        if (kb_d == NULL || kb_i == NULL) {
            PyErr_NoMemory();
            goto cleanup;
        }
    }

    count = dtw_subsequence_kbest(
        (seq_t *)query_view.buf, (idx_t)qlen, (int)ndim,
        ptrs, lengths, (idx_t)n, &settings,
        (idx_t)k, use_lb ? 1 : 0,
        have_dist ? (seq_t *)dist_view.buf : NULL,
        kb_d, kb_i);

    if (count < 0) {
        PyErr_SetString(PyExc_MemoryError,
                         "dtw_subsequence_kbest failed (allocation error)");
        goto cleanup;
    }

    if (k > 0) {
        result = PyList_New((Py_ssize_t)count);
        if (result == NULL) {
            goto cleanup;
        }
        for (idx_t j = 0; j < count; j++) {
            PyObject *pair = Py_BuildValue("(dn)",
                                           (double)kb_d[j],
                                           (Py_ssize_t)kb_i[j]);
            if (pair == NULL) {
                Py_DECREF(result);
                result = NULL;
                goto cleanup;
            }
            PyList_SET_ITEM(result, (Py_ssize_t)j, pair);
        }
    } else {
        result = Py_None;
        Py_INCREF(result);
    }

cleanup:
    if (have_dist) {
        PyBuffer_Release(&dist_view);
    }
    if (query_view.obj != NULL) {
        PyBuffer_Release(&query_view);
    }
    Py_DECREF(fast_series);
    free(ptrs);
    free(lengths);
    free(kb_d);
    free(kb_i);
    return result;
}


static PyMethodDef subseq_batch_methods[] = {
    {"search", subseq_batch_search, METH_VARARGS,
     "Batch subsequence k-best DTW search (C kernel).\n"
     "search(query, series, k, use_lb, dist_out, ndim, window, max_dist, "
     "max_step, max_length_diff, penalty, psi_1b, psi_1e, psi_2b, psi_2e, "
     "use_pruning, inner_dist) -> list[(distance, index)] or None"},
    {NULL, NULL, 0, NULL}
};

static struct PyModuleDef subseq_batch_module = {
    PyModuleDef_HEAD_INIT,
    "subseq_batch",
    "Batch subsequence DTW k-best search (C implementation).",
    -1,
    subseq_batch_methods,
    NULL, NULL, NULL, NULL
};

PyMODINIT_FUNC
PyInit_subseq_batch(void) {
    return PyModule_Create(&subseq_batch_module);
}
