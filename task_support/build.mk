CXX ?= c++
CPPFLAGS := -IDragonBones/src -I3rdParty -I.
CXXFLAGS := -std=c++17 -O0 -w -MMD -MP
SOURCES := $(shell find DragonBones/src/dragonBones -name '*.cpp' -type f | sort)
OBJECTS := $(patsubst %.cpp,.task_build/%.o,$(SOURCES))
.task_build/%.o: %.cpp
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@
.task_build/baseline: $(OBJECTS) .task_build/task_support/baseline.o
	$(CXX) $^ -o $@
.task_build/target: $(OBJECTS) .task_build/task_support/main.o .task_build/tests/animation_checkpoint.o
	$(CXX) $^ -o $@
.task_build/example: $(OBJECTS) .task_build/examples/animation_checkpoint.o
	$(CXX) $^ -o $@
-include $(shell find .task_build -name '*.d' -type f 2>/dev/null)
