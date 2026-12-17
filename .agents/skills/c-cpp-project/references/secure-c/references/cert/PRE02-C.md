<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/08.recommendations/17.preprocessor-pre/04.pre02-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# PRE02-C. Macro replacement lists should be parenthesized

Macro replacement lists should be parenthesized to protect any lower-precedence operators from the surrounding expression. See also PRE00-C. Prefer inline or static functions to function-like macros and PRE01-C. Use parentheses within macros around parameter names.

## Noncompliant Code Example

This `CUBE()` macro definition is noncompliant because it fails to parenthesize the replacement list:

**Noncompliant:**
``` c
#define CUBE(X) (X) * (X) * (X)
int i = 3;
int a = 81 / CUBE(i);
```

As a result, the invocation

**Noncompliant:**
``` c
int a = 81 / CUBE(i);
```

expands to

**Noncompliant:**
``` c
int a = 81 / i * i * i;
```

which evaluates as

**Noncompliant:**
``` c
int a = ((81 / i) * i) * i);  /* Evaluates to 243 */
```

which is not the desired behavior.

## Compliant Solution

With its replacement list parenthesized, the `CUBE()` macro expands correctly for this type of invocation.

**Compliant:**
``` c
#define CUBE(X) ((X) * (X) * (X))
int i = 3;
int a = 81 / CUBE(i);
```

This compliant solution violates PRE00-C. Prefer inline or static functions to function-like macros. Consequently, this solution would be better implemented as an inline function.

## Noncompliant Code Example

In this noncompliant code example, `END_OF_FILE` is defined as `-1`. The macro replacement list consists of a unary negation operator followed by an integer literal 1:

**Noncompliant:**
``` c
#define END_OF_FILE -1
/* ... */
if (getchar() END_OF_FILE) {
   /* ... */
}
```

In this example, the programmer has mistakenly omitted the comparison operator from the conditional statement, which should be `   getchar() != END_OF_FILE  `. (See void MSC02-C. Avoid errors of omission.) After macro expansion, the conditional expression is incorrectly evaluated as a binary operation: `getchar()-1`. This statement is syntactically correct, even though it is certainly not what the programmer intended. Note that this example also violates DCL00-C. Const-qualify immutable objects.

Parenthesizing the `-1` in the declaration of `END_OF_FILE` ensures that the macro expansion is evaluated correctly:

``` java
#define END_OF_FILE (-1)
```

Once this modification is made, the noncompliant code example no longer compiles because the macro expansion results in the conditional expression `   getchar() (-1)  `, which is no longer syntactically valid. Note that there must be a space after `END_OF_FILE` because, otherwise, it becomes a function-like macro (and one that is incorrectly formed because −1 cannot be a formal parameter).

## Compliant Solution

In this compliant solution, the macro definition is replaced with an enumeration constant in compliance with DCL00-C. Const-qualify immutable objects. In addition, because `EOF` is a reserved macro defined in the `` header, the compliant solution must also use a different indentifier in order to comply with DCL37-C. Do not declare or define a reserved identifier.

**Compliant:**
``` c
enum { END_OF_FILE = -1 };
/* ... */
if (getchar() != END_OF_FILE) {
   /* ... */
}
```

## Exceptions

**PRE02-C-EX1:** A macro that expands to a single identifier or function call is not affected by the precedence of any operators in the surrounding expression, so its replacement list need not be parenthesized.

``` java
#define MY_PID getpid()
```

**PRE02-C-EX2:** A macro that expands to an array reference using the array-subscript operator `[]`, or an expression designating a member of a structure or union object using either the member-access `.` or `->` operators is not affected by the precedence of any operators in the surrounding expression, so its replacement list need not be parenthesized.

``` java
#define NEXT_FREE block->next_free
#define CID customer_record.account.cid
#define TOOFAR array[MAX_ARRAY_SIZE]
```

## Risk Assessment

Failing to parenthesize macro replacement lists can cause unexpected results.

| Recommendation | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| PRE02-C | Medium | Probable | Yes | Yes | **P12** | **L1** |
