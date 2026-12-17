<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/08.recommendations/15.miscellaneous-msc/06.msc06-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# MSC06-C. Beware of compiler optimizations

Subclause 5.1.2.3 of the C Standard [ISO/IEC 9899:2011 ] states:

> In the abstract machine, all expressions are evaluated as specified by the semantics. An actual implementation need not evaluate part of an expression if it can deduce that its value is not used and that no needed side effects are produced (including any caused by calling a function or accessing a volatile object).

This clause gives compilers the leeway to remove code deemed unused or unneeded when building a program. Although this functionality is usually beneficial, sometimes the compiler removes code that it thinks is not needed but has been added for a specific (often security-related) purpose.

## Noncompliant Code Example ( `memset()`)

An example of unexpected and unwanted compiler optimizations involves  overwriting the memory of a buffer that is used to store sensitive data. As a result, care must always be taken when dealing with sensitive data to ensure that operations on it always execute as intended. Some compiler optimization modes can remove code sections if the optimizer determines that doing so will not alter the behavior of the program. In this noncompliant code example, optimization may remove the call to `memset()` (which the programmer had hoped would clear sensitive memory) because the variable is not accessed following the write. Check compiler documentation for information about this compiler-specific behavior and which optimization levels can cause this behavior to occur.

**Noncompliant:**
``` c
void getPassword(void) {
  char pwd[64];
  if (GetPassword(pwd, sizeof(pwd))) {
    /* Checking of password, secure operations, etc. */
  }
  memset(pwd, 0, sizeof(pwd));
}
```

For all of the compliant solutions provided for this recommendation, it is strongly recommended that the programmer inspect the generated assembly code in the optimized release build to ensure that memory is actually cleared and none of the function calls are optimized out.

## Noncompliant Code Example ( `   Touching Memory  `)

This noncompliant code example accesses the buffer again after the call to `memset()`. This technique prevents some compilers from optimizing out the call to `memset()` but does not work for all implementations. For example, the MIPSpro compiler and versions 3 and later of GCC cleverly nullify only the first byte and leave the rest intact. Check compiler documentation to guarantee this behavior for a specific platform.

**Noncompliant:**
``` c
void getPassword(void) {
  char pwd[64];
  if (retrievePassword(pwd, sizeof(pwd))) {
    /* Checking of password, secure operations, etc. */
  }
  memset(pwd, 0, sizeof(pwd));
  *(volatile char*)pwd= *(volatile char*)pwd;
}
```

## Noncompliant Code Example (Windows)

This noncompliant code example uses the `ZeroMemory()` function provided by many versions of the Microsoft Visual Studio compiler:

**Noncompliant:**
``` c
void getPassword(void) {
  char pwd[64];
  if (retrievePassword(pwd, sizeof(pwd))) {
    /* Checking of password, secure operations, etc. */
  }
  ZeroMemory(pwd, sizeof(pwd));
}
```

A call to `ZeroMemory()` may be optimized out in a similar manner to a call to `memset()`.

## Compliant Solution (Windows)

This compliant solution uses a `SecureZeroMemory()` function provided by many versions of the Microsoft Visual Studio compiler. The documentation for the `SecureZeroMemory()` function guarantees that the compiler does not optimize out this call when zeroing memory.

**Compliant:**
``` c
void getPassword(void) {
  char pwd[64];
  if (retrievePassword(pwd, sizeof(pwd))) {
    /* Checking of password, secure operations, etc. */
  }
  SecureZeroMemory(pwd, sizeof(pwd));
}
```

## Compliant Solution (Windows)

The `#pragma` directives in this compliant solution instruct the compiler to avoid optimizing the enclosed code. This `#pragma` directive is supported on some versions of Microsoft Visual Studio and could be supported on other compilers. Check compiler documentation to ensure its availability and its optimization guarantees.

**Compliant:**
``` c
void getPassword(void) {
  char pwd[64];
  if (retrievePassword(pwd, sizeof(pwd))) {
    /* Checking of password, secure operations, etc. */
  }
#pragma optimize("", off)
  memset(pwd, 0, sizeof(pwd));
#pragma optimize("", on)
}
```

