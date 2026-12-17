<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/03.rules/12.integers-int/8.int36-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# INT36-C. Converting a pointer to integer or integer to pointer

Although programmers often use integers and pointers interchangeably in C, pointer-to-integer and integer-to-pointer conversions are implementation-defined.

Conversions between integers and pointers can have undesired consequences depending on the implementation.

According to the C Standard, subclause 6.3.2.3 [ISO/IEC 9899:2024 ],

> An integer may be converted to any pointer type. Except as previously specified, the result is implementation-defined, may not be correctly aligned, may not point to an entity of the referenced type, and can produce an indeterminate representation when stored into an object.

> Any pointer type may be converted to an integer type. Except as previously specified, the result is implementation-defined. If the result cannot be represented in the integer type, the behavior is undefined. The result is not required to be in the range of values of any integer type.

Do not convert an integer type to a pointer type if the resulting pointer is incorrectly aligned, does not point to an entity of the referenced type, or is a non-value representation.

Do not convert a pointer type to an integer type if the result cannot be represented in the integer type. (See undefined behavior 23.)

The mapping between pointers and integers must be consistent with the addressing structure of the execution environment. Issues may arise, for example, on architectures that have a segmented memory model.

## Noncompliant Code Example

The size of a pointer can be greater than the size of an integer, such as in an implementation where pointers are 64 bits and unsigned integers are 32 bits. This code example is noncompliant on such implementations because the result of converting the 64-bit `ptr` cannot be represented in the 32-bit integer type:

**Noncompliant:**
``` c
void f(void) {
  char *ptr;
  /* ... */
  unsigned int number = (unsigned int)ptr;
  /* ... */
}
```

## Compliant Solution

Any valid pointer to `void` can be converted to `intptr_t` or `uintptr_t` and back with no change in value. (See **INT36-EX2**.) The C Standard guarantees that a pointer to `void` may be converted to or from a pointer to any object type and back again and that the result must compare equal to the original pointer. Consequently, converting directly from a `   char *  ` pointer to a `uintptr_t`, as in this compliant solution, is allowed on implementations that support the `uintptr_t` type.

**Compliant:**
``` c
#include <stdint.h>
 
void f(void) {
  char *ptr;
  /* ... */
  uintptr_t number = (uintptr_t)ptr;
  /* ... */
}
```

## Noncompliant Code Example

In this noncompliant code example, the pointer `ptr` is converted to an integer value. The high-order 9 bits of the number are used to hold a flag value, and the result is converted back into a pointer. This example is noncompliant on an implementation where pointers are 64 bits and unsigned integers are 32 bits because the result of converting the 64-bit `ptr` cannot be represented in the 32-bit integer type.

**Noncompliant:**
``` c
void func(unsigned int flag) {
  char *ptr;
  /* ... */
  unsigned int number = (unsigned int)ptr;
  number = (number & 0x7fffff) | (flag << 23);
  ptr = (char *)number;
}
```

A similar scheme was used in early versions of Emacs, limiting its portability and preventing the ability to edit files larger than 8MB.

## Compliant Solution

This compliant solution uses a `struct` to provide storage for both the pointer and the flag value. This solution is portable to machines of different word sizes, both smaller and larger than 32 bits, working even when pointers cannot be represented in any integer type.

**Compliant:**
``` c
struct ptrflag {
  char *pointer;
  unsigned int flag : 9;
} ptrflag;
 
void func(unsigned int flag) {
  char *ptr;
  /* ... */
  ptrflag.pointer = ptr;
  ptrflag.flag = flag;
}
```

## Noncompliant Code Example

It is sometimes necessary to access memory at a specific location, requiring a literal integer to pointer conversion. For example, in this noncompliant code a pointer is set directly to an integer constant:

**Noncompliant:**
``` c
unsigned int *g(void) {
  unsigned int *ptr = (unsigned int*) 0xdeadbeef;
  /* ... */
  return ptr;
} 
```

