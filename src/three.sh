# On 2.11BSD: the compiler of this directory, which cc made, compiles itself, and the result does it again. The second and the
# third compiler must be the same. The options go to both, for example -priv.
here=`pwd`
make || exit 1
from=$here
for i in two three
do
	rm -rf $i
	mkdir $i
	cp *.[ch] Makefile $i
	(cd $i; make CC="$from/kb11cc -B$from/" CFLAGS="-O $*") || exit 1
	from=$here/$i
done
for i in *.o
do
	cmp two/$i three/$i || bad=1
done
for i in kcpp k1 k2 k3 k4 kas kld klto kb11cc kdb
do
	cmp two/$i three/$i || bad=1
done
case $bad in 1) echo the compilers are different; exit 1;; esac
size kcpp k1 k2 k3 k4 kld klto two/kcpp two/k? two/kld two/klto three/kcpp three/k? three/kld three/klto
echo the second and the third compiler are the same
