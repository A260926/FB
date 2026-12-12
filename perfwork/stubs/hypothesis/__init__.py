"""Minimal hypothesis stand-in (property examples drawn with a fixed RNG).

Only sufficient to run zfec's own test suite in this offline environment;
the real hypothesis is declared in setup.py extras and used in CI.
"""
import random as _random

_rng = _random.Random(20261212)


class Strategy:
    def flatmap(self, fn):
        return FlatMapStrategy(self, fn)

    def draw(self):
        raise NotImplementedError


class IntStrategy(Strategy):
    def __init__(self, min_value, max_value):
        self.min_value = min_value
        self.max_value = max_value

    def draw(self):
        return _rng.randint(self.min_value, self.max_value)


class BinaryStrategy(Strategy):
    def __init__(self, min_size, max_size):
        self.min_size = min_size
        self.max_size = max_size

    def draw(self):
        return _rng.randbytes(_rng.randint(self.min_size, self.max_size))


class ListStrategy(Strategy):
    def __init__(self, inner, min_size, max_size):
        self.inner = inner
        self.min_size = min_size
        self.max_size = max_size

    def draw(self):
        n = _rng.randint(self.min_size, self.max_size)
        return [self.inner.draw() for _ in range(n)]


class JustStrategy(Strategy):
    def __init__(self, value):
        self.value = value

    def draw(self):
        return self.value


class FlatMapStrategy(Strategy):
    def __init__(self, base, fn):
        self.base = base
        self.fn = fn

    def draw(self):
        return self.fn(self.base.draw()).draw()


def integers(min_value=None, max_value=None):
    return IntStrategy(min_value, max_value)


def binary(min_size=0, max_size=None):
    return BinaryStrategy(min_size, max_size)


def lists(inner, min_size=None, max_size=None):
    return ListStrategy(inner, min_size, max_size)


def just(value):
    return JustStrategy(value)


def given(*strategies):
    def decorator(fn):
        def wrapper(self):
            for _ in range(40):
                args = [s.draw() for s in strategies]
                fn(self, *args)
        wrapper.__name__ = getattr(fn, "__name__", "test")
        return wrapper
    return decorator
