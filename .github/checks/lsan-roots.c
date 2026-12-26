/* Make the leak check of the ASan job fast. engine-sanitize.sh links this file
 * into each program of its build. No product build has it.
 *
 * At the end of a program, LeakSanitizer reads all global data and looks for
 * pointers to the heap. The programs of the engine have up to 1.5 GB of global
 * buffers, and a run uses only some megabytes of them. The kernel had to supply
 * each page for this search, so each run of a program needed 0.35 seconds more.
 *
 * A page that the program never used has only the data of the program file, or
 * zeros. So it has no pointer to the heap. This file finds these pages in
 * /proc/self/pagemap and does not give them to the search. All other pages go to
 * the search function of LeakSanitizer, and it does the same work as before:
 * - A page in the swap area counts as used.
 * - The memory of the ASan allocator stays in one piece, because the search
 *   function leaves this memory out, and it stops if it gets a part of it.
 * - If the page map cannot be read, the search gets the full range.
 * - The linker option --wrap puts cp_scan in front of the search function. If a
 *   Clang version has no such function, the link fails.
 * The proof is in engine-sanitize-test.sh. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef CP_PAGE_MAP /* The test uses a file that does not exist. */
#define CP_PAGE_MAP "/proc/self/pagemap"
#endif

enum { CP_MAP_PAGES = 8192 };

/* LeakSanitizer calls the search while all threads stand still, so this memory
 * has one user. */
static uint64_t cp_map[CP_MAP_PAGES];

/* The names in the runtime of Clang: __lsan::ScanGlobalRange with the linker names
 * for --wrap, and __lsan::GetAllocatorGlobalRange. */
void cp_real_scan(uintptr_t begin, uintptr_t end, void *frontier)
    __asm__("__real__ZN6__lsan15ScanGlobalRangeEmmPN11__sanitizer18InternalMmapVectorImEE");
void cp_scan(uintptr_t begin, uintptr_t end, void *frontier)
    __asm__("__wrap__ZN6__lsan15ScanGlobalRangeEmmPN11__sanitizer18InternalMmapVectorImEE");
void cp_allocator(uintptr_t *begin, uintptr_t *end)
    __asm__("_ZN6__lsan23GetAllocatorGlobalRangeEPmS0_");

static void scan(uintptr_t begin, uintptr_t end, void *frontier)
{
    if (begin < end) {
        cp_real_scan(begin, end, frontier);
    }
}

/* Search the used pages between two addresses. */
static void scan_used(long map, uintptr_t begin, uintptr_t end, void *frontier)
{
    const uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE);
    const uint64_t used = UINT64_C(3) << 62U; /* in memory, or in the swap area */
    uintptr_t first = begin;
    uintptr_t at = begin & ~(page - 1U);
    while (at < end) {
        size_t count = (size_t)((end - at + page - 1U) / page);
        if (count > (size_t)CP_MAP_PAGES) {
            count = (size_t)CP_MAP_PAGES;
        }
        const long bytes = (long)(count * sizeof cp_map[0]);
        const long offset = (long)((at / page) * sizeof cp_map[0]);
        if (map < 0 || syscall(SYS_pread64, map, cp_map, bytes, offset) != bytes) {
            break;
        }
        for (size_t i = 0U; i < count; ++i, at += page) {
            if ((cp_map[i] & used) == 0U) {
                scan(first, at, frontier);
                first = at + page;
            }
        }
    }
    scan(first, end, frontier);
}

/* This runs in the thread that LeakSanitizer makes for the search. So it makes
 * system calls without the ASan versions of these functions. */
void cp_scan(uintptr_t begin, uintptr_t end, void *frontier)
{
    const int saved = errno;
    uintptr_t keep = 0U;
    uintptr_t keep_end = 0U;
    const long map = syscall(SYS_openat, AT_FDCWD, CP_PAGE_MAP,
                             O_RDONLY | O_CLOEXEC);
    cp_allocator(&keep, &keep_end);
    if (keep >= begin && keep_end <= end && keep < keep_end) {
        scan_used(map, begin, keep, frontier);
        scan(keep, keep_end, frontier);
        scan_used(map, keep_end, end, frontier);
    } else {
        scan_used(map, begin, end, frontier);
    }
    if (map >= 0) {
        (void)syscall(SYS_close, map);
    }
    errno = saved;
}
