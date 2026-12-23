# show the matches and objects of a small board with my newest code
cd /tmp/k/w/o3; V=/tmp/k/w/ov3
F="-std=c11 -D_POSIX_C_SOURCE=200809L -w -g -O1 -fsanitize=address,undefined"
gcc $F -I$V/engine/src -I$V/engine/tests -I/tmp/k/build/generated -c /tmp/k/review4/scratch/show.c -o /tmp/k/w/show_main.obj || exit 1
cp /tmp/k/w/show_main.obj /tmp/k/w/showm.o; gcc $F $(ls *.o | grep -v test_recognise) /tmp/k/w/showm.o /tmp/k/build/libcopperline_core.a -lm -o /tmp/k/w/show
