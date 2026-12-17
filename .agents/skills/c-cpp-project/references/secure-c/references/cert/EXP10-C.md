<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/08.recommendations/09.expressions-exp/09.exp10-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# EXP10-C. Do not depend on the order of evaluation of subexpressions or the order in which side effects take place

The order of evaluation of subexpressions and the order in which side effects take place are frequently defined as unspecified behavior by the C Standard. Counterintuitively, unspecified behavior in behavior for which the standard provides two or more possibilities and imposes no further requirements on which is chosen in any instance. Consequently, unspecified behavior can be a portability issue because different implementations can make different choices. If dynamic scheduling is used, however, there may not be a fixed-code execution sequence over the life of a process. Operations that can be executed in different sequences may in fact be executed in a different order.

According to the C Standard, subclause 6.5 [ISO/IEC 9899:2011 ],

> Except as specified later, side effects and value computations of subexpressions are unsequenced.

Following are specific examples of situations in which the order of evaluation of subexpressions or the order in which side effects take place is unspecified:

-   The order in which the arguments to a function are evaluated (C Standard, subclause 6.5.2.2, "Function Calls")
-   The order of evaluation of the operands in an assignment statement (C Standard, subclause 6.5.16, "Assignment Operators")
-   The order in which any side effects occur among the initialization list expressions is unspecified. In particular, the evaluation order need not be the same as the order of subobject initialization (C Standard, subclause 6.7.9, "Initialization")

This recommendation is related to EXP30-C. Do not depend on the order of evaluation for side effects, but it focuses on behavior that is nonportable or potentially confusing.

## Noncompliant Code Example

The order of evaluation of the function designator, the actual arguments, and subexpressions within the actual arguments are unspecified, but there is a sequence point before the actual call. For example, in the function call

``` java
(*pf[f1()]) (f2(), f3() + f4())
```

the functions `f1()`, `f2()`, `f3()`, and `f4()` may be called in any order. All side effects have to be completed before the function pointed to by `pf[f1()]` is called.

Consequently, the result of this noncompliant code example depends on unspecified behavior:

**Noncompliant:**
``` c
#include <stdio.h>

int g;

int f(int i) {
  g = i;
  return i;
}

int main(void) {
  int x = f(1) + f(2);
  printf("g = %d\n", g);
  /* ... */
  return 0;
}
```

This code may result in `g` being assigned the value `1`, or equally likely, being assigned the value `2`.

## Compliant Solution

This compliant solution is independent of the order of evaluation of the operands and can be interpreted in only one way:

**Compliant:**
``` c
#include <stdio.h>

int g;

int f(int i) {
  g = i;
  return i;
}

int main(void) {
  int x = f(1);
  x += f(2);
  printf("g = %d\n", g);
  /* ... */
  return 0;
}
```

This code always results in `g` being assigned the value `2`.

## Exceptions

**EXP10-C-EX1:** The `&&` and `||` operators guarantee left-to-right evaluation; there is a sequence point after the evaluation of the first operand.

**EXP10-C-EX2:** The first operand of a condition expression is evaluated; there is a sequence point after its evaluation. The second operand is evaluated only if the first compares unequal to 0; the third operand is evaluated only if the first compares equal to 0.

**EXP10-C-EX3:** There is a sequence point before function calls, meaning that the function designator, the actual arguments, and subexpressions within the actual arguments are evaluated before the function is invoked.

**EXP10-C-EX4:** The left operand of a comma operator is evaluated before the right operand is evaluated. There is a sequence point in between.

Note that whereas commas serve to delimit multiple arguments in a function call, these commas are not considered comma operators. Multiple arguments of a function call may be evaluated in any order, with no sequence points between each other.

## Risk Assessment

| Recommendation | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| EXP10-C | Medium | Probable | No | Yes | **P8** | **L2** |
