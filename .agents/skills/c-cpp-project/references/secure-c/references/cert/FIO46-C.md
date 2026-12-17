<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/03.rules/11.input-output-fio/13.fio46-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# FIO46-C. Do not access a closed file

Using the value of a pointer to a `FILE` object after the associated file is closed is undefined behavior. (See undefined behavior 153.) Programs that close the standard streams (especially `stdout` but also `stderr` and `stdin`) must be careful not to use these streams in subsequent function calls, particularly those that implicitly operate on them (such as `printf()`, `perror()`, and `getchar()`).

This rule can be generalized to other file representations.

## Noncompliant Code Example

In this noncompliant code example, the `stdout` stream is used after it is closed:

**Noncompliant:**
``` c
#include <stdio.h>
 
int close_stdout(void) {
  if (fclose(stdout) == EOF) {
    return -1;
  }
 
  printf("stdout successfully closed.\n");
  return 0;
}
```

## Compliant Solution

In this compliant solution, `stdout` is not used again after it is closed. This must remain true for the remainder of the program, or `stdout` must be assigned the address of an open file object.

**Compliant:**
``` c
#include <stdio.h>

int close_stdout(void) {
  if (fclose(stdout) == EOF) {
    return -1;
  }

  fputs("stdout successfully closed.", stderr);
  return 0;
}
```

## Risk Assessment

Using the value of a pointer to a `FILE` object after the associated file is closed is undefined behavior 153.

| Rule | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| FIO46-C | Medium | Unlikely | No | No | **P2** | **L3** |
