# Builds the 2D finite-difference modeller and the two helpers used to make
# input models and wavelets:  fdelmodc/fdelmodc, utils/makemod, utils/makewave

FFTSRC = cc1fft ccmfft cc2dfft rc1fft cr1fft rcmfft crmfft rc2dfft cr2dfft \
         xt2wx xt2wkx yxt2wkykx wkx2xt wkykx2yxt wx2xt pfafft kiss_fft \
         fft_mayer wallclock_time optnumber lib_fft

include Make_include

all: lib/libgenfft.a fdelmodc/fdelmodc utils/makemod utils/makewave

lib/libgenfft.a: $(addprefix FFTlib/,$(addsuffix .c,$(FFTSRC)))
	mkdir -p lib
	cd FFTlib && for f in $(FFTSRC); do $(CC) -c $(CFLAGS) $(OPTC) $$f.c || exit 1; done
	rm -f $@ && ar rcs $@ $(addprefix FFTlib/,$(addsuffix .o,$(FFTSRC)))

fdelmodc/fdelmodc: lib/libgenfft.a $(wildcard fdelmodc/*.c fdelmodc/*.h)
	$(MAKE) -C fdelmodc fdelmodc

utils/makemod utils/makewave: lib/libgenfft.a
	$(MAKE) -C utils makemod makewave LIBS="-L$(L) -lgenfft -lm"

clean:
	rm -f lib/libgenfft.a FFTlib/*.o fdelmodc/*.o fdelmodc/fdelmodc utils/*.o utils/makemod utils/makewave

.PHONY: all clean
