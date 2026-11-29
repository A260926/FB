CXX ?= c++
SOURCES := graphengine/graphengine/cpuinfo.cpp graphengine/graphengine/graph.cpp graphengine/graphengine/node.cpp graphengine/graphengine/x86/cpuinfo_x86.cpp src/zimg/api/zimg.cpp src/zimg/colorspace/colorspace.cpp src/zimg/colorspace/colorspace_graph.cpp src/zimg/colorspace/colorspace_param.cpp src/zimg/colorspace/gamma.cpp src/zimg/colorspace/matrix3.cpp src/zimg/colorspace/operation.cpp src/zimg/colorspace/operation_impl.cpp src/zimg/common/cpuinfo.cpp src/zimg/common/libm_wrapper.cpp src/zimg/common/matrix.cpp src/zimg/depth/blue.cpp src/zimg/depth/depth_convert.cpp src/zimg/depth/depth.cpp src/zimg/depth/dither.cpp src/zimg/depth/quantize.cpp src/zimg/graph/filter_base.cpp src/zimg/graph/filtergraph.cpp src/zimg/graph/graphbuilder.cpp src/zimg/graph/graphengine_except.cpp src/zimg/graph/simple_filters.cpp src/zimg/resize/filter.cpp src/zimg/resize/resize.cpp src/zimg/resize/resize_impl.cpp src/zimg/unresize/bilinear.cpp src/zimg/unresize/unresize.cpp src/zimg/unresize/unresize_impl.cpp $(wildcard src/zimg/video/*.cpp)
OBJECTS := $(addprefix .task-build/obj/,$(SOURCES:.cpp=.o))
CXXFLAGS := -std=c++17 -O1 -pthread -DGRAPHENGINE_IMPL_NAMESPACE=zimg -Igraphengine/include -Isrc/zimg -MMD -MP
.task-build/libzimg.a: $(OBJECTS)
	ar rcs $@ $^
.task-build/obj/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@
-include $(OBJECTS:.o=.d)
