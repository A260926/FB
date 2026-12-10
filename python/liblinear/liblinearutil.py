import os, sys
from .liblinear import *
from .liblinear import __all__ as liblinear_all
from .commonutil import *
from .commonutil import __all__ as common_all
from ctypes import c_double

try:
    import numpy as np
    import scipy
    from scipy import sparse
except:
    scipy = None

if sys.version_info[0] < 3:
    range = xrange
    from itertools import izip as zip
    _cstr = lambda s: s.encode("utf-8") if isinstance(s,unicode) else str(s)
else:
    _cstr = lambda s: bytes(s, "utf-8")

__all__ = ['load_model', 'save_model', 'train', 'predict'] + liblinear_all + common_all

# Solvers handled by predict_values with a single decision function.
_MCSVM_CS = int(solver_names.MCSVM_CS)
_SVR_SOLVERS = (int(solver_names.L2R_L2LOSS_SVR),
                int(solver_names.L2R_L2LOSS_SVR_DUAL),
                int(solver_names.L2R_L1LOSS_SVR_DUAL))
_ONECLASS_SVM = int(solver_names.ONECLASS_SVM)

# Upper bound (bytes) for the temporary dense block used when scoring a batch.
# Keeping this small bounds peak memory when the caller's matrix is a large
# column-major / float32 export: we never materialise a full row-major copy.
_DENSE_CHUNK_BYTES = 2 * 1024 * 1024

# Rounding allowance between the vectorised dot and the C library's
# ascending-index accumulation.  The decision values themselves are compared
# far more tightly than this by the tests; this only widens the safety net for
# labels, so a generous bound costs a few extra C calls and no accuracy.
_ROUNDING_ULPS = 64.0
# float64 machine epsilon, spelled out so the module also imports when numpy
# is unavailable (in which case the vectorised path is simply not used).
_EPS = 2.220446049250313e-16


def _model_predict_arrays(m):
    """Return (and cache on the model) the flat weight matrix and metadata.

    Caching is essential: reading the model's weights and labels through
    ctypes costs several microseconds and would otherwise dominate a small
    request.  The cache key covers everything that changes the layout.
    """
    key = getattr(m, '_ll_predict_key', None)
    if key is not None:
        return getattr(m, '_ll_predict_data', None)
    try:
        nr_class = int(m.nr_class)
        nr_feature = int(m.nr_feature)
        bias = float(m.bias)
        solver_type = int(m.param.solver_type)
    except Exception:
        return None
    if nr_class <= 0 or nr_feature < 0:
        return None
    key = (nr_class, nr_feature, bias, solver_type)
    m._ll_predict_key = key

    # Same layout predict_values() walks: w[(idx-1)*nr_w + i].
    if nr_class == 2 and solver_type != _MCSVM_CS:
        nr_w = 1
    else:
        nr_w = nr_class
    n = nr_feature + 1 if bias >= 0 else nr_feature
    try:
        if not m.w:
            return None
        w = np.array(np.ctypeslib.as_array(m.w, shape=(n * nr_w,)),
                     dtype=np.float64, copy=True).reshape(n, nr_w)
    except Exception:
        return None

    if solver_type in _SVR_SOLVERS:
        kind = 'regression'
        labels = None
        rho = 0.0
    elif solver_type == _ONECLASS_SVM:
        kind = 'oneclass'
        labels = None
        rho = float(m.rho)
    elif nr_class == 2 and solver_type != _MCSVM_CS:
        kind = 'binary'
        labels = np.asarray(m.get_labels(), dtype=np.float64)
        rho = 0.0
    elif nr_class == 2:
        # Crammer-Singer with two classes: predict_values still returns two
        # scores but the label comes from the sign of the first one.
        kind = 'mcsvm_binary'
        labels = np.asarray(m.get_labels(), dtype=np.float64)
        rho = 0.0
    else:
        kind = 'multiclass'
        labels = np.asarray(m.get_labels(), dtype=np.float64)
        rho = 0.0

    # Number of decision values the public API exposes: predict() below slices
    # dec_values[:nr_classifier] exactly like the historical per-row loop.
    nr_classifier = 1 if nr_class <= 2 else nr_class

    # Per-row magnitude bound used to decide whether a label sits close enough
    # to a tie that accumulation order could flip it (see _rescore_boundary_rows).
    need_scale = kind in ('binary', 'mcsvm_binary', 'oneclass')
    if kind == 'multiclass' and nr_class > 2:
        need_scale = True
    w_absmax = float(np.abs(w).max()) if need_scale and w.size else 0.0

    data = {
        'nr_class': nr_class,
        'nr_feature': nr_feature,
        'bias': bias,
        'solver_type': solver_type,
        'nr_w': nr_w,
        'nr_classifier': nr_classifier,
        'w': w,
        'kind': kind,
        'labels': labels,
        'rho': rho,
        'need_scale': need_scale,
        'w_absmax': w_absmax,
    }
    m._ll_predict_data = data
    return data


