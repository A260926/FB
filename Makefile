# Standalone build of the sparselizard shape-function / quadrature core.
#
# The full library needs PETSc, SLEPc, MUMPS and BLAS. This subset only keeps
# the reference-element machinery (Gauss points, Lagrange and hierarchical
# form functions, element topology). The few symbols it needs from the rest of
# the library (universe, gentools, geotools, PETSc Mat, cblas) are provided by
# small stand-ins in compat/.
#
#   make                 -> $(BUILD)/libsl.a and $(BUILD)/hp_probe
#   make BUILD=/tmp/x    -> out-of-tree build

CXX      ?= c++
BUILD    ?= build
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++17 -w -MMD -MP

SRCDIRS := src src/gausspoint src/shapefunction src/shapefunction/lagrange \
           src/shapefunction/hierarchical src/shapefunction/hierarchical/h1 \
           src/shapefunction/hierarchical/hcurl
INCLUDES := -Icompat $(addprefix -I,$(SRCDIRS))

LIBSRC := $(foreach d,$(SRCDIRS),$(wildcard $(d)/*.cpp)) compat/compat.cpp
LIBOBJ := $(patsubst %.cpp,$(BUILD)/obj/%.o,$(LIBSRC))

all: $(BUILD)/libsl.a $(BUILD)/hp_probe

$(BUILD)/obj/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c $< -o $@

$(BUILD)/libsl.a: $(LIBOBJ)
	@rm -f $@
	ar rcs $@ $^

$(BUILD)/hp_probe: demo/hp_probe.cpp $(BUILD)/libsl.a
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(BUILD)/libsl.a -o $@

-include $(LIBOBJ:.o=.d)

print-includes:
	@echo $(INCLUDES)

clean:
	rm -rf $(BUILD)

.PHONY: all clean print-includes
