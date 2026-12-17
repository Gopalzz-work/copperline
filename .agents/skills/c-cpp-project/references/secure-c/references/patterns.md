# Compliant C patterns

Each pattern names the CERT rule that it satisfies. The code is C11 and compiles with
`-std=c11 -Wall -Wextra -Wpedantic -Wconversion`. Copy the pattern. Do not copy the noncompliant form.

## Contents

1. Checked integer arithmetic
2. Allocation of arrays
3. realloc without a leak
4. One cleanup path for each function
5. Bounded string copy and concatenation
6. Parse a number from text
7. Read a line
8. Character classification
9. Format strings
10. Bounds checks on indexes
11. Read binary data from a buffer
12. Run another program
13. Signal handlers
14. Random numbers and secrets
15. Read a character with getc

## 1. Checked integer arithmetic [INT30-C, INT32-C, INT31-C]

Check before the operation. After the operation, the defect has already occurred.

```c
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Unsigned: wraparound is defined, but a wrapped size is a defect. */
static bool size_add(size_t a, size_t b, size_t *out) {
  if (a > SIZE_MAX - b) return false;
  *out = a + b;
  return true;
}

static bool size_mul(size_t a, size_t b, size_t *out) {
  if (b != 0 && a > SIZE_MAX / b) return false;
  *out = a * b;
  return true;
}

/* Signed: overflow is undefined behavior. */
static bool int_add(int a, int b, int *out) {
  if ((b > 0 && a > INT_MAX - b) || (b < 0 && a < INT_MIN - b)) return false;
  *out = a + b;
  return true;
}

/* Division: zero divisor and INT_MIN / -1 [INT33-C]. */
static bool int_div(int a, int b, int *out) {
  if (b == 0 || (a == INT_MIN && b == -1)) return false;
  *out = a / b;
  return true;
}
```

GCC and Clang have `__builtin_add_overflow` and `__builtin_mul_overflow`. C23 has `ckd_add` and `ckd_mul`
in `<stdckdint.h>`. Use them only if the project allows compiler extensions or C23.

Conversions [INT31-C]: check the range before a narrowing or sign-changing conversion.

```c
static bool long_to_int(long v, int *out) {
  if (v < INT_MIN || v > INT_MAX) return false;
  *out = (int)v;
  return true;
}

static bool int_to_size(int v, size_t *out) {
  if (v < 0) return false;
  *out = (size_t)v;
  return true;
}
```

Shifts [INT34-C]: the count must be less than the width of the type. Shift unsigned values only.

```c
static uint32_t shl32(uint32_t v, unsigned n) { return n < 32u ? v << n : 0u; }
```

## 2. Allocation of arrays [MEM35-C, ERR33-C, INT30-C]

```c
#include <stdlib.h>

struct item { int id; double weight; };

struct item *items_new(size_t count) {
  if (count == 0 || count > SIZE_MAX / sizeof(struct item)) return NULL;
  struct item *p = malloc(count * sizeof *p);
  return p; /* The caller checks for NULL. */
}
```

- Use `sizeof *p`, not `sizeof(type)`. The size then stays correct if the type of `p` changes.
- `calloc(count, sizeof *p)` checks the multiplication and sets the memory to zero.
- `malloc(0)` can return `NULL` or a unique pointer. Do not depend on either result [MEM04-C].

## 3. realloc without a leak [MEM31-C, MEM30-C]

```c
static int grow(int **buf, size_t *cap) {
  size_t new_cap;
  if (!size_mul(*cap, 2, &new_cap) || new_cap > SIZE_MAX / sizeof **buf) return -1;
  int *tmp = realloc(*buf, new_cap * sizeof **buf);
  if (tmp == NULL) return -1; /* *buf is still valid and still owned by the caller. */
  *buf = tmp;
  *cap = new_cap;
  return 0;
}
```

Never write `p = realloc(p, n)`. If `realloc` fails, the old block leaks.

## 4. One cleanup path for each function [MEM31-C, FIO42-C, MEM12-C]

