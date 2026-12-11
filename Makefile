.PHONY: clean sync cython build test lint typecheck format check sdist bench-native
clean:
	$(RM) -r \
		.pytest_cache \
		.ruff_cache \
		build \
		build-native \
		dist \
		src/cchardet/cli/__pycache__ \
		src/cchardet/__pycache__ \
		src/cchardet/*.cpp \
		src/cchardet/*.pyc \
		src/cchardet/*.so \
		src/cchardet.egg-info \
		tests/__pycache__ \
		tests/*.pyc \
		wheelhouse

cython:
	uv run cython --cplus src/cchardet/_cchardet.pyx

sync:
	uv sync --locked

test: clean cython
	uv run python setup.py build_ext -i -f
	uv run pytest tests

lint:
	uv run ruff check

typecheck:
	uv run mypy

format:
	uv run ruff format

check: lint typecheck test

bench: clean cython
	uv run python setup.py build_ext -i -f
	uv run python tests/bench.py

bench-native:
	bash benchmarks/native_by_class.sh

build: clean
	uv build

sdist: build
