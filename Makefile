# The compiler for this computer. `make check` runs the tests (README.md).
CC      ?= cc
CFLAGS  ?= -O2 -g
STRICT   = -std=gnu89 -fwrapv -Wall -Wextra -Wno-parentheses -Wno-missing-braces -Wno-missing-field-initializers \
    -Wno-sign-compare -Wno-implicit-fallthrough
PYTHON  ?= python3
-include local.mk
export KB11_EXEC KB11_ROOT

K1 = src/lex.c src/type.c src/dfloat.c src/expr.c src/gen.c src/decl.c src/stmt.c

all: build/k1 build/k3 build/kb11cc
build/k1: $(K1) src/k1.h src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ $(K1)
build/k3: src/k3.c src/port.h
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ src/k3.c

build/kb11cc: src/kb11cc.c
	@mkdir -p $(@D)
	$(CC) $(STRICT) $(CFLAGS) -o $@ src/kb11cc.c

check: all
	$(PYTHON) tests/run.py

clean:
	rm -rf build
.PHONY: all check clean