Use of integer literals as memory addresses in ISO C, like this example, is implementation-defined. This makes the code nonportable and on some platforms the result might not be correctly aligned, might not point to an entity of the referenced type, and might be a non-value representation. This makes every integer literal use as memory address a security concern.

## Compliant Solution

Unfortunately, use of an integer literal to access a specific memory location cannot be made portable and safe while strictly conforming to ISO C.

A particular platform (that is, hardware, operating system, compiler, and Standard C library) might guarantee that a memory address is correctly aligned for the pointer type and actually contains a value for that type. When using an integer literal as a memory address, due care must be taken to ensure proper use for every platform that the code will execute on. For example, a common practice is to ensure that integer literals access memory addresses that are known to point to hardware that provides valid values for the specific targeted platforms. Another consideration is to annotate that the code is for specific targeted platforms and is nonportable.

## Exceptions

**INT36-C-EX1:** The integer value 0 can be converted to a pointer; it becomes the null pointer.

**INT36-C-EX2:** Any valid pointer to `void` can be converted to `intptr_t` or `uintptr_t` or their underlying types and back again with no change in value. Use of underlying types instead of `intptr_t` or `uintptr_t` is discouraged, however, because it limits portability.

**Compliant:**
``` c
#include <assert.h>
#include <stdint.h>
 
void h(void) {
  intptr_t i = (intptr_t)(void *)&i;
  uintptr_t j = (uintptr_t)(void *)&j;

  void *ip = (void *)i;
  void *jp = (void *)j;

  assert(ip == &i);
  assert(jp == &j);
}
```

**INT36-C-EX3:** An integer may be converted to a `void*` and back as long as the pointer is not dereferenced, and the integer is in range (that is, the appropriate range for an `intptr_t` or `uintptr_t`).

The following POSIX code passes an integer, cast as a `void*` to a thread, and the thread prints the integer.

**Compliant:**
``` c
#include <stdio.h>
#include <pthread.h>

void *print_int(void *ptr) {
  intptr_t i = (intptr_t) ptr;
  printf("The number is %jd\n", i);
  return NULL;
}

int main(void) {
  pthread_t thr1;
  intptr_t i = 123;
  int result;

   if ((result = pthread_create(&thr1, NULL, print_int, (void *)i)) != 0) {
    /* Handle error */
  }

  pthread_exit(NULL);
  return 0;
}
```

## Risk Assessment

Converting from pointer to integer or vice versa results in code that is not portable and may create unexpected pointers to invalid memory locations.

| Rule | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| INT36-C | Low | Probable | Yes | No | **P4** | **L3** |

## CERT-CWE Mapping Notes

Key here for mapping notes

### CWE-758 and INT36-C

Independent( INT34-C, INT36-C, MEM30-C, MSC37-C, FLP32-C, EXP33-C, EXP30-C, ERR34-C, ARR32-C)

CWE-758 = Union( INT36-C, list) where list =

-   Undefined behavior that results from anything other than integer \<-> pointer conversion

### CWE-704 and INT36-C

CWE-704 = Union( INT36-C, list) where list =

-   Incorrect (?) typecast that is not between integers and pointers

### CWE-587 and INT36-C

Intersection( CWE-587, INT36-C) =

-   Setting a pointer to an integer value that is ill-defined (non-value representation, improperly aligned, mis-typed, etc)

CWE-587 – INT36-C =

-   Setting a pointer to a valid integer value (eg points to an object of the correct t ype)

INT36-C – CWE-587 =

-   Illegal pointer-to-integer conversion

Intersection(INT36-C,CWE-466) = ∅

Intersection(INT36-C,CWE-466) = ∅

An e xample explaining the above two equations follows:

`   static char x[3];  `

`   char* foo() {  `

`   int x_int = (int) x; // x_int = 999 eg  `

`   return x_int + 5; // returns 1004, violates CWE 466  `

`   }  `

`...  `

`   int y_int = foo(); // violates CWE-466  `

`   char* y = (char*) y_int; //  // well-defined but y may be invalid, violates INT36-C  `

`   char c = *y; // indeterminate value, out-of-bounds read, violates CWE-119  `