```c
#include <stdio.h>

int process_file(const char *path) {
  int rc = -1;
  FILE *f = NULL;
  char *buf = NULL;

  f = fopen(path, "rb");
  if (f == NULL) goto cleanup;
  buf = malloc(4096);
  if (buf == NULL) goto cleanup;

  if (fread(buf, 1, 4096, f) == 0 && ferror(f)) goto cleanup;
  rc = 0;

cleanup:
  free(buf);            /* free(NULL) is safe. */
  if (f != NULL && fclose(f) == EOF) rc = -1;
  return rc;
}
```

- Release resources in the reverse order of acquisition.
- The MSVC CRT marks `fopen` as deprecated. Define `_CRT_SECURE_NO_WARNINGS` for portable code.
  Do not change to `fopen_s` unless the code is for Windows only.
- After `free(p)`, set `p = NULL` if `p` stays in scope [MEM01-C].

## 5. Bounded string copy and concatenation [STR31-C, STR32-C, STR38-C]

`strncpy` does not add a null terminator when the source is too long. `strncat` takes the free space, not
the buffer size. Use `snprintf` and check its result.

```c
#include <stdio.h>
#include <string.h>

/* Returns 0 on success, -1 on truncation or error. dst always has a null terminator if dst_size > 0. */
static int copy_str(char *dst, size_t dst_size, const char *src) {
  if (dst_size == 0) return -1;
  int n = snprintf(dst, dst_size, "%s", src);
  return (n < 0 || (size_t)n >= dst_size) ? -1 : 0;
}

static int append_str(char *dst, size_t dst_size, const char *src) {
  size_t len = strnlen(dst, dst_size); /* POSIX. Use a loop if strnlen is not available. */
  if (len == dst_size) return -1;      /* dst has no null terminator. */
  return copy_str(dst + len, dst_size - len, src);
}
```

- A buffer for a string of `n` characters needs `n + 1` bytes.
- Do not pass a `wchar_t` string to a `char` function, or the opposite [STR38-C].
- Do not modify a string literal. Declare it `const char *` [STR30-C].
- C11 Annex K (`strcpy_s`) is optional and absent from glibc. Do not depend on it in portable code.

## 6. Parse a number from text [ERR34-C, ERR30-C, INT31-C]

`atoi` gives no error and has undefined behavior for an out-of-range value.

```c
#include <errno.h>
#include <limits.h>
#include <stdlib.h>

static int parse_int(const char *s, int *out) {
  char *end;
  errno = 0;
  long v = strtol(s, &end, 10);
  if (end == s) return -1;                     /* no digits */
  if (*end != '\0') return -1;                 /* text after the number */
  if (errno == ERANGE || v < INT_MIN || v > INT_MAX) return -1;
  *out = (int)v;
  return 0;
}
```

For unsigned values, `strtoul` accepts a leading `-` and wraps the value. Reject a leading `-` first.

## 7. Read a line [FIO20-C, FIO37-C, STR31-C]

```c
#include <limits.h>
#include <stdio.h>
#include <string.h>

/* Returns 0 on success, 1 at EOF, -1 on error or if the line is too long. */
static int read_line(FILE *f, char *buf, size_t size) {
  if (size > INT_MAX) return -1;
  if (fgets(buf, (int)size, f) == NULL) return ferror(f) ? -1 : 1;
  char *nl = strchr(buf, '\n');
  if (nl != NULL) { *nl = '\0'; return 0; }
  if (feof(f)) return 0;                       /* last line without a newline */
  int c;
  while ((c = getc(f)) != '\n' && c != EOF) {} /* discard the rest of the long line */
  return -1;
}
```

Never use `gets`. Do not write `buf[strlen(buf) - 1] = '\0'`. If `fgets` reads a null byte first,
`strlen` is 0 and the index is out of bounds [FIO37-C].

## 8. Character classification [STR37-C, STR34-C]

```c
#include <ctype.h>

static int count_digits(const char *s) {
  int n = 0;
  for (; *s != '\0'; s++) {
    if (isdigit((unsigned char)*s)) n++;
  }
  return n;
}
```

