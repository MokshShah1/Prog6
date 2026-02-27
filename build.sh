set -e

gcc -std=c11 -O2 -Wall -Wextra -Werror -pedantic -c libtdmm/tdmm.c -o tdmm.o
ar rcs libtdmm.a tdmm.o

gcc -std=c11 -O2 -Wall -Wextra -Werror -pedantic main.c libtdmm.a -o hw6