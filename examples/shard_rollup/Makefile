CXX ?= c++
CXXFLAGS ?= -std=c++17 -O2
INC = -I../../hll/include -I../../common/include

rollup_report: rollup_report.cpp
	$(CXX) $(CXXFLAGS) $(INC) $< -o $@

rollup_check: rollup_check.cpp
	$(CXX) $(CXXFLAGS) $(INC) $< -o $@

run: rollup_report
	./rollup_report

check: rollup_check
	./rollup_check

# Force the portable scalar merge kernel (useful for validating the fallback).
rollup_check_scalar: rollup_check.cpp
	$(CXX) $(CXXFLAGS) $(INC) -DHLL_MERGE_FORCE_SCALAR $< -o $@

check-scalar: rollup_check_scalar
	./rollup_check_scalar

clean:
	rm -f rollup_report rollup_check rollup_check_scalar

.PHONY: run check check-scalar clean
