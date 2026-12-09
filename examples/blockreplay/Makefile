# Standalone build of the blockreplay tool (client mode, no transport/platform
# library: the tool provides its own platform callbacks).
#
#   make            -> ./blockreplay
#   make run        -> replay the bundled sample traces

TOP := ../..
CC ?= cc
CFLAGS ?= -O1 -g
EXTRA_CFLAGS ?=

DEFS := -DLWM2M_CLIENT_MODE -DLWM2M_LITTLE_ENDIAN \
        -DLWM2M_SUPPORT_TLV -DLWM2M_SUPPORT_JSON -DLWM2M_SUPPORT_SENML_JSON \
        -DLWM2M_SUPPORT_SENML_CBOR -DLWM2M_OLD_CONTENT_FORMAT_SUPPORT \
        -DLWM2M_COAP_DEFAULT_BLOCK_SIZE=1024 -DLWM2M_COAP_MAX_MESSAGE_SIZE=2048 \
        -DLWM2M_COAP_DEFAULT_MAX_RETRANSMIT=4 -DLWM2M_COAP_SEPARATE_TIMEOUT=15 \
        -DLWM2M_LOG_LEVEL=LWM2M_LOG_DISABLED -DLWM2M_LOG_MAX_MSG_TXT_SIZE=200

INCS := -I$(TOP)/include -I$(TOP)/core -I$(TOP)/coap

SRCS := $(wildcard $(TOP)/core/*.c) $(wildcard $(TOP)/coap/*.c) \
        $(wildcard $(TOP)/coap/er-coap-13/*.c) $(wildcard $(TOP)/data/*.c) \
        blockreplay.c

blockreplay: $(SRCS) $(wildcard $(TOP)/core/*.h) $(wildcard $(TOP)/coap/*.h) \
             $(wildcard $(TOP)/coap/er-coap-13/*.h) $(wildcard $(TOP)/include/*.h)
	$(CC) $(CFLAGS) $(EXTRA_CFLAGS) $(DEFS) $(INCS) -o $@ $(SRCS)

run: blockreplay
	@for t in traces/*.hex; do echo "== $$t"; ./blockreplay $$t | tail -n 12; done

clean:
	rm -f blockreplay

.PHONY: run clean
