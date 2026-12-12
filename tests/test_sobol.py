import warnings

from pytest import raises, mark, warns
from numpy.testing import assert_equal, assert_allclose

import numpy as np
from scipy.stats import norm

from SALib.analyze import sobol
from SALib.sample import sobol_sequence, sobol as sobol_sampler
from SALib.test_functions import Ishigami, Sobol_G
from SALib.util import read_param_file


def setup_samples(N=512, calc_second_order=True):
    param_file = "src/SALib/test_functions/params/Ishigami.txt"
    problem = read_param_file(param_file)
    param_values = sobol_sampler.sample(
        problem, N=N, calc_second_order=calc_second_order
    )
    return problem, param_values


def test_sobol_sequence():
    # example from Joe & Kuo: http://web.maths.unsw.edu.au/~fkuo/sobol/
    S = sobol_sequence.sample(10, 3)
    expected = [
        [0, 0, 0],
        [0.5, 0.5, 0.5],
        [0.75, 0.25, 0.25],
        [0.25, 0.75, 0.75],
        [0.375, 0.375, 0.625],
        [0.875, 0.875, 0.125],
        [0.625, 0.125, 0.875],
        [0.125, 0.625, 0.375],
        [0.1875, 0.3125, 0.9375],
        [0.6875, 0.8125, 0.4375],
    ]
    assert_allclose(S, expected, atol=5e-2, rtol=1e-1)


def test_sample_size_second_order():
    N = 512
    D = 3
    problem, param_values = setup_samples(N=N)
    assert_equal(param_values.shape, [N * (2 * D + 2), D])


def test_sample_size_first_order():
    N = 512
    D = 3
    problem, param_values = setup_samples(N=N, calc_second_order=False)
    assert_equal(param_values.shape, [N * (D + 2), D])


def test_incorrect_sample_size():
    problem, param_values = setup_samples()
    Y = Ishigami.evaluate(param_values)
    with raises(RuntimeError):
        sobol.analyze(problem, Y[:-10], calc_second_order=True)


def test_bad_conf_level():
    problem, param_values = setup_samples()
    Y = Ishigami.evaluate(param_values)
    with raises(RuntimeError):
        sobol.analyze(
            problem, Y, calc_second_order=True, conf_level=1.01, print_to_console=False
        )

    with raises(RuntimeError):
        sobol.analyze(
            problem, Y, calc_second_order=True, conf_level=1.0, print_to_console=False
        )

    with raises(RuntimeError):
        sobol.analyze(
            problem, Y, calc_second_order=True, conf_level=0.0, print_to_console=False
        )


@mark.filterwarnings("ignore::UserWarning")
def test_incorrect_second_order_setting():
    # note this will still be a problem if N(2D+2) also divides by (D+2)
    problem, param_values = setup_samples(N=511, calc_second_order=False)
    Y = Ishigami.evaluate(param_values)
    with raises(RuntimeError):
        sobol.analyze(problem, Y, calc_second_order=True)


def test_include_print():
    problem, param_values = setup_samples()
    Y = Ishigami.evaluate(param_values)
    sobol.analyze(
        problem, Y, calc_second_order=True, conf_level=0.95, print_to_console=True
    )


def test_constant_output():
    """
    No variance in model outputs, which should produce 0 sensitivity.
    """

    def mock_model(X):
        r, _ = X.shape
        return np.array([0.4] * r)

    problem = {
        "num_vars": 3,
        "names": ["x1", "x2", "x3"],
        "bounds": [[0, 1], [0, 1], [0, 1]],
    }
    N = 256
    param_values = sobol_sampler.sample(problem, N, calc_second_order=False)
    model_results = mock_model(param_values)
    Si = sobol.analyze(problem, model_results, calc_second_order=False)

    assert np.all(
        Si["S1"] == 0.0
    ), "Constant outputs should produce 0 first order sensitivity"
    assert np.all(
        Si["ST"] == 0.0
    ), "Constant outputs should produce 0 total order sensitivity"
    assert np.all(Si["S1_conf"] == 0.0), "Constant outputs should produce 0 CI"
    assert np.all(Si["ST_conf"] == 0.0), "Constant outputs should produce 0 CI"


