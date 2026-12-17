<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/08.recommendations/09.expressions-exp/15.exp16-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# EXP16-C. Do not compare function pointers to constant values

Comparing a function pointer to a value that is not a null function pointer of the same type will be diagnosed because it typically indicates programmer error and can result in unexpected behavior. Implicit comparisons will be diagnosed, as well.

## Noncompliant Code Example

In this noncompliant code example, the addresses of the POSIX functions `getuid` and `geteuid` are compared for equality to 0. Because no function address shall be null, the first subexpression will always evaluate to false (0), and the second subexpression always to true (nonzero). Consequently, the entire expression will always evaluate to true, leading to a potential security vulnerability.

**Noncompliant:**
``` c
/* First the options that are allowed only for root */
if (getuid == 0 || geteuid != 0) {
  /* ... */
}
```

## Noncompliant Code Example

In this noncompliant code example, the function pointers `getuid` and `geteuid` are compared to 0. This example is from an actual vulnerability ( VU#837857) discovered in some versions of the X Window System server. The vulnerability exists because the programmer neglected to provide the open and close parentheses following the `geteuid()` function identifier. As a result, the `geteuid` token returns the address of the function, which is never equal to 0. Consequently, the `or` condition of this `if` statement is always true, and access is provided to the protected block for all users. Many compilers issue a warning noting such pointless expressions. Therefore, this coding error is normally detected by adherence to MSC00-C. Compile cleanly at high warning levels.

**Noncompliant:**
``` c
/* First the options that are allowed only for root */
if (getuid() == 0 || geteuid != 0) {
  /* ... */
}
```

## Compliant Solution

The solution is to provide the open and close parentheses following the `geteuid` token so that the function is properly invoked:

**Compliant:**
``` c
/* First the options that are allowed only for root */
if (getuid() == 0 || geteuid() != 0) {
  /* ... */
}
```

## Compliant Solution

A function pointer can be compared to a null function pointer of the same type:

**Compliant:**
``` c
/* First the options that are allowed only for root */
if (getuid == (uid_t(*)(void))0 || geteuid != (uid_t(*)(void))0) {
  /* ... */
}
```

This code should not be diagnosed by an analyzer.

## Noncompliant Code Example

In this noncompliant code example, the function pointer `do_xyz` is implicitly compared unequal to 0:

**Noncompliant:**
``` c
int do_xyz(void);
 
int f(void) {
/* ... */
  if (do_xyz) {
    return -1; /* Indicate failure */
  }
/* ... */
  return 0;
}
```

## Compliant Solution

In this compliant solution, the function `do_xyz()` is invoked and the return value is compared to 0:

**Compliant:**
``` c
int do_xyz(void);

int f(void) {
/* ... */
  if (do_xyz()) {
    return -1; /* Indicate failure */
  }
/* ... */
  return 0;
}
```

## Risk Assessment

Errors of omission can result in unintended program flow.

| Recommendation | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| EXP16-C | Low | Likely | Yes | No | **P6** | **L2** |
