<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/03.rules/15.miscellaneous-msc/6.msc38-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# MSC38-C. Do not treat a predefined identifier as an object if it might only be implemented as a macro

The C Standard, 7.1.4 paragraph 1, [ISO/IEC 9899:2024 ] states

> Any function declared in a header may be additionally implemented as a function-like macro defined in the header, so if a library function is declared explicitly when its header is included, one of the techniques shown later in the next subclause can be used to ensure the declaration is not affected by such a macro. Any macro definition of a function can be suppressed locally by enclosing the name of the function in parentheses, because the name is then not followed by the left parenthesis that indicates expansion of a macro function name. For the same syntactic reason, it is permitted to take the address of a library function even if it is also defined as a macro. 220) The use of #undef to remove any macro definition will also ensure that an actual function is referred to.
>
> 220\) This means that an implementation is required to provide an actual function for each library function, even if it also provides a macro for that function.

However, the C Standard enumerates specific exceptions in which the behavior of accessing an object or function expanded to be a standard library macro definition is undefined. The macros are `assert`, `errno`, `math_errhandling`, `setjmp`, `va_arg`, `va_copy`, `va_end`, and `va_start`, as well as all of the generic functions defined in `stdatomic.h` and `stdbit.h`. These cases are described by undefined behaviors 138, 139, 140, 141, 143, and 145. Programmers must not suppress these macros to access the underlying object or function.

## Noncompliant Code Example ( `assert`)

In this noncompliant code example, the standard `assert()` macro is suppressed in an attempt to pass it as a function pointer to the `execute_handler()` function. Attempting to suppress the `assert()` macro is undefined behavior.

**Noncompliant:**
``` c
#include <assert.h>
 
typedef void (*handler_type)(int);
 
void execute_handler(handler_type handler, int value) {
  handler(value);
}
 
void func(int e) {
  execute_handler(&(assert), e < 0);
} 
```

## Compliant Solution ( `assert`)

In this compliant solution, the `assert()` macro is wrapped in a helper function, removing the undefined behavior:

**Compliant:**
``` c
#include <assert.h>
 
typedef void (*handler_type)(int);
 
void execute_handler(handler_type handler, int value) {
  handler(value);
}
 
static void assert_handler(int value) {
  assert(value);
}
 
void func(int e) {
  execute_handler(&assert_handler, e < 0);
}
```

## Noncompliant Code Example (Redefining `errno`)

Legacy code is apt to include an incorrect declaration, such as the following in this noncompliant code example:

**Noncompliant:**
``` c
extern int errno;
```

## Compliant Solution (Declaring `errno`)

This compliant solution demonstrates the correct way to declare `errno` by including the header ``:

**Compliant:**
``` c
#include <errno.h>
```

C-conforming implementations are required to declare `errno` in ``, although some historic implementations failed to do so.

## Risk Assessment

Accessing objects or functions underlying the specific macros enumerated in this rule is undefined behavior.

| Rule | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| MSC38-C | Low | Unlikely | Yes | No | **P2** | **L3** |