def test_grouped_constant_output():
    """Test case where there is no variance in model outputs for grouped factors."""

    def mock_model(X):
        r, _ = X.shape
        return np.array([0.4] * r)

    problem = {
        "num_vars": 3,
        "names": ["x1", "x2", "x3"],
        "groups": ["A", "B", "A"],
        "bounds": [[0, 1], [0, 1], [0, 1]],
    }
    N = 256
    param_values = sobol_sampler.sample(problem, N, calc_second_order=False)
    model_results = mock_model(param_values)
    Si = sobol.analyze(problem, model_results, calc_second_order=False)

    assert np.all(
        Si["S1"] == 0.0
    ), "Constant outputs should produce 0 first order sensitivity"
    assert np.all(
        Si["ST"] == 0.0
    ), "Constant outputs should produce 0 total order sensitivity"
    assert np.all(Si["S1_conf"] == 0.0), "Constant outputs should produce 0 CI"
    assert np.all(Si["ST_conf"] == 0.0), "Constant outputs should produce 0 CI"


def test_partial_constant_output():
    """Sobol inner functions with some output columns constant, others varying."""
    from SALib.analyze.sobol import first_order, total_order

    rng = np.random.default_rng(42)
    N = 10
    D = 3
    A = rng.random((N, D))
    B = rng.random((N, D))
    AB = rng.random((N, D))

    # column 0: strictly constant
    A[:, 0] = 0.5
    B[:, 0] = 0.5
    AB[:, 0] = 0.5

    s1 = first_order(A, AB, B)
    st = total_order(A, AB, B)

    # No NaN or inf
    for name, arr in [("S1", s1), ("ST", st)]:
        assert not np.any(np.isnan(arr)), f"{name} contains NaN: {arr}"
        assert not np.any(np.isinf(arr)), f"{name} contains inf: {arr}"

    # Constant column returns zero
    assert s1[0] == 0.0, f"S1 constant col should be 0, got {s1[0]}"
    assert st[0] == 0.0, f"ST constant col should be 0, got {st[0]}"

    # Non-constant columns should have finite, non-trivial values
    assert np.all(np.isfinite(s1[1:])), f"S1 non-constant cols not finite: {s1}"
    assert np.all(np.isfinite(st[1:])), f"ST non-constant cols not finite: {st}"


def test_partial_constant_output_second_order():
    """second_order with some output columns constant, others varying."""
    from SALib.analyze.sobol import second_order

    rng = np.random.default_rng(42)
    N = 10
    D = 3
    A = rng.random((N, D))
    B = rng.random((N, D))
    ABj = rng.random((N, D))
    ABk = rng.random((N, D))
    BAj = rng.random((N, D))

    # column 0: strictly constant across all inputs
    A[:, 0] = 0.5
    B[:, 0] = 0.5
    ABj[:, 0] = 0.5
    ABk[:, 0] = 0.5
    BAj[:, 0] = 0.5

    s2 = second_order(A, ABj, ABk, BAj, B)

    assert not np.any(np.isnan(s2)), f"S2 contains NaN: {s2}"
    assert not np.any(np.isinf(s2)), f"S2 contains inf: {s2}"
    assert s2[0] == 0.0, f"S2 constant col should be 0, got {s2[0]}"
    assert np.all(np.isfinite(s2[1:])), f"S2 non-constant cols not finite: {s2}"


def _assert_no_second_order_warning(caught):
    assert not [
        w
        for w in caught
        if "Second-order indices are not informative" in str(w.message)
    ], "unexpected second-order warning: %s" % [str(w.message) for w in caught]


def test_second_order_warns_with_two_params():
    """Second-order indices with 2 parameters warn on both sides (#623)."""
    problem = {
        "num_vars": 2,
        "names": ["x1", "x2"],
        "bounds": [[-np.pi, np.pi], [-np.pi, np.pi]],
    }
    with warns(UserWarning, match="Second-order indices are not informative"):
        X = sobol_sampler.sample(problem, N=16, calc_second_order=True)
    Y = Ishigami.evaluate(np.column_stack([X, np.zeros(len(X))]))
    with warns(UserWarning, match="Second-order indices are not informative"):
        sobol.analyze(problem, Y, calc_second_order=True)


