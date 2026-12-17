<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/08.recommendations/09.expressions-exp/14.exp15-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# EXP15-C. Do not place a semicolon on the same line as an if, for, or while statement

Do not use a semicolon on the same line as an `if`, `for`, or `while` statement because it typically indicates programmer error and can result in unexpected behavior.

## Noncompliant Code Example

In this noncompliant code example, a semicolon is used on the same line as an `if` statement:

**Noncompliant:**
``` c
if (a == b); {
  /* ... */
}
```

## Compliant Solution

It is likely, in this example, that the semicolon was accidentally inserted:

**Compliant:**
``` c
if (a == b) {
  /* ... */
}
```

## Risk Assessment

Errors of omission can result in unintended program flow.

| Recommendation | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| EXP15-C | High | Likely | Yes | Yes | **P27** | **L1** |
