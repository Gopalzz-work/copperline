<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/08.recommendations/12.integers-int/12.int13-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# INT13-C. Use bitwise operators only on unsigned operands

Bitwise operators include the complement operator `~`, bitwise shift operators `>>` and `<<`, bitwise AND operator `&`, bitwise exclusive OR operator `^`, bitwise inclusive OR operator `|` and compound assignment operators \>\>=, \<\<=, &=, ^= and \|=. Bitwise operators should be used only with unsigned integer operands, as the results of bitwise operations on signed integers are implementation-defined.

The C11 standard, section 6.5, paragraph 4 [ISO/IEC 9899:2011 ], states:

> Some operators (the unary operator \~, and the binary operators \<\<, \>\>, &, ^, and \|, collectively described as bitwise operators) shall have operands that have integral type. These operators return values that depend on the internal representations of integers, and thus have implementation-defined and undefined aspects for signed types.

Furthermore, the bitwise shift operators \<\< and `>>` are undefined under many circumstances, and are implementation-defined for signed integers for more circumstances; see rule INT34-C. Do not shift an expression by a negative number of bits or by greater than or equal to the number of bits that exist in the operand for more information.

### Implementation details

The Microsoft C compiler documentation says that:

> Bitwise operations on signed integers work the same as bitwise operations on unsigned integers.

On-line GCC documentation about the implementation of bitwise operations on signed integers says:

> Bitwise operators act on the representation of the value including both the sign and value bits, where the sign bit is considered immediately above the highest-value value bit.

## Noncompliant Code Example (Right Shift)

The right-shift operation may be implemented as either an arithmetic (signed) shift or a logical (unsigned) shift. If `E1` in the expression `   E1 >> E2  ` has a signed type and a negative value, the resulting value is implementation-defined. Also, a bitwise shift can result in undefined behavior. (See INT34-C. Do not shift an expression by a negative number of bits or by greater than or equal to the number of bits that exist in the operand.)

This noncompliant code example can result in an error condition on implementations in which an arithmetic shift is performed, and the sign bit is propagated as the number is shifted [Dowd 2006 ]:

**Noncompliant:**
``` c
int rc = 0;
int stringify = 0x80000000;
char buf[sizeof("256")];
rc = snprintf(buf, sizeof(buf), "%u", stringify >> 24);
if (rc == -1 || rc >= sizeof(buf)) {
  /* Handle error */
}
```

In this example, `   stringify >> 24  ` evaluates to `0xFFFFFF80`, or 4,294,967,168. When converted to a string, the resulting value `"4294967168"` is too large to store in `buf` and is truncated by `snprintf()`.

If this code had been implemented using `sprintf()` instead of `snprintf()`, this noncompliant code example would have resulted in a buffer overflow.

## Compliant Solution (Right Shift)

In this compliant solution, `stringify` is declared as an `unsigned` integer. The value of the result of the right-shift operation is the integral part of the quotient of `stringify` `   / 2 ^ 24  `:

**Compliant:**
``` c
int rc = 0;
unsigned int stringify = 0x80000000;
char buf[sizeof("256")];
rc = snprintf(buf, sizeof(buf), "%u", stringify >> 24);
if (rc == -1 || rc >= sizeof(buf)) {
  /* Handle error */
}
```

## Exceptions

**INT13-C-EX1:** When used as bit flags, it is acceptable to use preprocessor macros or enumeration constants as arguments to the `&` and `|` operators even if the value is not explicitly declared as unsigned.

**Compliant:**
``` c
fd = open(file_name, UO_WRONLY | UO_CREAT | UO_EXCL | UO_TRUNC, 0600);
```

**INT13-C-EX2:** If the right-side operand to a shift operator is known at compile time, it is acceptable for the value to be represented with a signed type provided it is positive.

**Compliant:**
``` c
#define SHIFT 24
foo = 15u >> SHIFT;
```

## Risk Assessment

Performing bitwise operations on signed numbers can lead to buffer overflows and the execution of arbitrary code by an attacker in some cases, unexpected or implementation-defined behavior in others.

| Recommendation | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| INT13-C | High | Unlikely | Yes | No | **P6** | **L2** |
