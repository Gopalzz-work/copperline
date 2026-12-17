<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/08.recommendations/17.preprocessor-pre/10.pre09-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# PRE09-C. Do not replace secure functions with deprecated or obsolescent functions

Macros are frequently used in the remediation of existing code to globally replace one identifier with another, for example, when an existing API changes. Although some risk is always involved, this practice becomes particularly dangerous if a function name is replaced with the function name of a deprecated or obsolescent function. Deprecated functions are defined by the C Standard and Technical Corrigenda. Obsolescent functions are defined by MSC24-C. Do not use deprecated or obsolescent functions.

Although compliance with rule MSC24-C. Do not use deprecated or obsolescent functions guarantees compliance with this recommendation, the emphasis of this recommendation is the extremely risky and deceptive practice of replacing functions with less secure alternatives.

## Noncompliant Code Example

The Internet Systems Consortium's (ISC) Dynamic Host Configuration Protocol (DHCP) contained a vulnerability that introduced several potential buffer overflow conditions [VU#654390 ]. ISC DHCP makes use of the `vsnprintf()` function for writing various log file strings; `vsnprintf()` is defined in the Portable Operating System Interface (POSIX ®), Base Specifications, Issue 7 [IEEE Std 1003.1:2013 ] as well as in the C Standard. For systems that do not support `vsnprintf()`, a C include file was created that defines the `vsnprintf()` function to `vsprintf()`, as shown in this noncompliant code example:

**Noncompliant:**
``` c
#define vsnprintf(buf, size, fmt, list) \
vsprintf(buf, fmt, list)
```

The `vsprintf()` function does not check bounds. Consequently, `size` is discarded, creating the potential for a buffer overflow when untrusted data is used.

## Compliant Solution

The solution is to include an implementation of the missing function `vsnprintf()` to eliminate the dependency on external library functions when they are not available. This compliant solution assumes that `__USE_ISOC11` is not defined on systems that fail to provide a `vsnprintf()` implementation:

**Compliant:**
``` c
#include <stdio.h>
#ifndef __USE_ISOC11
  /* Reimplements vsnprintf() */
  #include "my_stdio.h"
#endif
```

## Risk Assessment

Replacing secure functions with less secure functions is a very risky practice because developers can be easily fooled into trusting the function to perform a security check that is absent. This may be a concern, for example, as developers attempt to adopt more secure functions that might not be available on all platforms.

| Recommendation | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| PRE09-C | High | Likely | Yes | No | **P18** | **L1** |
