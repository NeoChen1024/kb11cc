# The compiler for this computer. `make check` runs the tests (README.md).
CC      ?= cc
CFLAGS  ?= -O2 -g
STRICT   = -std=gnu89 -fwrapv -Wall -Wextra -Wno-parentheses -Wno-missing-braces -Wno-missing-field-initializers \
    -Wno-sign-compare -Wno-implicit-fallthrough
PYTHON  ?= python3
-include local.mk
export KB11_EXEC KB11_ROOT

CPP_ = src/kcpp.c src/kmac.c $(TMPMEM)
TMPMEM = src/tmpmem.c src/tmstr.c
K1 = src/lex.c src/type.c src/dfloat.c src/expr.c src/gen.c src/decl.c src/show.c src/stmt.c src/irout.c src/xout.c $(TMPMEM)
K2 = src/ir.c src/read.c src/read2.c src/change.c src/calls.c src/mem.c src/irin.c src/irout.c src/out.c src/flow.c src/ssa.c src/simple.c src/opt.c src/loop.c src/inline.c src/piece.c src/write.c $(TMPMEM)
K4 = src/ir.c src/read.c src/read4.c src/mem.c src/asm.c src/irin.c src/out.c src/flow.c src/fold.c src/sel.c src/ra.c src/emit.c
K3 = src/k3.c src/tails.c src/mem.c src/asm.c src/irin.c
LD = src/kld.c src/ldfile.c src/ldout.c src/ldlto.c $(TMPMEM)
LTO = src/klto.c src/ldfile.c src/irin.c src/irout.c src/xout.c $(TMPMEM)

all: build/kcpp build/k1 build/k2 build/k3 build/k4 build/kas build/kld build/klto build/kb11cc build/irtext
build/kcpp: $(CPP_) src/kcpp.h src/tmpmem.h src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ $(CPP_)
build/k1: $(K1) src/k1.h src/irfile.h src/tmpmem.h src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ $(K1)
build/k2: $(K2) src/k2.h src/ir.h src/read.h src/irin.h src/irfile.h src/tmpmem.h src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ $(K2)
build/k4: $(K4) src/k4.h src/ir.h src/read.h src/irin.h src/irfile.h src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ $(K4)
build/k3: $(K3) src/ir.h src/irin.h src/irfile.h src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ $(K3)

build/irtext: src/irtext.c src/irin.c src/irin.h src/irfile.h src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ src/irtext.c src/irin.c
build/kas: src/kas.c $(TMPMEM) src/tmpmem.h src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ src/kas.c $(TMPMEM)
build/kld: $(LD) src/kld.h src/tmpmem.h src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ $(LD)
build/klto: $(LTO) src/kld.h src/tmpmem.h src/irin.h src/irfile.h src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ $(LTO)
build/kb11cc: src/kb11cc.c
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ src/kb11cc.c

check: all
	$(PYTHON) tests/run.py

clean:
	rm -rf build
.PHONY: all check clean
