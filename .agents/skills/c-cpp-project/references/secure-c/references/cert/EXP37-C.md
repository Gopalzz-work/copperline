<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/03.rules/09.expressions-exp/08.exp37-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# EXP37-C. Call functions with the correct number and type of arguments

Do not call a function with the wrong number or type of arguments.

The C Standard identifies two distinct situations in which undefined behavior (UB) may arise as a result of invoking a function using a declaration that is incompatible with its definition or by supplying incorrect types or numbers of arguments:

|                                                                                                |                                                                                                                                                                       |
|------------------------------------------------------------------------------------------------|-----------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| UB                                                                                             | Description                                                                                                                                                           |
| 25 | *A pointer is used to call a function whose type is not compatible with the referenced type (6.3.2.3).*                                                               |
| 37 | *A function is defined with a type that is not compatible with the type (of the expression) pointed to by the expression that denotes the called function (6.5.2.2).* |

Functions that are appropriately declared (as in DCL40-C. Do not create incompatible declarations of the same function or object) will typically generate a compiler diagnostic message if they are supplied with the wrong number or types of arguments. However, there are cases in which supplying the incorrect arguments to a function will, at best, generate compiler warnings. Although such warnings should be resolved, they do not prevent program compilation. (See MSC00-C. Compile cleanly at high warning levels.)

## Noncompliant Code Example

The header `` provides type-generic macros for math functions. Although most functions from the `` header have a complex counterpart in ``, several functions do not. Calling any of the following type-generic functions with complex values is undefined behavior 205.

**Functions That Should Not Be Called with Complex Values**

|  |  |  |  |  |  |  |  |  |  |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ` atan2() ` | ` erf () ` | ` fdim () ` | ` fmin () ` | ` ilogb () ` | ` llround () ` | ` logb () ` | ` nextafter () ` | ` rint () ` | ` tgamma () ` |
| ` cbrt () ` | ` erfc () ` | ` floor () ` | ` fmod () ` | ` ldexp () ` | ` log10 () ` | ` lrint () ` | ` nexttoward () ` | ` round () ` | ` trunc () ` |
| ` ceil () ` | ` exp2 () ` | ` fma () ` | ` frexp () ` | ` lgamma () ` | ` log1p () ` | ` lround () ` | ` remainder () ` | ` scalbn () ` |  |
| ` copysign () ` | ` expm1 () ` | ` fmax () ` | ` hypot () ` | ` llrint () ` | ` log2 () ` | ` nearbyint () ` | ` remquo () ` | ` scalbln () ` |  |



This noncompliant code example attempts to take the base-2 logarithm of a complex number, resulting in undefined behavior:

**Noncompliant:**
``` c
#include <tgmath.h>
 
void func(void) {
  double complex c = 2.0 + 4.0 * I;
  double complex result = log2(c);
}
```

## Compliant Solution (Complex Number)

If the `clog2()` function is not available for an implementation as an extension, the programmer can take the base-2 logarithm of a complex number, using `log()` instead of `log2()`, because `log()` can be used on complex arguments, as shown in this compliant solution:

**Compliant:**
``` c
#include <tgmath.h>

void func(void) {
  double complex c = 2.0 + 4.0 * I;
  double complex result = log(c)/log(2);
}
```

## Compliant Solution (Real Number)

The programmer can use this compliant solution if the intent is to take the base-2 logarithm of the real part of the complex number:

**Compliant:**
``` c
#include <tgmath.h>
 
void func(void) {
  double complex c = 2.0 + 4.0 * I;
  double complex result = log2(creal(c));
}
```

## Noncompliant Code Example

In this noncompliant example, the C standard library function `strchr()` is called through the function pointer `fp` declared with a prototype with incorrectly typed arguments. According to the C Standard, 6.3.2.3, paragraph 8 [ISO/IEC 9899:2024 ]

