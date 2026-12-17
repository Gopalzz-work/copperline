<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/03.rules/09.expressions-exp/10.exp40-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# EXP40-C. Do not modify constant objects

The C Standard, 6.7.4, paragraph 7 [IS O/IEC 9899:2024 ], states

> If an attempt is made to modify an object defined with a `const` -qualified type through use of an lvalue with non- `const` -qualified type, the behavior is undefined.

See also undefined behavior 61.

There are existing compiler implementations that allow `const` -qualified objects to be modified without generating a warning message.

Avoid casting away `const` qualification because doing so makes it possible to modify `const` -qualified objects without issuing diagnostics. (See EXP05-C. Do not cast away a const qualification and STR30-C. Do not attempt to modify string literals for more details.)

## Noncompliant Code Example

This noncompliant code example allows a constant object to be modified:

**Noncompliant:**
``` c
const int **ipp;
int *ip;
const int i = 42;

void func(void) {
  ipp = &ip; /* Constraint violation */
  *ipp = &i; /* Valid */
  *ip = 0;   /* Modifies constant i (was 42) */
}
```

The first assignment is unsafe because it allows the code that follows it to attempt to change the value of the `const` object `i`.

### Implementation Details

If `ipp`, `ip`, and `i` are declared as automatic variables, this example compiles without warning with Microsoft Visual Studio 2013 when compiled in C mode ( `/TC`) and the resulting program changes the value of `i`. GCC 4.8.1 generates a warning but compiles, and the resulting program changes the value of `i`.

If `ipp`, `ip`, and `i` are declared with static storage duration, this program compiles without warning and terminates abnormally with Microsoft Visual Studio 2013, and compiles with warning and terminates abnormally with GCC 4.8.1.

## Compliant Solution

The compliant solution depends on the intent of the programmer. If the intent is that the value of `i` is modifiable, then it should not be declared as a constant, as in this compliant solution:

**Compliant:**
``` c
int **ipp;
int *ip;
int i = 42;

void func(void) {
  ipp = &ip; /* Valid */
  *ipp = &i; /* Valid */
  *ip = 0; /* Valid */
}
```

If the intent is that the value of i is not meant to change, then do not write noncompliant code that attempts to modify it.

## Risk Assessment

Modifying constant objects through nonconstant references is undefined behavior 61.

| Rule | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| EXP40-C | Low | Unlikely | Yes | No | **P2** | **L3** |