A negative `char` value other than `EOF` is undefined behavior for `<ctype.h>` functions.

## 9. Format strings [FIO30-C, FIO47-C]

```c
printf("%s", user_text);      /* correct */
/* printf(user_text);            incorrect: user_text can contain %n or %s */
printf("%zu items\n", count); /* size_t uses %zu */
printf("%" PRIu32 "\n", u32); /* <inttypes.h> macros for fixed-width types */
```

The same rule applies to `syslog`, `fprintf`, `snprintf` and each wrapper that takes a format.
Add `__attribute__((format(printf, n, m)))` to a project wrapper if the compiler is GCC or Clang.

## 10. Bounds checks on indexes [ARR30-C, INT32-C]

```c
static int table_get(const int *table, size_t len, size_t idx, int *out) {
  if (idx >= len) return -1;   /* size_t cannot be negative, so one test is enough. */
  *out = table[idx];
  return 0;
}
```

If the index is signed, test `idx < 0` too. Compare the length, not `sizeof` of a pointer parameter.
`sizeof` of an array parameter gives the size of a pointer [ARR01-C].

Pointer arithmetic: check the length before you form the pointer. Do not form the pointer and then test it.

```c
if (len > (size_t)(end - p)) return -1;  /* correct */
/* if (p + len > end) return -1;            incorrect: p + len can be out of bounds */
```

## 11. Read binary data from a buffer [EXP39-C, EXP36-C, INT30-C]

Do not cast a byte buffer to a `struct` pointer or an `int` pointer. The alignment and the aliasing are
undefined behavior. Read each field with explicit byte order.

```c
static int read_u32_be(const unsigned char *buf, size_t len, size_t off, uint32_t *out) {
  if (off > len || len - off < 4) return -1;
  *out = ((uint32_t)buf[off] << 24) | ((uint32_t)buf[off + 1] << 16) |
         ((uint32_t)buf[off + 2] << 8) | (uint32_t)buf[off + 3];
  return 0;
}
```

Treat a length field from the input as hostile. Check it against the remaining bytes before you use it.

## 12. Run another program [ENV33-C, ENV03-C]

`system()` and `popen()` pass the string to a shell. A shell interprets characters in the data.

```c
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;

static int run_ls(const char *dir) {
  char *const argv[] = {"ls", "-l", "--", (char *)dir, NULL};
  pid_t pid;
  if (posix_spawn(&pid, "/bin/ls", NULL, NULL, argv, environ) != 0) return -1;
  int status;
  if (waitpid(pid, &status, 0) == -1) return -1;
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
```

On Windows, `CreateProcess` also parses one command line. Quote each argument, or avoid the call.

## 13. Signal handlers [SIG30-C, SIG31-C]

```c
#include <signal.h>

static volatile sig_atomic_t stop_requested = 0;

static void on_sigint(int sig) {
  (void)sig;
  stop_requested = 1;          /* The only action. No printf, malloc or free. */
}
```

The main loop reads `stop_requested`. Use `sigaction` on POSIX, not `signal`.

## 14. Random numbers and secrets [MSC30-C, MSC32-C, MSC41-C, MEM03-C]

- `rand` is not secure. For keys, tokens and nonces, use `getrandom` (Linux), `arc4random_buf` (BSD, macOS)
  or `BCryptGenRandom` (Windows). Check the result.
- Do not put passwords or keys in the source.
- Clear secrets with `explicit_bzero` (glibc, BSD), `SecureZeroMemory` (Windows) or `memset_s` (Annex K).
  A compiler can remove a plain `memset` before `free`.

## 15. Read a character with getc [FIO34-C, INT31-C]

```c
int c;                                   /* int, not char */
while ((c = getc(f)) != EOF) {
  /* use (unsigned char)c */
}
if (ferror(f)) { /* report the error */ }
```

A `char` variable cannot hold every byte value and `EOF`. A 0xFF byte can then match `EOF`.
