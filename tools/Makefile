# Builds the logscan workload tool against the library in the parent directory.
RE2ROOT ?= ..
ABSL_DEPS = absl_absl_check absl_absl_log absl_base absl_core_headers absl_fixed_array \
  absl_flags absl_flat_hash_map absl_flat_hash_set absl_hash absl_inlined_vector \
  absl_optional absl_span absl_str_format absl_strings absl_synchronization
PKG_CONFIG ?= pkg-config
CCABSL := $(shell $(PKG_CONFIG) $(ABSL_DEPS) --cflags)
LDABSL := $(shell $(PKG_CONFIG) $(ABSL_DEPS) --libs | sed -e 's/-Wl / /g')
OUT ?= obj

all: $(OUT)/logscan

$(RE2ROOT)/obj/libre2.a: FORCE
	$(MAKE) -C $(RE2ROOT) obj/libre2.a

$(OUT)/liballocount.dylib: allocount.c
	@mkdir -p $(OUT)
	$(CC) -O2 -dynamiclib -install_name @executable_path/liballocount.dylib -o $@ $<

$(OUT)/logscan: logscan.cc $(RE2ROOT)/obj/libre2.a $(OUT)/liballocount.dylib
	$(CXX) -std=c++17 -O2 -I$(RE2ROOT) $(CCABSL) logscan.cc $(RE2ROOT)/obj/libre2.a $(OUT)/liballocount.dylib $(LDABSL) -o $@

FORCE:
.PHONY: all FORCE
