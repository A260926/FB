CXX ?= c++
CXXFLAGS ?= -std=c++17 -O2
INC = -I../../hll/include -I../../common/include

rollup_report: rollup_report.cpp
	$(CXX) $(CXXFLAGS) $(INC) $< -o $@

run: rollup_report
	./rollup_report

clean:
	rm -f rollup_report

.PHONY: run clean
