# coding: utf-8
# cython: language_level=3, binding=True

from ..lib cimport BaseConnectionScorer

cdef class NEONConnectionScorer(BaseConnectionScorer):
    pass