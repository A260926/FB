#!/bin/bash
exec env OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 python3 -B example.py