def test_second_order_warns_with_one_param():
    """Second-order indices with 1 parameter warn on both sides (#623)."""
    problem = {"num_vars": 1, "names": ["x1"], "bounds": [[-np.pi, np.pi]]}
    with warns(UserWarning, match="Second-order indices are not informative"):
        X = sobol_sampler.sample(problem, N=16, calc_second_order=True)
    Y = np.sin(X[:, 0]) ** 2
    with warns(UserWarning, match="Second-order indices are not informative"):
        sobol.analyze(problem, Y, calc_second_order=True)


def test_second_order_warns_with_two_groups():
    """Grouped problems warn keyed on the number of groups, not vars (#623)."""
    problem = {
        "num_vars": 4,
        "names": ["a", "b", "c", "d"],
        "groups": ["g1", "g1", "g2", "g2"],
        "bounds": [[0, 1]] * 4,
    }
    with warns(UserWarning, match="Second-order indices are not informative"):
        X = sobol_sampler.sample(problem, N=16, calc_second_order=True)
    Y = X.sum(axis=1)
    with warns(UserWarning, match="Second-order indices are not informative"):
        sobol.analyze(problem, Y, calc_second_order=True)


def test_second_order_warns_legacy_saltelli_sampler():
    """The deprecated saltelli sampler warns too (#623)."""
    from SALib.sample import saltelli

    problem = {
        "num_vars": 2,
        "names": ["x1", "x2"],
        "bounds": [[-np.pi, np.pi], [-np.pi, np.pi]],
    }
    with warnings.catch_warnings(record=True) as caught:
        warnings.simplefilter("always")
        saltelli.sample(problem, N=16, calc_second_order=True)
    matching = [
        w
        for w in caught
        if "Second-order indices are not informative" in str(w.message)
    ]
    assert len(matching) == 1, (
        "expected exactly one second-order warning from saltelli.sample, "
        f"got {len(matching)}"
    )


def test_second_order_no_warning_with_three_params():
    """Three parameters: second-order indices stay silent (#623)."""
    problem = {
        "num_vars": 3,
        "names": ["x1", "x2", "x3"],
        "bounds": [[-np.pi, np.pi]] * 3,
    }
    with warnings.catch_warnings(record=True) as caught:
        warnings.simplefilter("always")
        X = sobol_sampler.sample(problem, N=16, calc_second_order=True)
        Y = Ishigami.evaluate(X)
        sobol.analyze(problem, Y, calc_second_order=True)
    _assert_no_second_order_warning(caught)


def test_second_order_warns_with_three_vars_two_groups():
    """3 variables in 2 groups: still warns, keyed on groups (#623)."""
    problem = {
        "num_vars": 3,
        "names": ["a", "b", "c"],
        "groups": ["g1", "g1", "g2"],
        "bounds": [[0, 1]] * 3,
    }
    with warns(UserWarning, match="Second-order indices are not informative"):
        X = sobol_sampler.sample(problem, N=16, calc_second_order=True)
    Y = X.sum(axis=1)
    with warns(UserWarning, match="Second-order indices are not informative"):
        sobol.analyze(problem, Y, calc_second_order=True)


def test_second_order_no_warning_with_four_vars_three_groups():
    """4 variables in 3 groups: silent, keyed on groups (#623)."""
    problem = {
        "num_vars": 4,
        "names": ["a", "b", "c", "d"],
        "groups": ["g1", "g2", "g3", "g3"],
        "bounds": [[0, 1]] * 4,
    }
    with warnings.catch_warnings(record=True) as caught:
        warnings.simplefilter("always")
        X = sobol_sampler.sample(problem, N=16, calc_second_order=True)
        Y = X.sum(axis=1)
        sobol.analyze(problem, Y, calc_second_order=True)
    _assert_no_second_order_warning(caught)


def test_no_second_order_warning_when_disabled():
    """No warning when second-order indices are not requested (#623)."""
    problem = {
        "num_vars": 2,
        "names": ["x1", "x2"],
        "bounds": [[-np.pi, np.pi], [-np.pi, np.pi]],
    }
    with warnings.catch_warnings(record=True) as caught:
        warnings.simplefilter("always")
        X = sobol_sampler.sample(problem, N=16, calc_second_order=False)
        Y = Ishigami.evaluate(np.column_stack([X, np.zeros(len(X))]))
        sobol.analyze(problem, Y, calc_second_order=False)
    _assert_no_second_order_warning(caught)


