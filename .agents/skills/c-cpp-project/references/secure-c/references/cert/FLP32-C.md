<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/03.rules/10.floating-point-flp/3.flp32-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# FLP32-C. Prevent or detect domain and range errors in math functions

The C Standard, 7.12.1 [ISO/IEC 9899:2024 ], defines three types of errors that relate specifically to math functions in ``.  Paragraph 2 states

> *A domain error* occurs if an input argument is outside the domain over which the mathematical function is defined.

Paragraph 3 states

> A *pole error* (also known as a singularity or infinitary) occurs if the mathematical function has an exact infinite result as the finite input argument(s) are approached in the limit.

Paragraph 4 states

> a *range error* occurs if and only if the result overflows or underflows

An example of a domain error is the square root of a negative number, such as `sqrt(-1.0)`, which has no meaning in real arithmetic. Contrastingly, 10 raised to the 1-millionth power, `   pow(10., 1e6)  `, cannot be represented in many floating-point implementations because of the limited range of the type `double` and consequently constitutes a range error. In both cases, the function will return some value, but the value returned is not the correct result of the computation. An example of a pole error is `log(0.0)`, which results in negative infinity.

Programmers can prevent domain and pole errors by carefully bounds-checking the arguments before calling mathematical functions and taking alternative action if the bounds are violated.

Range errors usually cannot be prevented because they are dependent on the implementation of floating-point numbers as well as on the function being applied. Instead of preventing range errors, programmers should attempt to detect them and take alternative action if a range error occurs.

The following table lists the `double` forms of standard mathematical functions, along with checks that should be performed to ensure a proper input domain, and indicates whether they can also result in range or pole errors, as reported by the C Standard. Both `float` and `   long double  ` forms of these functions also exist but are omitted from the table for brevity. If a function has a specific domain over which it is defined, the programmer must check its input values. The programmer must also check for range errors where they might occur. The standard math functions not listed in this table, such as `fabs()`, have no domain restrictions and cannot result in range or pole errors.

| Function | Domain | Range | Pole |
| --- | --- | --- | --- |
| ` acos(x) ` | ` -1 <= x && x <= 1 ` | No | No |
| ` asin(x) ` | ` -1 <= x && x <= 1 ` | Yes | No |
| ` atan(x) ` | None | Yes | No |
| ` atan2(y, x) ` | ` None ` | No | No |
| ` acosh(x) ` | ` x >= 1 ` | Yes | No |
| ` asinh(x) ` | None | Yes | No |
| ` atanh(x) ` | ` -1 < x && x < 1 ` | Yes | Yes |
| ` cosh(x) `, ` sinh(x) ` | None | Yes | No |
| ` exp(x) `, ` exp2(x) `, ` expm1(x) ` | None | Yes | No |
| ` ldexp(x, exp) ` | None | Yes | No |
| ` log(x) `, ` log10(x) `, ` log2(x) ` | ` x >= 0 ` | No | Yes |
| ` log1p(x) ` | ` x >= -1 ` | No | Yes |
| ` ilogb(x) ` | ` x != 0 && !isinf(x) && !isnan(x) ` | Yes | No |
| ` logb(x) ` | ` x != 0 ` | Yes | Yes |
| ` scalbn(x, n) `, ` scalbln(x, n) ` | None | Yes | No |
| ` hypot(x, y) ` | None | Yes | No |
| ` pow(x,y) ` | ` x > 0 \|\| (x == 0 && y > 0) \|\| `  ( ` x < 0 && y ` is an integer) | Yes | Yes |
| ` sqrt(x) ` | ` x >= 0 ` | No | No |
| ` erf(x) ` | None | Yes | No |
| ` erfc(x) ` | None | Yes | No |
| ` lgamma(x) `, ` tgamma(x) ` | ` x != 0 && ` ` ! ` ( ` x < 0 && x ` is an integer) | Yes | Yes |
| ` lrint(x) `, ` lround(x) ` | None | Yes | No |
| ` fmod(x, y) `, ` remainder(x, y) `,  ` remquo(x, y, quo) ` | ` y != 0 ` | Yes | No |
| ` nextafter(x, y) `,  ` nexttoward(x, y) ` | None | Yes | No |
| ` fdim(x,y) ` | None | Yes | No |
| ` fma(x,y,z) ` | None | Yes | No |

