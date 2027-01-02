# cp_surface_adapter — portable build (macOS host + ARM Linux guest).
# SPDX-License-Identifier: GPL-3.0-only
#
#   make            host build: cp_ilm_adapter (trace+external), cp_testgen,
#                   cp_hash_plugin, cp_surface_plugin_example
#   make ilm        guest build: ADDS the real GENIVI ILM backend (-DHAVE_ILM -DHAVE_EGL).
#                   Needs libilmControl/libilmClient + EGL/GLESv2/X11 (not on macOS).
#   make test       build host targets, then run the 800x480 conformance flow
#   make clean
#
# Override CC=... on the command line for cross-compiling to the ARM guest.

CC      ?= cc
CSTD    ?= -std=c11
CFLAGS  ?= -O2 -Wall -Wextra $(CSTD)
INC      = -Iinclude
OUT      = build

UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
  DL      =
  SHLIB   = dylib
  SHFLAGS = -dynamiclib
else
  DL      = -ldl
  SHLIB   = so
  SHFLAGS = -fPIC -shared
endif

CORE = src/cp_ilm_adapter_en1.c src/cp_surface_sink_trace.c src/cp_surface_sink_external.c src/cp_surface_normalize.c

.PHONY: all ilm test clean
all: $(OUT)/cp_ilm_adapter $(OUT)/cp_testgen \
     $(OUT)/cp_hash_plugin.$(SHLIB) $(OUT)/cp_surface_plugin_example.$(SHLIB)

$(OUT):
	mkdir -p $(OUT)

# Host adapter: trace + external backends only (no ILM/EGL on macOS).
$(OUT)/cp_ilm_adapter: $(CORE) include/cp_surface_sink.h | $(OUT)
	$(CC) $(CFLAGS) $(INC) -o $@ $(CORE) $(DL)

# Guest adapter: adds the real GENIVI ILM backend.
ilm: | $(OUT)
	$(CC) $(CFLAGS) $(INC) -DHAVE_ILM -DHAVE_EGL -o $(OUT)/cp_ilm_adapter \
	    $(CORE) src/cp_surface_sink_ilm.c \
	    -lilmControl -lilmClient -lEGL -lGLESv2 -lX11 $(DL)

$(OUT)/cp_testgen: test/cp_testgen.c | $(OUT)
	$(CC) $(CFLAGS) -o $@ $<

$(OUT)/cp_hash_plugin.$(SHLIB): examples/cp_hash_plugin.c include/cp_surface_sink.h | $(OUT)
	$(CC) $(CFLAGS) $(SHFLAGS) $(INC) -o $@ $<

$(OUT)/cp_surface_plugin_example.$(SHLIB): examples/cp_surface_plugin_example.c include/cp_surface_sink.h | $(OUT)
	$(CC) $(CFLAGS) $(SHFLAGS) $(INC) -o $@ $<

test: all
	SHLIB=$(SHLIB) sh test/run_conformance.sh

clean:
	rm -rf $(OUT)