def _ishigami_problem():
    return {
        "num_vars": 3,
        "names": ["x1", "x2", "x3"],
        "bounds": [[-np.pi, np.pi]] * 3,
    }


@mark.parametrize("N", [1000, 2048])
@mark.parametrize("seed", [1, 2])
def test_sobol_ishigami_accuracy(N, seed):
    """Indices must match the analytic Ishigami values for any sample size.

    Regression test for a sampler bug that drew 2N points in D dimensions and
    split them in half for A/B, producing correlated pairs whose indices
    drifted with N.
    """
    problem = _ishigami_problem()
    X = sobol_sampler.sample(problem, N=N, calc_second_order=True, seed=seed)
    Y = Ishigami.evaluate(X)
    Si = sobol.analyze(problem, Y, calc_second_order=True, seed=seed)

    assert_allclose(Si["S1"], [0.3139, 0.4424, 0.0], atol=0.03)
    assert_allclose(Si["ST"], [0.5576, 0.4424, 0.2437], atol=0.03)
    assert_allclose(Si["S2"][0, 2], 0.2439, atol=0.04)


@mark.parametrize("N", [1000, 1500])
def test_sobol_g_accuracy_non_power_of_two(N):
    """Sobol' G first-order indices match theory for non power-of-two N."""
    a = np.array([0, 0.5, 3, 9, 99, 99])
    problem = {
        "num_vars": 6,
        "names": [f"x{i}" for i in range(6)],
        "bounds": [[0, 1]] * 6,
    }
    X = sobol_sampler.sample(problem, N=N, calc_second_order=False, seed=7)
    Y = Sobol_G.evaluate(X, a)
    Si = sobol.analyze(problem, Y, calc_second_order=False, seed=7)

    assert_allclose(Si["S1"], Sobol_G.sensitivity_index(a), atol=0.03)
    assert_allclose(Si["ST"], Sobol_G.total_sensitivity_index(a), atol=0.03)


def test_sobol_additive_first_order_sums_to_one():
    """First-order indices of a purely additive model sum to one."""
    from SALib.test_functions import linear_model_1

    problem = {
        "num_vars": 5,
        "names": [f"x{i}" for i in range(5)],
        "bounds": [[0, 1]] * 5,
    }
    X = sobol_sampler.sample(problem, N=1500, calc_second_order=False, seed=3)
    Y = linear_model_1.evaluate(X)
    Si = sobol.analyze(problem, Y, calc_second_order=False, seed=3)

    assert_allclose(Si["S1"].sum(), 1.0, atol=0.03)


def test_sobol_output_affine_invariance():
    """Adding a constant or scaling Y must not change the indices."""
    problem = _ishigami_problem()
    X = sobol_sampler.sample(problem, N=1024, calc_second_order=True, seed=5)
    Y = Ishigami.evaluate(X)
    base = sobol.analyze(problem, Y, calc_second_order=True, seed=6)
    shifted = sobol.analyze(problem, Y * 3.5 + 1e6, calc_second_order=True, seed=6)

    assert_allclose(shifted["S1"], base["S1"], atol=1e-8)
    assert_allclose(shifted["ST"], base["ST"], atol=1e-8)
    assert_allclose(shifted["S2"][0, 2], base["S2"][0, 2], atol=1e-8)


def test_sobol_parallel_matches_serial():
    """The parallel path returns the same indices and confidences."""
    problem = _ishigami_problem()
    X = sobol_sampler.sample(problem, N=512, calc_second_order=True, seed=9)
    Y = Ishigami.evaluate(X)

    serial = sobol.analyze(problem, Y, calc_second_order=True, seed=11)
    parallel = sobol.analyze(
        problem, Y, calc_second_order=True, parallel=True, n_processors=2, seed=11
    )

    for key in ("S1", "S1_conf", "ST", "ST_conf", "S2", "S2_conf"):
        assert_allclose(parallel[key], serial[key], rtol=0, atol=1e-12)