## Domain and Pole Checking

The most reliable way to handle domain and pole errors is to prevent them by checking arguments beforehand, as in the following exemplar:

``` java
double safe_sqrt(double x) {
  if (x < 0) {
    fprintf(stderr, "sqrt requires a nonnegative argument");
    /* Handle domain / pole error */
  }
  return sqrt (x);
}
```

## Range Checking

Programmers usually cannot prevent range errors, so the most reliable way to handle them is to detect when they have occurred and act accordingly.

The exact treatment of error conditions from math functions is tedious. The C Standard, 7.12.1 paragraph 5 [ISO/IEC 9899:2024 ], defines the following behavior for floating-point overflow:

> A floating result overflows if a finite result value with ordinary accuracy would have magnitude (absolute value) too large for the representation with full precision in the specified type. A result that is exactly an infinity does not overflow. If a floating result overflows and default rounding is in effect, then the function returns the value of the macro HUGE \_ VAL, HUGE \_ VALF, or HUGE \_ VALL according to the return type, with the same sign as the correct value of the function; however, for the types with reduced-precision representations of numbers beyond the overflow threshold, the function may return a representation of the result with less than full precision for the type. If a floating result overflows and default rounding is in effect and the integer expression math \_ errhandling & MATH \_ ERRNO is nonzero, then the integer expression errno acquires the value ERANGE. If a floating result overflows, and the integer expression math \_ errhandling & MATH \_ ERREXCEPT is nonzero, the "overflow" floating-point exception is raised (regardless of whether default rounding is in effect).

It is preferable not to check for errors by comparing the returned value against `HUGE_VAL` or `0` for several reasons:

-   These are, in general, valid (albeit unlikely) data values.
-   Making such tests requires detailed knowledge of the various error returns for each math function.
-   Multiple results aside from `HUGE_VAL` and `0` are possible, and programmers must know which are possible in each case.
-   Different versions of the library have varied in their error-return behavior.

It can be unreliable to check for math errors using `errno` because an implementation might not set `errno`. For real functions, the programmer determines if the implementation sets `errno` by checking whether `   math_errhandling & MATH_ERRNO  ` is nonzero.

The C Standard, 7.3.2, paragraph 1 [ISO/IEC 9899:2024 ],  states:

> an implementation may set `errno` but is not required to.

The obsolete *System V Interface Definition* (SVID3) [UNIX 1992 ] provides more control over the treatment of errors in the math library. The programmer can define a function named `matherr()` that is invoked if errors occur in a math function. This function can print diagnostics, terminate the execution, or specify the desired return value. The `matherr()` function has not been adopted by C or POSIX, so it is not generally portable.

The following error-handing template uses C Standard functions for floating-point errors when the C macro `math_errhandling` is defined and indicates that they should be used; otherwise, it examines `errno`:

``` java
#include <math.h>
#include <fenv.h>
#include <errno.h>
 
/* ... */
/* Use to call a math function and check errors */
{
  #pragma STDC FENV_ACCESS ON

  if (math_errhandling & MATH_ERREXCEPT) {
    feclearexcept(FE_ALL_EXCEPT);
  }
  errno = 0;

  /* Call the math function */

  if ((math_errhandling & MATH_ERRNO) && errno != 0) {
    /* Handle range error */
  } else if ((math_errhandling & MATH_ERREXCEPT) &&
             fetestexcept(FE_INVALID | FE_DIVBYZERO |
                          FE_OVERFLOW | FE_UNDERFLOW) != 0) {
    /* Handle range error */
  }
}
```

See FLP03-C. Detect and handle floating-point errors for more details on how to detect floating-point errors.

## Subnormal Numbers

