<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/08.recommendations/09.expressions-exp/16.exp19-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# EXP19-C. Use braces for the body of an if, for, or while statement

Opening and closing braces for `if`, `for`, and `while` statements should always be used even if the statement's body contains only a single statement.

If an `if`, `while`, or `for` statement is used in a macro, the macro definition should not conclude with a semicolon. (See PRE11-C. Do not conclude macro definitions with a semicolon.)

Braces improve the uniformity and readability of code. More important, when inserting an additional statement into a body containing only a single statement, it is easy to forget to add braces because the indentation gives strong (but misleading) guidance to the structure.

Braces also help ensure that macros with multiple statements are properly expanded. Such a macro should be wrapped in a `do-while` loop. (See PRE10-C. Wrap multistatement macros in a do-while loop.) However, when the `do-while` loop is not present, braces can still ensure that the macro expands as intended.

## Noncompliant Code Example

This noncompliant code example uses an `if` statement without braces to authenticate a user:

**Noncompliant:**
``` c
int login;

if (invalid_login())
  login = 0;
else
  login = 1;
```

A developer might add a debugging statement to determine when the login is valid but forget to add opening and closing braces:

**Noncompliant:**
``` c
int login;

if (invalid_login())
  login = 0;
else
  printf("Login is valid\n");  /* Debugging line added here */
  login = 1;                   /* This line always gets executed
                               /* regardless of a valid login! */
```

Because of the indentation of the code, it is difficult to tell that the code will not function as intended by the programmer, potentially leading to a security breach.

## Compliant Solution

In the compliant solution, opening and closing braces are used even when the body is a single statement:

**Compliant:**
``` c
int login;

if (invalid_login()) {
  login = 0;
} else {
  login = 1;
}
```

## Noncompliant Code Example

This noncompliant code example has an `if` statement nested in another `if` statement without braces around the `if` and `else` bodies:

**Noncompliant:**
``` c
int privileges;

if (invalid_login())
  if (allow_guests())
    privileges = GUEST;
else
  privileges = ADMINISTRATOR;
```

The indentation could lead the programmer to believe that a user is given administrator privileges only when the user's login is valid. However, the `else` statement actually attaches to the inner `if` statement:

**Noncompliant:**
``` c
int privileges;

if (invalid_login())
  if (allow_guests())
    privileges = GUEST;
  else
    privileges = ADMINISTRATOR;
```

This is a security loophole: users with invalid logins can still obtain administrator privileges.

## Compliant Solution

In the compliant solution, adding braces removes the ambiguity and ensures that privileges are correctly assigned:

**Compliant:**
``` c
int privileges;

if (invalid_login()) {
  if (allow_guests()) {
    privileges = GUEST;
  }
} else {
  privileges = ADMINISTRATOR;
}
```

## Noncompliant Code Example (empty block)

This noncompliant code example has a `while` statement with no block:

**Noncompliant:**
``` c
while (invalid_login());
```

Note that if `invalid_login()` has no side effects (such as warning the user if their login failed), this code also violates MSC12-C. Detect and remove code that has no effect or is never executed.

## Compliant Solution (empty block)

This compliant solution features an explicit empty block, which clarifies the developer's intent:

**Compliant:**
``` c
while (invalid_login()) {}
```

## Risk Assessment

| Recommendation | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| EXP19-C | Medium | Probable | Yes | Yes | **P12** | **L1** |
