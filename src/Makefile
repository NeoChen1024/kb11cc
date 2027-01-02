# The compiler on 2.11BSD. `make` builds it with cc, `sh three.sh` lets it compile itself, and `make install` installs it.
# libtmpmem.a and tmpmem.h are for other programs too: kcpp keeps macros in it, k1, kas, kld and klto names, and k2 functions.
# The passes know their directory, so DEST must be the same for `make` and for `make install`.
CC=	cc
CFLAGS=	-O
DEST=	/usr/local

KCPP=	kcpp.o kmac.o
K1=	lex.o type.o dfloat.o expr.o gen.o decl.o show.o stmt.o irout.o xout.o
K2=	ir.o read.o read2.o change.o calls.o mem.o irin.o irout.o out.o flow.o ssa.o simple.o opt.o loop.o inline.o \
	piece.o write.o
K3=	k3.o tails.o mem.o asm.o irin.o
K4=	ir.o read.o read4.o mem.o asm.o irin.o out.o flow.o fold.o sel.o ra.o emit.o
KLD=	kld.o ldfile.o ldout.o ldlto.o
KLTO=	klto.o ldfile.o irin.o irout.o xout.o
LIB=	tmpmem.o tmstr.o
KDB=	kdb.o dbfile.o dblines.o dbtypes.o dbproc.o dbkern.o dbcalls.o dbexpr.o
ALL=	kcpp k1 k2 k3 k4 kas kld klto kb11cc kdb libtmpmem.a

all:	${ALL}

kcpp:	${KCPP} libtmpmem.a
	${CC} ${CFLAGS} -i -o kcpp ${KCPP} libtmpmem.a
k1:	${K1} libtmpmem.a
	${CC} ${CFLAGS} -i -o k1 ${K1} libtmpmem.a
k2:	${K2} libtmpmem.a
	${CC} ${CFLAGS} -i -o k2 ${K2} libtmpmem.a
k3:	${K3}
	${CC} ${CFLAGS} -i -o k3 ${K3}
k4:	${K4}
	${CC} ${CFLAGS} -i -o k4 ${K4}
kas:	kas.o libtmpmem.a
	${CC} ${CFLAGS} -i -o kas kas.o libtmpmem.a
kld:	${KLD} libtmpmem.a
	${CC} ${CFLAGS} -i -o kld ${KLD} libtmpmem.a
klto:	${KLTO} libtmpmem.a
	${CC} ${CFLAGS} -i -o klto ${KLTO} libtmpmem.a
kdb:	${KDB}
	${CC} ${CFLAGS} -i -o kdb ${KDB}
kb11cc:	kb11cc.o
	${CC} ${CFLAGS} -i -o kb11cc kb11cc.o
libtmpmem.a:	${LIB}
	rm -f libtmpmem.a
	ar cr libtmpmem.a ${LIB}
	ranlib libtmpmem.a

.c.o:
	${CC} ${CFLAGS} -c $*.c

kb11cc.o:	kb11cc.c
	${CC} ${CFLAGS} -DPASSES='"${DEST}/lib/kb11cc/"' -c kb11cc.c
ldlto.o:	ldlto.c
	${CC} ${CFLAGS} -DPASSES='"${DEST}/lib/kb11cc/"' -c ldlto.c

${KCPP}:	kcpp.h tmpmem.h port.h
${K1}:	k1.h irfile.h tmpmem.h port.h
${K2}:	k2.h ir.h read.h irin.h irfile.h tmpmem.h port.h
${K3}:	ir.h irin.h irfile.h port.h
${K4}:	k4.h ir.h read.h irin.h irfile.h port.h
${KLD}:	kld.h tmpmem.h port.h
${LIB}:	tmpmem.h
klto.o:	kld.h tmpmem.h irin.h irfile.h port.h
${KDB}:	kdb.h port.h
kas.o:	tmpmem.h port.h
kb11cc.o:	port.h

install: all
	-mkdir ${DEST} ${DEST}/bin ${DEST}/lib ${DEST}/lib/kb11cc ${DEST}/include
	for i in kcpp k1 k2 k3 k4 kas kld klto; do \
		install -c -s -m 755 $$i ${DEST}/lib/kb11cc || exit 1; done
	for i in kb11cc kdb; do \
		install -c -s -m 755 $$i ${DEST}/bin || exit 1; done
	install -c -m 644 libtmpmem.a ${DEST}/lib
	ranlib ${DEST}/lib/libtmpmem.a
	install -c -m 644 tmpmem.h ${DEST}/include

# kb11cc as the compiler of the system, after `make install` with the same DEST. Keep the old /bin/cc first, if it has a use.
# libtmpmem.a and tmpmem.h go to /usr/lib and /usr/include.
system: all
	install -c -s -m 755 kcpp /lib/cpp
	install -c -s -m 755 kas /bin/as
	install -c -s -m 755 kld /bin/ld
	install -c -s -m 755 kb11cc /bin/cc
	install -c -m 644 libtmpmem.a /usr/lib
	ranlib /usr/lib/libtmpmem.a
	install -c -m 644 tmpmem.h /usr/include

clean:
	rm -rf *.o ${ALL} two three
