#define x 3
#define f(a) f(x * (a))
#undef x
#define x 2
#define g f
#define z z[0]
#define h g(~
#define m(a) a(w)
#define w 0,1
#define t(a) a
#define p() int
#define q(x) x
#define r(x,y) x ## y
#define str(x) # x
f(y+1) + f(f(z)) % t(t(g)(0) + t)(1);
g(x+(3,4)-w) | h 5) & m
	(f)^m(m);
p() i[q()] = { q(1), r(2,3), r(4,), r(,5), r(,) };
char c[2][6] = { str(hello), str() };
#undef h
#define xstr(s) str(s)
#define debug(s, t) printf("x" # s "= %d, x" # t "= %s", \
	x ## s, x ## t)
#define INCFILE(n) vers ## n
#define glue(a, b) a ## b
#define xglue(a, b) glue(a, b)
#define HIGHLOW "hello"
#define LOW LOW ", world"
debug(1, 2);
fputs(str(strncmp("abc\0d", "abc", '\4') // this goes away
	== 0) str(: @\n), s);
xstr(INCFILE(2).h)
glue(HIGH, LOW);
xglue(HIGH, LOW)
#define hash_hash # ## #
#define mkstr(a) # a
#define in_between(a) mkstr(a)
#define join(c, d) in_between(c hash_hash d)
char pp[] = join(x, y);
#define t2(x,y,z) x ## y ## z
int j[] = { t2(1,2,3), t2(,4,5), t2(6,,7), t2(8,9,),
	t2(10,,), t2(,11,), t2(,,12), t2(,,) };
#define debug2(...) fprintf(stderr, __VA_ARGS__)
#define showlist(...) puts(#__VA_ARGS__)
#define report(test, ...) ((test)?puts(#test):\
	printf(__VA_ARGS__))
debug2("Flag");
debug2("X = %d\n", x);
showlist(The first, second, and third items.);
report(x>y, "x is %d but y is %d", x, y);
#define ev(fmt, ...) printf(fmt, ##__VA_ARGS__)
#define ev2(fmt, ...) printf(fmt __VA_OPT__(,) __VA_ARGS__)
#define ev3(fmt, args...) printf(fmt , ## args)
ev("a"); ev("a", 1); ev("a", x, 2); ev2("a"); ev2("a", x); ev3("b"); ev3("b", x);
f(1
#ifdef x
 + 2
#else
 + 3
#endif
 + 4)
line __LINE__ __FILE__
#define HEADER "standard.c"
#define NOTHERE <nothere.h>
#define standard wrong
#if __has_include("standard.c") && __has_include(HEADER) && !__has_include(<nothere.h>) && !__has_include(NOTHERE)
has
#endif
#undef standard
#ifdef nope
#elifdef x
elifdef ok
#endif
-x -glue(-,-) +g +-x
#define EMPTY
#define DEFER(id) id EMPTY
#define EVAL(...) __VA_ARGS__
DEFER(f)(1) EVAL(DEFER(f)(1))
#define AA BB
#define BB AA
AA BB EVAL(AA)
#define foo() bar
foo
()
foo ( ) foo
x
#define fcall(a) a+fcall
fcall(1)(2)(3)
foo // a comment before the arguments
() foo // two (
// of them
/* and */ ()
foo // no arguments
x
