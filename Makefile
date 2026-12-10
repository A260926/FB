CXX      ?= c++
CXXFLAGS ?= -O2 -std=c++11 -w

all: build/plate_conduction build/ilut_acceptance

build/plate_conduction: apps/plate_conduction.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -I. $< -o $@

build/ilut_acceptance: apps/ilut_acceptance.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -I. $< -o $@

# Grid-refinement study of the plate model: SI assembly with the default
# preconditioner settings, then the scaled assembly with a stronger fill setting.
demo: build/plate_conduction
	./build/plate_conduction si 20 1e-3 80 160 320 640
	./build/plate_conduction scaled 150 1e-4 80 160 320 640

# Acceptance checks for the ILUT preconditioner and the preconditioned solver.
test: build/ilut_acceptance
	./build/ilut_acceptance 1
	./build/ilut_acceptance 2
	./build/ilut_acceptance 3
	./build/ilut_acceptance 4
	@printf 'Test 4: peak memory of the full solve compared with the bare matrix\n'
	@./build/ilut_acceptance 6 > build/matrix_only.txt
	@./build/ilut_acceptance 5 > build/full_solve.txt
	@cat build/matrix_only.txt build/full_solve.txt
	@python3 tools/check_memory_ratio.py build/matrix_only.txt build/full_solve.txt

clean:
	rm -rf build

.PHONY: all demo test clean
