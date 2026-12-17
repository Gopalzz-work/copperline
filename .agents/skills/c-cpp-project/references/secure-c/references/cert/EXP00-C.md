<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/08.recommendations/09.expressions-exp/02.exp00-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# EXP00-C. Use parentheses for precedence of operation

C programmers commonly make errors regarding the precedence rules of C operators because of the unintuitive low-precedence levels of `&`, `|`, `^`, `<<`, and `>>`. Mistakes regarding precedence rules can be avoided by the suitable use of parentheses. Using parentheses defensively reduces errors and, if not taken to excess, makes the code more readable.

Subclause 6.5 of the C Standard defines the precedence of operation by the order of the subclauses.

## Noncompliant Code Example

The intent of the expression in this noncompliant code example is to test the least significant bit of `x`:

**Noncompliant:**
``` c
x & 1 == 0
```

Because of operator precedence rules, the expression is parsed as

**Noncompliant:**
``` c
x & (1 == 0)
```

which evaluates to

**Noncompliant:**
``` c
(x & 0)
```

and then to `0`.

## Compliant Solution

In this compliant solution, parentheses are used to ensure the expression evaluates as expected:

**Compliant:**
``` c
(x & 1) == 0
```

## Exceptions

**EXP00-C-EX1:** Mathematical expressions that follow algebraic order do not require parentheses. For instance, in the expression

``` java
x + y * z
```

the multiplication is performed before the addition by mathematical convention. Consequently, parentheses to enforce the algebraic order would be redundant:

**Noncompliant:**
``` c
x + (y * z)
```

## Risk Assessment

Mistakes regarding precedence rules may cause an expression to be evaluated in an unintended way, which can lead to unexpected and abnormal program behavior.

| Recommendation | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| EXP00-C | Low | Probable | Yes | Yes | **P6** | **L2** |
