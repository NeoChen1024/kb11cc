# The compiler for this computer. `make check` runs the tests (README.md).
CC      ?= cc
CFLAGS  ?= -O2 -g
STRICT   = -std=gnu89 -fwrapv -Wall -Wextra -Wno-parentheses -Wno-missing-braces -Wno-missing-field-initializers \
    -Wno-sign-compare -Wno-implicit-fallthrough
PYTHON  ?= python3
-include local.mk
export KB11_EXEC KB11_ROOT

K1 = src/lex.c src/type.c src/dfloat.c src/expr.c src/gen.c src/decl.c src/stmt.c
K2 = src/ir.c src/read.c src/calls.c src/text.c src/flow.c src/ssa.c src/simple.c src/opt.c src/loop.c src/inline.c src/piece.c src/write.c
K4 = src/ir.c src/read.c src/text.c src/flow.c src/fold.c src/sel.c src/ra.c src/emit.c

LD = src/kld.c src/ldfile.c src/ldout.c

all: build/k1 build/k2 build/k3 build/k4 build/kld build/kb11cc
build/k1: $(K1) src/k1.h src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ $(K1)
build/k2: $(K2) src/k2.h src/ir.h src/read.h src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ $(K2)
build/k4: $(K4) src/k4.h src/ir.h src/read.h src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ $(K4)
build/k3: src/k3.c src/tails.c src/text.c src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ src/k3.c src/tails.c src/text.c

build/kld: $(LD) src/kld.h src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ $(LD)
build/kb11cc: src/kb11cc.c
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ src/kb11cc.c

check: all
	$(PYTHON) tests/run.py

clean:
	rm -rf build
.PHONY: all check clean
