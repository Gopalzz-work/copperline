<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/03.rules/11.input-output-fio/08.fio40-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# FIO40-C. Reset strings on fgets() or fgetws() failure

If either of the C Standard `fgets()` or `fgetws()` functions fail, the contents of the array being written is indeterminate. (See undefined behavior 175.)  It is necessary to reset the string to a known value to avoid errors on subsequent string manipulation functions.

## Noncompliant Code Example

In this noncompliant code example, an error flag is set if `fgets()` fails. However, `buf` is not reset and has indeterminate contents when it is written to `stdout`:

**Noncompliant:**
``` c
#include <stdio.h>
 
enum { BUFFER_SIZE = 1024 };
void func(FILE *file) {
  char buf[BUFFER_SIZE];

  if (fgets(buf, sizeof(buf), file) == NULL) {
    /* Set error flag and continue */
  }
  fputs(buf, stdout);
}
```

## Compliant Solution

In this compliant solution, `buf` is set to an empty string if `fgets()` fails. The equivalent solution for `fgetws()` would set `buf` to an empty wide string.

**Compliant:**
``` c
#include <stdio.h>
 
enum { BUFFER_SIZE = 1024 };

void func(FILE *file) {
  char buf[BUFFER_SIZE];

  if (fgets(buf, sizeof(buf), file) == NULL) {
    /* Set error flag and continue */
    *buf = '\0';
  }
  fputs(buf, stdout);
}
```

## Exceptions

**FIO40-C-EX1:** If the string goes out of scope immediately following the call to `fgets()` or `fgetws()` or is not referenced in the case of a failure, it need not be reset.

## Risk Assessment

Making invalid assumptions about the contents of an array modified by `fgets()` or `fgetws()` can result in undefined behavior 175 and abnormal program termination.

| Rule | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| FIO40-C | Low | Probable | Yes | Yes | **P6** | **L2** |
