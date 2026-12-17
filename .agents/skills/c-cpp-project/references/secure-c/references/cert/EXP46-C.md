<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/03.rules/09.expressions-exp/15.exp46-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# EXP46-C. Do not use a bitwise operator with a Boolean-like operand

Mixing bitwise and relational operators in the same full expression can be a sign of a logic error in the expression where a logical operator is usually the intended operator. Do not use the bitwise AND ( `&`), bitwise OR ( `|`), or bitwise XOR ( `^`) operators with an operand of type `_Bool`, or the result of a *relational-expression* or *equality-expression*. If the bitwise operator is intended, it should be indicated with use of a parenthesized expression.

## Noncompliant Code Example

In this noncompliant code example, a bitwise `&` operator is used with the results of two *equality-expressions*:

**Noncompliant:**
``` c
if (getuid() == 0 & getgid() == 0) {
  /* ... */
}
```

## Compliant Solution

This compliant solution uses the `&&` operator for the logical operation within the conditional expression:

**Compliant:**
``` c
if (getuid() == 0 && getgid() == 0) {
  /* ... */
}
```

## Risk Assessment

| Rule | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| EXP46-C | Low | Likely | Yes | No | **P6** | **L2** |

## CERT-CWE Mapping Notes

Key here for mapping notes

### CWE-480 and EXP46-C

Intersection( EXP45-C, EXP46-C) = Ø

CWE-480 = Union( EXP46-C, list) where list =

-   Usage of incorrect operator besides s/&/&&/ or s/\|/\|\|/