A subnormal number is a nonzero number that does not use all of its precision bits [IEEE 754 2019 ]. These numbers can be used to represent values that are closer to 0 than the smallest normal number (one that uses all of its precision bits). However, the `asin()`, `asinh()`, `atan()`, `atanh()`, and `erf()` functions, along with their `float` analogues, may produce range errors, specifically when passed a subnormal number. When, evaluated with a subnormal number, these functions can produce an inexact, subnormal value, which is an underflow error.

The C Standard, 7.12.1, paragraph 6 [ISO/IEC 9899:2024 ], defines the following behavior for floating-point underflow:

> The result underflows if a nonzero result value with ordinary accuracy would have magnitude (absolute value) less than the minimum normalized number in the type; however a zero result that is specified to be an exact zero does not underflow. Also, a result with ordinary accuracy and the magnitude of the minimum normalized number may underflow. 269) If the result underflows, the function returns an implementation-defined value whose magnitude is no greater than the smallest normalized positive number in the specified type; if the integer expression math \_ errhandling & MATH \_ ERRNO is nonzero, whether errno acquires the value ERANGE is implementation-defined; if the integer expression math \_ errhandling & MATH \_ ERREXCEPT s nonzero, whether the"underflow" floating-point exception is raised is implementation-defined.

Implementations that support floating-point arithmetic but do not support subnormal numbers, such as IBM S/360 hex floating-point or nonconforming IEEE-754 implementations that skip subnormals (or support them by flushing them to zero), can return a range error when calling one of the following families of functions with the following arguments:

-   `    fmod         ((min+subnorm), min)    `-`    remainder         ((min+                  subnorm      `), min)
-   `    remquo         ((min+                  subnorm      `), min, quo)

where `min` is the minimum value for the corresponding floating point type and `subnorm` is a subnormal value.

If Annex F is supported and subnormal results are supported, the returned value is exact and a range error cannot occur. The C Standard, F.10.7.1 paragraph 2 [ISO/IEC 9899:2024 ], specifies the following for the `fmod()`, `remainder()`, and `remquo()` functions:

> When subnormal results are supported, the returned value is exact and is independent of the current rounding direction mode.

Annex F, subclause F.10.7.2, paragraph 2, and subclause F.10.7.3, paragraph 2, of the C Standard identify when subnormal results are supported.

## Noncompliant Code Example ( `sqrt()`)

This noncompliant code example determines the square root of `x`:

**Noncompliant:**
``` c
#include <math.h>
 
void func(double x) {
  double result;
  result = sqrt(x);

  /* Use result... */
}
```

However, this code may produce a domain error if `x` is negative.

## Compliant Solution ( `sqrt()`)

Because this function has domain errors but no range errors, bounds checking can be used to prevent domain errors:

**Compliant:**
``` c
#include <math.h>
 
void func(double x) {
  double result;

  if (isless(x, 0.0)) {
    /* Handle domain error */
  }

  result = sqrt(x);

  /* Use result... */
}
```

## Noncompliant Code Example ( `sinh()`, Range Errors)

This noncompliant code example determines the hyperbolic sine of `x`:

**Noncompliant:**
``` c
#include <math.h>
 
void func(double x) {
  double result;
  result = sinh(x);

  /* Use result... */
}
```

This code may produce a range error if `x` has a very large magnitude.

## Compliant Solution ( `sinh()`, Range Errors)

Because this function has no domain errors but may have range errors, the programmer must detect a range error and act accordingly:

**Compliant:**
``` c
#include <math.h>
#include <fenv.h>
#include <errno.h>
 
void func(double x) { 
  double result;
  {
    #pragma STDC FENV_ACCESS ON
    if (math_errhandling & MATH_ERREXCEPT) {
      feclearexcept(FE_ALL_EXCEPT);
    }
    errno = 0;

    result = sinh(x);

    if ((math_errhandling & MATH_ERRNO) && errno != 0) {
      /* Handle range error */
    } else if ((math_errhandling & MATH_ERREXCEPT) &&
               fetestexcept(FE_INVALID | FE_DIVBYZERO |
                            FE_OVERFLOW | FE_UNDERFLOW) != 0) {
      /* Handle range error */
    }
  }
 
  /* Use result... */
}
```

