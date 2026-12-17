<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/03.rules/16.posix-pos/17.pos54-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# POS54-C. Detect and handle POSIX library errors

All standard library functions, including I/O functions and memory allocation functions, return either a valid value or a value of the correct return type that indicates an error (for example, −1 or a null pointer). Assuming that all calls to such functions will succeed and failing to check the return value for an indication of an error is a dangerous practice that may lead to unexpected or undefined behavior when an error occurs. It is essential that programs detect and appropriately handle all errors in accordance with an error-handling policy, as discussed in ERR00-C. Adopt and implement a consistent and comprehensive error-handling policy.  In addition to the C standard library functions mentioned in ERR33-C. Detect and handle standard library errors, the following functions defined in POSIX require error checking (list is not all-inclusive).

The successful completion or failure of each of the standard library functions listed in the following table shall be determined either by comparing the function’s return value with the value listed in the column labeled “Error Return” or by calling one of the library functions mentioned in the footnotes to the same column.

|                                 |                                         |                     |                       |
|---------------------------------|-----------------------------------------|---------------------|-----------------------|
| Function                        | Successful Return                       | Error Return        | `errno`  |
| `fmemopen()`       | Pointer to a `FILE` object | `NULL` | `ENOMEM` |
| `open_memstream()` | Pointer to a `FILE` object | `NULL` | `ENOMEM` |
| `posix_memalign()` | `0`                        | Nonzero             | Unchanged             |

Setting `errno` is a POSIX [ISO/IEC 9945:2008 ] extension to the C Standard. On error, `posix_memalign()` returns a value that corresponds to one of the constants defined in the `` header. The function does not set `errno`. The `posix_memalign()` function is optional and is not required to be provided by POSIX-conforming implementations.

## Noncompliant Code Example ( POSIX)

In this noncompliant code example, `fmemopen()` and `open_memstream()` are assumed to succeed. However, if the calls fail, the two file pointers `in` and `out` will be null and the program will have undefined behavior.

**Noncompliant:**
``` c
#include <stdio.h>
#include <string.h>

int main(int argc, char *argv[]) {
  FILE *out;
  FILE *in;
  size_t size;
  char *ptr;

  if (argc != 2) {
    /* Handle error */
  }

  in = fmemopen(argv[1], strlen(argv[1]), "r");
  /* Use in */

  out = open_memstream(&ptr, &size);
  /* Use out */

  return 0;
}
```

## Compliant Solution (POSIX)

A compliant solution avoids assuming that `fmemopen()` and `open_memstream()` succeed regardless of its arguments and tests the return value of the function before using the file pointers `in` and `out`:

**Compliant:**
``` c
#include <stdio.h>
#include <string.h>

int main(int argc, char *argv[]) {
  FILE *out;
  FILE *in;
  size_t size;
  char *ptr;

  if (argc != 2) {
    /* Handle error */
  }

  in = fmemopen(argv[1], strlen(argv[1]), "r");

  if (in == NULL){
    /* Handle error */
  }
  /* Use in */

  out = open_memstream(&ptr, &size);

  if (out == NULL){
    /* Handle error */
  }
  /* Use out */
  return 0;
}
```

## Exceptions

****POS54-C-EX1:**** *This exception has been removed.*

**POS54-C-EX2:** The exception from ERR33-C. Detect and handle standard library errors (that is ERR33-C-EX1) applies to this rule. See that exception for more information.

## Risk Assessment

Failing to detect error conditions can lead to unpredictable results, including abnormal program termination and denial-of-service attacks or, in some situations, could even allow an attacker to run arbitrary code.

| Rule | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| POS54-C | High | Likely | Yes | Yes | **P27** | **L1** |

## CERT-CWE Mapping Notes

Key here for mapping notes

### CWE-252/CWE-253/CWE-391 and ERR33-C/POS54-C

Independent( ERR33-C, POS54-C, FLP32-C, ERR34-C)

Intersection( CWE-252, CWE-253) = Ø

CWE-391 = Union( CWE-252, CWE-253)

CWE-391 = Union( ERR33-C, POS54-C, list) where list =

-   Ignoring return values of functions outside the C or POSIX standard libraries
