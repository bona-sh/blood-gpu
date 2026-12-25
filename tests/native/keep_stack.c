/* For run_robust.sh leaks, which builds the programs with -Dmain=program_main. The leak checker takes for lost what only
 * locals of main() held, such as the device of a program that ends without releasing it. Here main() runs on a stack in
 * global memory, which the checker searches, so that a report is about memory that nothing at all points to. */
#undef main
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

int program_main(int argc, char **argv);
static _Alignas(16384) char stack[16 << 20];
static int count, code;
static char **args;

/* Keeps the frame of the program's main() clear of the calls that end the thread. */
__attribute__((noinline)) static int below(void) {
    volatile char gap[256 << 10];
    gap[0] = 0;
    int r = program_main(count, args);
    gap[1] = (char)r;
    return r;
}
static void *start(void *arg) { code = below(); return arg; }

int main(int argc, char **argv) {
    pthread_attr_t a;
    pthread_t t;
    count = argc, args = argv;
    if (pthread_attr_init(&a) || pthread_attr_setstack(&a, stack, sizeof stack) || pthread_create(&t, &a, start, NULL) || pthread_join(t, NULL)) abort();
    return code;
}