## Compliant Solution (C99)

`memset_s()` is one of the C11 Annex K bounds-checking interfaces (K.3.7.4.1). Annex K is optional and still poorly supported, so this compliant solution defines its own function with that name and signature. It uses the `volatile` type qualifier to inform the compiler that the memory should be overwritten and that the call to the `memset_s()` function should not be optimized out. Unfortunately, this compliant solution may not be as efficient as possible because of the nature of the `volatile` type qualifier preventing the compiler from optimizing the code at all. Typically, some compilers are smart enough to replace calls to `memset()` with equivalent assembly instructions that are much more efficient than the `memset()` implementation. Implementing a `memset_s()` function as shown in the example may prevent the compiler from using the optimal assembly instructions and can result in less efficient code. Check compiler documentation and the assembly output from the compiler.

**Compliant:**
``` c
/* memset_s.c */
errno_t memset_s(void *v, rsize_t smax, int c, rsize_t n) {
  if (v == NULL) return EINVAL;
  if (smax > RSIZE_MAX) return EINVAL;
  if (n > smax) return EINVAL;

  volatile unsigned char *p = v;
  while (smax-- && n--) {
    *p++ = c;
  }

  return 0;
}

/* getPassword.c */
extern errno_t memset_s(void *v, rsize_t smax, int c, rsize_t n);

void getPassword(void) {
  char pwd[64];

  if (retrievePassword(pwd, sizeof(pwd))) {
     /* Checking of password, secure operations, etc. */
  }
  if (memset_s(pwd, sizeof(pwd), 0, sizeof(pwd)) != 0) {
    /* Handle error */
  }
}
```

However, note that both calling functions and accessing `volatile` -qualified objects can still be optimized out (while maintaining strict conformance to the standard), so this compliant solution still might *not* work in some cases.  The `memset_explicit()` function introduced in C23 is the preferred solution (see MSC41-C. Never hard code sensitive information for an example).  The `memset_s()` function, introduced in C11's Annex K, serves the same purpose but is not widely implemented.  If neither function is available on your implementation, this compliant solution is the best alternative, and can be discarded once one of them is supported.

## Noncompliant Code Example

In rare cases, use of an empty infinite loop may be unavoidable. For example, an empty loop may be necessary on a platform that does not support `sleep(3)` or an equivalent function. Another example occurs in OS kernels. A task started before normal scheduler functionality is available may not have access to `sleep(3)` or an equivalent function. An empty infinite loop that does nothing within the loop body is a suboptimal solution because it consumes CPU cycles but performs no useful operations. An optimizing compiler can remove such a loop, which can lead to unexpected results. According to the C Standard, subclause 6.8.5, paragraph 6 [ISO/IEC 9899:2011 ],

> An iteration statement whose controlling expression is not a constant expression, that performs no input/output operations, does not access volatile objects, and performs no synchronization or atomic operations in its body, controlling expression, or (in the case of a `for` statement) its *expression-3*, may be assumed by the implementation to terminate. 157
>  157) This is intended to allow compiler transformations, such as removal of empty loops, even when termination cannot be proven.

This noncompliant code example implements an idle task that continuously executes a loop without executing any instructions within the loop. An optimizing compiler could remove the `while` loop in the example.

**Noncompliant:**
``` c
static int always = 1;
int main(void) {
  while (always) { }
}
```

## Compliant Solution ( `while`)

To avoid the loop being optimized away, this compliant solution uses a constant expression `(1)` as the controlling expression in the `while` loop:

**Compliant:**
``` c
int main(void) {
  while (1) { }
}
```

## Compliant Solution ( `for)`

According to the C Standard, subclause 6.8.5.3, paragraph 2, omitting the *expression-2* from a `for` loop will replace that expression with a nonzero constant.

**Compliant:**
``` c
int main(void) {
  for (;;) { }
}
```

## Risk Assessment

If the compiler optimizes out memory-clearing code, an attacker can gain access to sensitive data.

| Recommendation | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| MSC06-C | Medium | Probable | Yes | Yes | **P12** | **L1** |