def _dense_decision_values(x, data):
    l, ncols = x.shape
    nr_feature = data['nr_feature']
    nr_w = data['nr_w']
    w = data['w']
    use = ncols if ncols < nr_feature else nr_feature
    # Zero-initialised result lets BLAS accumulate straight into the output
    # buffer (no separate temporary per request).
    dec = np.zeros((l, nr_w), dtype=np.float64)
    scale = np.zeros(l, dtype=np.float64) if data['need_scale'] else None
    w_absmax = data['w_absmax']
    if use > 0 and l > 0:
        wf = w[:use]
        # Rows that fit in the fixed-size temporary window; the window is
        # converted to contiguous float64 one chunk at a time so a
        # column-major / float32 export is never fully duplicated.
        chunk = max(1, _DENSE_CHUNK_BYTES // (use * 8))
        for start in range(0, l, chunk):
            stop = min(start + chunk, l)
            block = np.asarray(x[start:stop, :use], dtype=np.float64, order='C')
            dec[start:stop] = block.dot(wf)
            if scale is not None:
                # Upper bound on sum_j |x_j * w_j| for the row; one bounded
                # temporary the size of the chunk, then freed.
                scale[start:stop] = np.abs(block).sum(axis=1) * w_absmax
    if data['bias'] >= 0:
        dec += data['bias'] * w[nr_feature]
        if scale is not None:
            scale += abs(data['bias']) * w_absmax
    return dec, scale


def _sparse_decision_values(x, data):
    nr_feature = data['nr_feature']
    nr_w = data['nr_w']
    w = data['w']
    ncols = x.shape[1]
    if ncols <= nr_feature:
        dec = x.dot(w[:ncols])
    else:
        # Extra columns (features added after the model was trained) must be
        # ignored, exactly like the per-row payload filtered by feature_max.
        # Slicing keeps the temporary proportional to nnz instead of to the
        # (possibly very large) declared column count.
        dec = x[:, :nr_feature].dot(w[:nr_feature])
    dec = np.asarray(dec, dtype=np.float64)
    if dec.ndim == 1:
        dec = dec.reshape(-1, nr_w)
    scale = None
    if data['need_scale']:
        n = x.shape[0]
        scale = np.zeros(n, dtype=np.float64)
        if x.nnz:
            nz_rows = np.nonzero(np.diff(x.indptr))[0]
            rowsum = np.add.reduceat(np.abs(x.data), x.indptr[nz_rows])
            scale[nz_rows] = rowsum * data['w_absmax']
    if data['bias'] >= 0:
        dec += data['bias'] * w[nr_feature]
        if scale is not None:
            scale += abs(data['bias']) * data['w_absmax']
    return dec, scale


def _rescore_boundary_rows(x, x_is_sparse, m, data, dec, scale):
    """Recompute ambiguous rows with the C library (exact label semantics).

    The vectorised dot accumulates in BLAS order while the C library walks
    the features in ascending index order.  Both are accurate, but on a
    near-tie the last bits can disagree and flip a label.  A row is re-scored
    one at a time through the library when its winning margin is within the
    rounding-error bound derived from that row's own |x| * |w| sum, or when a
    score is non-finite; this reproduces the historical label exactly.
    """
    l = dec.shape[0]
    if l == 0:
        return
    nr_class = data['nr_class']
    if not data['need_scale']:
        # Regression: the scores themselves are the output, so only a
        # non-finite score can disagree with the C accumulation.
        rows = np.nonzero(~np.isfinite(dec).all(axis=1))[0]
    else:
        d0 = dec[:, 0]
        if nr_class > 2 and data['kind'] == 'multiclass':
            view = dec[:, :nr_class]
            # second-largest of each row, without fully sorting every row
            top2 = np.partition(view, nr_class - 2, axis=1)[:, -2:]
            margin = top2[:, 1] - top2[:, 0]
        elif nr_class == 2 and data['kind'] == 'multiclass':
            margin = np.abs(d0 - dec[:, 1])
        elif data['kind'] == 'oneclass':
            # predict_values subtracts rho before taking the sign, so the
            # label boundary sits at rho, not at zero.
            margin = np.abs(d0 - data['rho'])
            scale = scale + abs(data['rho'])
        else:
            margin = np.abs(d0)
        with np.errstate(invalid='ignore', over='ignore'):
            bad = margin <= _ROUNDING_ULPS * _EPS * (1.0 + scale)
        rows = np.nonzero(bad)[0]
        if rows.size == 0:
            if np.isfinite(scale).all() and np.isfinite(dec).all():
                return
            rows = np.nonzero(~np.isfinite(dec).all(axis=1))[0]
    if rows.size == 0:
        return

    nr_feature = data['nr_feature']
    nr_w = data['nr_w']
    bias = data['bias']
    rho = data['rho']
    if bias >= 0:
        biasterm = feature_node(nr_feature + 1, bias)
    else:
        biasterm = feature_node(-1, bias)
    buf = (c_double * nr_w)()
    for r in rows:
        r = int(r)
        if x_is_sparse:
            sl = slice(int(x.indptr[r]), int(x.indptr[r + 1]))
            xi, _ = gen_feature_nodearray((x.indices[sl], x.data[sl]),
                                          feature_max=nr_feature)
        else:
            xi, _ = gen_feature_nodearray(x[r], feature_max=nr_feature)
        xi[-2] = biasterm
        liblinear.predict_values(m, xi, buf)
        vals = list(buf)
        if nr_class == 2 and data['kind'] == 'oneclass':
            # predict_values already removed rho; keep dec pre-rho so the
            # shared _live_decision_values pass applies it exactly once.
            vals[0] += rho
        dec[r, :nr_w] = vals


def _live_decision_values(dec, data):
    """The decision values predict_values() would have written, in place.

    Mirrors the C routine: for a one-class model rho is subtracted from the
    first score.  For a two-class Crammer-Singer model both scores stay live
    even though only the sign of the first one picks the label.
    """
    kind = data['kind']
    if kind == 'oneclass':
        dec[:, 0] -= data['rho']
    return dec


def _output_labels(dec, data):
    kind = data['kind']
    if kind == 'regression':
        return dec[:, 0]
    if kind == 'oneclass':
        return np.where(dec[:, 0] > 0, 1.0, -1.0)
    labels = data['labels']
    if kind == 'binary' or kind == 'mcsvm_binary':
        return np.where(dec[:, 0] > 0, labels[0], labels[1])
    # Multi-class: first index attaining the maximum (C uses a strict >).
    return labels[np.argmax(dec[:, :data['nr_class']], axis=1)]


def _output_values(dec, data, predict_probability):
    """Decision values / probability estimates as lists, one row per sample."""
    nr_class = data['nr_class']
    nr_classifier = data['nr_classifier']
    if not predict_probability:
        # The public API historically sliced dec_values[:nr_classifier]; a
        # one-class model still exposes its single (rho-adjusted) score.
        if data['kind'] == 'oneclass':
            return [[v] for v in dec[:, 0].tolist()]
        return dec[:, :nr_classifier].tolist()

    # predict_probability(): sigmoid of the first nr_w scores, then normalise.
    nr_w = data['nr_w']
    if nr_class == 2:
        p0 = 1.0 / (1.0 + np.exp(-dec[:, 0]))
        p = np.empty((dec.shape[0], 2), dtype=np.float64)
        p[:, 0] = p0
        p[:, 1] = 1.0 - p0
        return p.tolist()
    p = 1.0 / (1.0 + np.exp(-dec[:, :nr_w]))
    total = p.sum(axis=1)
    p /= total[:, None]
    return p.tolist()


def _evaluations_from_arrays(y, pred):
    """evaluations() on values we already hold as arrays.

    Uses the very same ufunc reductions as evaluations_scipy (so ACC/MSE/SCC
    are bit-for-bit unchanged) while skipping the repeated conversion of the
    Python label lists back to arrays on every request.
    """
    if not (scipy and isinstance(y, np.ndarray)):
        return None
    l = y.shape[0]
    if l == 0:
        return None
    if len(pred) != l:
        raise ValueError("len(ty) must be equal to len(pv)")
    pv = np.asarray(pred)
    ty = np.asarray(y)
    add = np.add
    ACC = 100.0 * (add.reduce(ty == pv) / l)
    d = ty - pv
    MSE = add.reduce(d * d) / l
    sumv = add.reduce(pv)
    sumy = add.reduce(ty)
    num = l * add.reduce(pv * ty) - sumv * sumy
    den = (l * add.reduce(pv * pv) - sumv * sumv) * \
          (l * add.reduce(ty * ty) - sumy * sumy)
    if den == 0 or not np.isfinite(den):
        SCC = float('nan')
    else:
        SCC = float((num * num) / den)
    return (float(ACC), float(MSE), SCC)


def _evaluations_against_zeros(pred):
    """evaluations([0] * l, pred) without materialising the zero labels.

    With all-true-labels zero the SCC denominator is exactly 0, so the
    historical code raises inside its errstate guard and returns NaN; ACC and
    MSE reduce to the same expressions the generic path would build.
    """
    l = pred.shape[0]
    add = np.add
    ACC = 100.0 * (add.reduce(pred == 0.0) / l)
    MSE = add.reduce(pred * pred) / l
    return (float(ACC), float(MSE), float('nan'))


def _predict_batch(y, x, m, info, predict_probability, x_is_sparse):
    """Vectorised path for numeric 2-D ndarrays and scipy sparse matrices."""
    data = _model_predict_arrays(m)
    if data is None:
        return None
    if x_is_sparse:
        dec, scale = _sparse_decision_values(x, data)
    else:
        dec, scale = _dense_decision_values(x, data)
    _rescore_boundary_rows(x, x_is_sparse, m, data, dec, scale)
    _live_decision_values(dec, data)
    labels = _output_labels(dec, data)
    values = _output_values(dec, data, predict_probability)
    nr_instance = dec.shape[0]
    if len(y) == 0:
        # Historical behaviour: score against dummy zero labels, which makes
        # ACC/MSE conventionally zero-ish and SCC NaN.
        ACC, MSE, SCC = _evaluations_against_zeros(labels)
    else:
        metrics = _evaluations_from_arrays(y, labels)
        if metrics is None:
            if isinstance(y, np.ndarray):
                y = y.tolist()
            ACC, MSE, SCC = evaluations(y, labels.tolist())
        else:
            ACC, MSE, SCC = metrics
    if data['kind'] == 'regression':
        info("Mean squared error = %g (regression)" % MSE)
        info("Squared correlation coefficient = %g (regression)" % SCC)
    else:
        info("Accuracy = %g%% (%d/%d) (classification)" %
             (ACC, int(round(nr_instance * ACC / 100)), nr_instance))
    return labels.tolist(), (ACC, MSE, SCC), values


def load_model(model_file_name):
    """
    load_model(model_file_name) -> model

    Load a LIBLINEAR model from model_file_name and return.
    """
    model = liblinear.load_model(_cstr(model_file_name))
    if not model:
        print("can't open model file %s" % model_file_name)
        return None
    model = toPyModel(model)
    return model

def save_model(model_file_name, model):
    """
    save_model(model_file_name, model) -> None

    Save a LIBLINEAR model to the file model_file_name.
    """
    liblinear.save_model(_cstr(model_file_name), model)

def train(arg1, arg2=None, arg3=None):
    """
    train(y, x [, options]) -> model | ACC

    y: a list/tuple/ndarray of l true labels (type must be int/double).

    x: 1. a list/tuple of l training instances. Feature vector of
          each training instance is a list/tuple or dictionary.

       2. an l * n numpy ndarray or scipy spmatrix (n: number of features).

    train(prob [, options]) -> model | ACC
    train(prob, param) -> model | ACC

    Train a model from data (y, x) or a problem prob using
    'options' or a parameter param.

    If '-v' is specified in 'options' (i.e., cross validation)
    either accuracy (ACC) or mean-squared error (MSE) is returned.

    options:
        -s type : set type of solver (default 1)
          for multi-class classification
             0 -- L2-regularized logistic regression (primal)
             1 -- L2-regularized L2-loss support vector classification (dual)
             2 -- L2-regularized L2-loss support vector classification (primal)
             3 -- L2-regularized L1-loss support vector classification (dual)
             4 -- support vector classification by Crammer and Singer
             5 -- L1-regularized L2-loss support vector classification
             6 -- L1-regularized logistic regression
             7 -- L2-regularized logistic regression (dual)
          for regression
            11 -- L2-regularized L2-loss support vector regression (primal)
            12 -- L2-regularized L2-loss support vector regression (dual)
            13 -- L2-regularized L1-loss support vector regression (dual)
          for outlier detection
            21 -- one-class support vector machine (dual)
        -c cost : set the parameter C (default 1)
        -p epsilon : set the epsilon in loss function of SVR (default 0.1)
        -e epsilon : set tolerance of termination criterion
            -s 0 and 2
                |f'(w)|_2 <= eps*min(pos,neg)/l*|f'(w0)|_2,
                where f is the primal function, (default 0.01)
            -s 11
                |f'(w)|_2 <= eps*|f'(w0)|_2 (default 0.0001)
            -s 1, 3, 4, 7, and 21
                Dual maximal violation <= eps; similar to libsvm (default 0.1 except 0.01 for -s 21)
            -s 5 and 6
                |f'(w)|_inf <= eps*min(pos,neg)/l*|f'(w0)|_inf,
                where f is the primal function (default 0.01)
            -s 12 and 13
                |f'(alpha)|_1 <= eps |f'(alpha0)|,
                where f is the dual function (default 0.1)
        -B bias : if bias >= 0, instance x becomes [x; bias]; if < 0, no bias term added (default -1)
        -R : not regularize the bias; must with -B 1 to have the bias; DON'T use this unless you know what it is
            (for -s 0, 2, 5, 6, 11)"
        -wi weight: weights adjust the parameter C of different classes (see README for details)
        -v n: n-fold cross validation mode
        -C : find parameters (C for -s 0, 2 and C, p for -s 11)
        -q : quiet mode (no outputs)
    """
    prob, param = None, None
    if isinstance(arg1, (list, tuple)) or (scipy and isinstance(arg1, np.ndarray)):
        assert isinstance(arg2, (list, tuple)) or (scipy and isinstance(arg2, (np.ndarray, sparse.spmatrix)))
        y, x, options = arg1, arg2, arg3
        prob = problem(y, x)
        param = parameter(options)
    elif isinstance(arg1, problem):
        prob = arg1
        if isinstance(arg2, parameter):
            param = arg2
        else:
            param = parameter(arg2)
    if prob == None or param == None :
        raise TypeError("Wrong types for the arguments")

    prob.set_bias(param.bias)
    liblinear.set_print_string_function(param.print_func)
    err_msg = liblinear.check_parameter(prob, param)
    if err_msg :
        raise ValueError('Error: %s' % err_msg)

    if param.flag_find_parameters:
        nr_fold = param.nr_fold
        best_C = c_double()
        best_p = c_double()
        best_score = c_double()
        if param.flag_C_specified:
            start_C = param.C
        else:
            start_C = -1.0
        if param.flag_p_specified:
            start_p = param.p
        else:
            start_p = -1.0
        liblinear.find_parameters(prob, param, nr_fold, start_C, start_p, best_C, best_p, best_score)
        if param.solver_type in [solver_names.L2R_LR, solver_names.L2R_L2LOSS_SVC]:
            print("Best C = %g  CV accuracy = %g%%\n"% (best_C.value, 100.0*best_score.value))
        elif param.solver_type in [solver_names.L2R_L2LOSS_SVR]:
            print("Best C = %g Best p = %g  CV MSE = %g\n"% (best_C.value, best_p.value, best_score.value))
        return best_C.value,best_p.value,best_score.value


    elif param.flag_cross_validation:
        l, nr_fold = prob.l, param.nr_fold
        target = (c_double * l)()
        liblinear.cross_validation(prob, param, nr_fold, target)
        ACC, MSE, SCC = evaluations(prob.y[:l], target[:l])
        if param.solver_type in [solver_names.L2R_L2LOSS_SVR, solver_names.L2R_L2LOSS_SVR_DUAL, solver_names.L2R_L1LOSS_SVR_DUAL]:
            print("Cross Validation Mean squared error = %g" % MSE)
            print("Cross Validation Squared correlation coefficient = %g" % SCC)
            return MSE
        else:
            print("Cross Validation Accuracy = %g%%" % ACC)
            return ACC
    else:
        m = liblinear.train(prob, param)
        m = toPyModel(m)

        return m

def predict(y, x, m, options=""):
    """
    predict(y, x, m [, options]) -> (pred_labels, pred_metrics, pred_values)

    y: a list/tuple/ndarray of l true labels (type must be int/double).
       It is used for calculating the accuracy. Use [] if true labels are
       unavailable.

    x: 1. a list/tuple of l training instances. Feature vector of
          each training instance is a list/tuple or dictionary.

       2. an l * n numpy ndarray or scipy spmatrix (n: number of features).

    Predict data (y, x) with the SVM model m.
    options:
        -b probability_estimates: whether to output probability estimates, 0 or 1 (default 0); currently for logistic regression only
        -q quiet mode (no outputs)

    The return tuple contains
    pred_labels: a list of predicted labels
    pred_metrics: a tuple of metrics including  accuracy (for classification), mean-squared
           error, and squared correlation coefficient (for regression).
    pred_values: a list of decision values or probability estimates (if '-b 1'
            is specified). If k is the number of classes, for decision values,
            each element includes results of predicting k binary-class
            SVMs. if k = 2 and solver is not MCSVM_CS, only one decision value
            is returned. For probabilities, each element contains k values
            indicating the probability that the testing instance is in each class.
            Note that the order of classes here is the same as 'model.label'
            field in the model structure.
    """

    def info(s):
        print(s)

    sparse_input = bool(scipy and isinstance(x, sparse.spmatrix))
    if scipy and isinstance(x, np.ndarray):
        # Deliberately do NOT force a row-major copy here: a column-major
        # export is scored chunk by chunk, which keeps peak memory bounded.
        # Non-finite scores are caught per row and re-scored through C below.
        pass
    elif sparse_input:
        x = x.tocsr()
    elif not isinstance(x, (list, tuple)):
        raise TypeError("type of x: {0} is not supported!".format(type(x)))

    if (not isinstance(y, (list, tuple))) and (not (scipy and isinstance(y, np.ndarray))):
        raise TypeError("type of y: {0} is not supported!".format(type(y)))

    predict_probability = 0
    argv = options.split()
    i = 0
    while i < len(argv):
        if argv[i] == '-b':
            i += 1
            predict_probability = int(argv[i])
        elif argv[i] == '-q':
            info = print_null
        else:
            raise ValueError("Wrong options")
        i+=1

    if predict_probability and not m.is_probability_model():
        raise TypeError('probability output is only supported for logistic regression')

    # Fast path: numeric 2-D ndarrays (any dtype / memory order) and scipy
    # sparse matrices are scored in blocks instead of one Python row at a
    # time.  Rows close to a decision boundary are re-scored through C, so
    # labels match the per-row reference path exactly.
    if scipy and (sparse_input or
                  (isinstance(x, np.ndarray) and x.ndim == 2 and
                   x.dtype.kind in 'fiu')):
        result = _predict_batch(y, x, m, info, predict_probability, sparse_input)
        if result is not None:
            return result

    solver_type = m.param.solver_type
    nr_class = m.get_nr_class()
    nr_feature = m.get_nr_feature()
    bias = m.bias
    if bias >= 0:
        biasterm = feature_node(nr_feature+1, bias)
    else:
        biasterm = feature_node(-1, bias)
    pred_labels = []
    pred_values = []

    nr_instance = x.shape[0] if sparse_input else len(x)

    if predict_probability:
        prob_estimates = (c_double * nr_class)()
        for i in range(nr_instance):
            if scipy and isinstance(x, sparse.spmatrix):
                indslice = slice(x.indptr[i], x.indptr[i+1])
                xi, idx = gen_feature_nodearray((x.indices[indslice], x.data[indslice]), feature_max=nr_feature)
            else:
                xi, idx = gen_feature_nodearray(x[i], feature_max=nr_feature)
            xi[-2] = biasterm
            label = liblinear.predict_probability(m, xi, prob_estimates)
            values = prob_estimates[:nr_class]
            pred_labels += [label]
            pred_values += [values]
    else:
        if nr_class <= 2:
            nr_classifier = 1
        else:
            nr_classifier = nr_class
        dec_values = (c_double * nr_classifier)()
        for i in range(nr_instance):
            if scipy and isinstance(x, sparse.spmatrix):
                indslice = slice(x.indptr[i], x.indptr[i+1])
                xi, idx = gen_feature_nodearray((x.indices[indslice], x.data[indslice]), feature_max=nr_feature)
            else:
                xi, idx = gen_feature_nodearray(x[i], feature_max=nr_feature)
            xi[-2] = biasterm
            label = liblinear.predict_values(m, xi, dec_values)
            values = dec_values[:nr_classifier]
            pred_labels += [label]
            pred_values += [values]

    if len(y) == 0:
        y = [0] * nr_instance
    ACC, MSE, SCC = evaluations(y, pred_labels)

    if m.is_regression_model():
        info("Mean squared error = %g (regression)" % MSE)
        info("Squared correlation coefficient = %g (regression)" % SCC)
    else:
        info("Accuracy = %g%% (%d/%d) (classification)" % (ACC, int(round(nr_instance*ACC/100)), nr_instance))

    return pred_labels, (ACC, MSE, SCC), pred_values
