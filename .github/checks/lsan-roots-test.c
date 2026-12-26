/* Programs with planted leaks, for engine-sanitize-test.sh. The argument selects
 * the place of the only pointer to one block of 77 bytes. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>

enum { BIG = 25000000, PAGE_POINTERS = 512 };

static void *in_bss;
static void *in_data = &in_data;
static void *big[BIG]; /* 200 MB */
static _Thread_local void *in_thread;

__attribute__((noinline)) static void *block(void)
{
    char *made = malloc(77U);
    if (made == NULL) {
        abort();
    }
    made[0] = 'x';
    return made;
}

__attribute__((noinline)) static void **page_of_big(void)
{
    const uintptr_t at = (uintptr_t)&big[BIG / 2];
    return (void **)((at + 4095U) & ~(uintptr_t)4095U);
}

__attribute__((noinline)) static int plant(const char *place)
{
    if (strcmp(place, "none") == 0) {
        return 0;
    }
    if (strcmp(place, "lost") == 0) {
        (void)block();
    } else if (strcmp(place, "overwritten") == 0) {
        big[BIG - 1] = block();
        big[BIG - 1] = NULL;
    } else if (strcmp(place, "bss") == 0) {
        in_bss = block();
    } else if (strcmp(place, "data") == 0) {
        in_data = block();
    } else if (strcmp(place, "first") == 0) {
        big[0] = block();
    } else if (strcmp(place, "late") == 0) {
        big[BIG - 1] = block();
    } else if (strcmp(place, "page-start") == 0) {
        *page_of_big() = block();
    } else if (strcmp(place, "page-end") == 0) {
        page_of_big()[PAGE_POINTERS - 1] = block();
    } else if (strcmp(place, "thread") == 0) {
        in_thread = block();
    } else if (strcmp(place, "chain") == 0) {
        void **next = malloc(sizeof *next);
        if (next == NULL) {
            abort();
        }
        *next = block();
        big[BIG / 3] = next;
    } else if (strcmp(place, "swap") == 0) {
        void **page = page_of_big();
        *page = block();
        (void)madvise(page, 4096U, MADV_PAGEOUT);
    } else {
        return 2;
    }
    return 0;
}

/* Remove the pointers that the calls before left on the stack. ASan would put this
 * array in the heap. */
__attribute__((noinline, no_sanitize("address"))) static void clean_stack(void)
{
    volatile char old[65536];
    for (size_t i = 0U; i < sizeof old; ++i) {
        old[i] = 0;
    }
}

int main(int argc, char **argv)
{
    const int result = argc == 2 ? plant(argv[1]) : 2;
    clean_stack();
    return result;
}