> A pointer to a function of one type may be converted to a pointer to a function of another type and back again; the result shall compare equal to the original pointer. If a converted pointer is used to call a function whose type is not compatible with the referenced type, the behavior is undefined.

See undefined behavior 25.

**Noncompliant:**
``` c
#include <stdio.h>
#include <string.h>

char *(*fp)();

int main(void) {
  const char *c;
  fp = strchr;
  c = fp('e', "Hello");
  printf("%s\n", c);
  return 0;
}
```

## Compliant Solution

In this compliant solution, the function pointer `fp`, which points to the C standard library function `strchr()`, is declared with the correct parameters and is invoked with the correct number and type of arguments:

**Compliant:**
``` c
#include <stdio.h>
#include <string.h>

char *(*fp)(const char *, int);

int main(void) {
  const char *c;
  fp = strchr;
  c = fp("Hello",'e');
  printf("%s\n", c);
  return 0;
}
```

## Noncompliant Code Example

In this noncompliant example, the function `f()` is defined to take an argument of type `long` but `f()` is called from another file with an argument of type `int`:

**Noncompliant:**
``` c
/* In another source file */
long f(long x) {
  return x < 0 ? -x : x;
}

/* In this source file, no f prototype in scope */
long f();

long g(int x) {
  return f(x);
}
```

## Compliant Solution

In this compliant solution, the prototype for the function `f()` is included in the source file in the scope of where it is called, and the function `f()` is correctly called with an argument of type `long`:

**Compliant:**
``` c
/* In another source file */

long f(long x) {
  return x < 0 ? -x : x;
}

/* f prototype in scope in this source file */

long f(long x);

long g(int x) {
  return f((long)x);
}
```

## Noncompliant Code Example (POSIX)

The POSIX function `open()` [IEEE Std 1003.1:2013 ] is a variadic function with the following prototype:

``` java
int open(const char *path, int oflag, ... );
```

The `open()` function accepts a third argument to determine a newly created file's access mode. If `open()` is used to create a new file and the third argument is omitted, the file may be created with unintended access permissions. (See FIO06-C. Create files with appropriate access permissions.)

In this noncompliant code example from a vulnerability in the `useradd()` function of the `shadow-utils` package CVE-2006-1174, the third argument to `open()` is accidentally omitted:

**Noncompliant:**
``` c
fd = open(ms, O_CREAT | O_EXCL | O_WRONLY | O_TRUNC);
```

Technically, it is incorrect to pass a third argument to open() when not creating a new file (that is, with the O_CREAT flag not set).

## Compliant Solution (POSIX)

In this compliant solution, a third argument is specified in the call to `open()`:

**Compliant:**
``` c
#include <fcntl.h>
 
void func(const char *ms, mode_t perms) {
  /* ... */
  int fd;
  fd = open(ms, O_CREAT | O_EXCL | O_WRONLY | O_TRUNC, perms);
  if (fd == -1) {
    /* Handle error */
  }
}
```

## Risk Assessment

Calling a function with incorrect arguments can result in unexpected or unintended program behavior.

| Rule | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| EXP37-C | Medium | Probable | No | No | **P4** | **L3** |

## CERT-CWE Mapping Notes

Key here for mapping notes

### CWE-685 and EXP37-C

EXP37-C = Union( CWE-685, CWE-686) Intersection( CWE-685, CWE-686) = Ø

### CWE-686 and EXP37-C

Intersection( EXP37-C, FIO47-C) =



-   Invalid argument types passed to format I/O function



EXP37-C – FIO47-C =



-   Invalid argument types passed to non-format I/O function



FIO47-C – EXP37-C =



-   Invalid format string, but correctly matches arguments in number and type



EXP37-C = Union( CWE-685, CWE-686)

Intersection( CWE-685, CWE-686) = Ø

### CWE-628 and EXP37-C

CWE-628 = Union( EXP37-C, list) where list =



-   Improper ordering of function arguments (that does not violate argument types)





-   Wrong argument values or references