## Noncompliant Code Example ( `pow()`)

This noncompliant code example raises `x` to the power of `y`:

**Noncompliant:**
``` c
#include <math.h>
 
void func(double x, double y) {
  double result;
  result = pow(x, y);

  /* Use result... */
}
```

This code may produce a domain error if `x` is negative and `y` is not an integer value or if `x` is 0 and `y` is 0. A domain error or pole error may occur if `x` is 0 and `y` is negative, and a range error may occur if the result cannot be represented as a `double`.

## Compliant Solution ( `pow()`)

Because the `pow()` function can produce domain errors, pole errors, and range errors, the programmer must first check that `x` and `y` lie within the proper domain and do not generate a pole error and then detect whether a range error occurs and act accordingly:

**Compliant:**
``` c
#include <math.h>
#include <fenv.h>
#include <errno.h>
 
void func(double x, double y) {
  double result;

  if (((x == 0.0f) && islessequal(y, 0.0)) || isless(x, 0.0)) {
    /* Handle domain or pole error */
  }

  {
    #pragma STDC FENV_ACCESS ON
    if (math_errhandling & MATH_ERREXCEPT) {
      feclearexcept(FE_ALL_EXCEPT);
    }
    errno = 0;

    result = pow(x, y);
 
    if ((math_errhandling & MATH_ERRNO) && errno != 0) {
      /* Handle range error */
    } else if ((math_errhandling & MATH_ERREXCEPT) &&
               fetestexcept(FE_INVALID | FE_DIVBYZERO |
                            FE_OVERFLOW | FE_UNDERFLOW) != 0) {
      /* Handle range error */
    }
  }

  /* Use result... */
}
```

## Noncompliant Code Example ( `asin()`, Subnormal Number)

This noncompliant code example determines the inverse sine of `x`:

**Noncompliant:**
``` c
#include <math.h>

void func(float x) {
  float result = asinf(x);

    /* Use result... */
}
```

## Compliant Solution ( `asin()`, Subnormal Number)

Because this function permits domain errors or range errors, the programmer must detect either and act accordingly. As noted earlier, a subnormal number may produce a range error, which must be detected:

**Compliant:**
``` c
#include <math.h>
#include <fenv.h>
#include <errno.h>
void func(float x) {
  if (isless(x, -1.0f) || isgreater(x, 1.0f)) {
    /* Handle domain error */
  }

  float result;

  {
    #pragma STDC FENV_ACCESS ON
    if (math_errhandling & MATH_ERREXCEPT) {
      feclearexcept(FE_ALL_EXCEPT);
    }
    errno = 0;

    result = asinf(x);

    if ((math_errhandling & MATH_ERRNO) && errno != 0) {
      /* Handle range error */
    } else if ((math_errhandling & MATH_ERREXCEPT) &&
               fetestexcept(FE_INVALID | FE_DIVBYZERO |
                            FE_OVERFLOW | FE_UNDERFLOW) != 0) {
      /* Handle range error */
    }
  }

  /* Use result... */
}
```

## Risk Assessment

Failure to prevent or detect domain and range errors in math functions may cause unexpected results.

| Rule | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| FLP32-C | Medium | Probable | Yes | Yes | **P12** | **L1** |

## CERT-CWE Mapping Notes

Key here for mapping notes

### CWE-391 and FLP32-C

Intersection( CWE-391, FLP32-C) =



-   Failure to detect range errors in floating-point calculations



CWE-391 - FLP32-C



-   Failure to detect errors in functions besides floating-point calculations



FLP32-C – CWE-391 =



-   Failure to detect domain errors in floating-point calculations



### CWE-682 and FLP32-C

Independent( INT34-C, FLP32-C, INT33-C) CWE-682 = Union( FLP32-C, list) where list =



-   Incorrect calculations that do not involve floating-point range errors
