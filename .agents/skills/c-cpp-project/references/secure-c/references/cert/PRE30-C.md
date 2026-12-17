<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/03.rules/17.preprocessor-pre/2.pre30-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# PRE30-C. Do not create a universal character name through concatenation

The C Standard supports universal character names that may be used in identifiers, character constants, and string literals to designate characters that are not in the basic character set. The universal character name `\U` *nnnnnnnn* designates the character whose 8-digit short identifier (as specified by ISO/IEC 10646) is *nnnnnnnn*. Similarly, the universal character name `\u` *nnnn* designates the character whose 4-digit short identifier is *nnnn* (and whose 8-digit short identifier is `0000` *nnnn*).

The C Standard, 5.1.1.2, paragraph 4 [ISO/IEC 9899:2024 ], says

> If a character sequence that matches the syntax of a universal character name is produced by token concatenation (6.10.5.3), the behavior is undefined.

See also undefined behavior 3.

In general, avoid universal character names in identifiers unless absolutely necessary.

## Noncompliant Code Example

This code example is noncompliant because it produces a universal character name by token concatenation:

**Noncompliant:**
``` c
#define assign(uc1, uc2, val) uc1##uc2 = val

void func(void) {
  int \u0401;
  /* ... */
  assign(\,u0401, 4);
  /* ... */
}
```

### Implementation Details

This code compiles and runs with Microsoft Visual Studio 2013, assigning 4 to the variable as expected.

GCC 4.8.1 on Linux refuses to compile this code; it emits a diagnostic reading, "stray '\\' in program," referring to the universal character fragment in the invocation of the `assign` macro.

## Compliant Solution

This compliant solution uses a universal character name but does not create it by using token concatenation:

**Compliant:**
``` c
#define assign(ucn, val) ucn = val
 
void func(void) {
  int \u0401;
  /* ... */
  assign(\u0401, 4);
  /* ... */
}
```

## Risk Assessment

Creating a universal character name through token concatenation results in undefined behavior. See undefined behavior 3.

| Rule | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| PRE30-C | Low | Unlikely | Yes | No | **P2** | **L3** |
