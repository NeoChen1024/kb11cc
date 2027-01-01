/* The types of the target, on each computer. The cc of 2.11BSD defines pdp11. */
#ifndef PORT_H
#define PORT_H
#ifdef pdp11
typedef int i16;
typedef unsigned u16;
typedef long i32;
typedef unsigned long u32;
#else
typedef short i16;
typedef unsigned short u16;
typedef int i32;
typedef unsigned u32;
#endif
typedef unsigned char u8;
/* A number that has 8 bits only because the memory of a PDP-11 is small */
#ifdef pdp11
typedef u8 small;
#else
typedef u16 small;
#endif

/* An object of kb11cc -slim has no code, and refers to this symbol. So no linker takes it for a complete one. */
#define SLIM "kldlto"

#endif
