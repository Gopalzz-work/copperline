<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/08.recommendations/15.miscellaneous-msc/17.msc20-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# MSC20-C. Do not use a switch statement to transfer control into a complex block

A `switch` statement can be mixed with a block of code by starting the block in one case label, then having another case label within the block. The block can be pictured as spanning more than one case statement.

Subclause 6.8.4.2, paragraph 2, of the C Standard [ISO/IEC 9899:2011 ] says,

> If a switch statement has an associated case or default label within the scope of an identifier with a variably modified type, the entire switch statement shall be within the scope of that identifier. 154

Footnote 154 says:

> That is, the declaration either precedes the switch statement, or it follows the last case or default label associated with the switch that is in the block containing the declaration.

Note that the standard does not disallow jumping via `goto` or `switch` into loops that do not involve variably modified type identifiers. Consequently, loops and other blocks can be freely intermixed with `switch` statements. Unfortunately, such intermixing creates code that is, at best, confusing and unclear in what it does, which can cause undesirable behavior.

The examples here fall under the exception **MSC17-C-EX2** in MSC17-C. Finish every set of statements associated with a case label with a break statement.

## Noncompliant Code Example

This example shows the use of the `switch` statement to jump into a `for` loop:

**Noncompliant:**
``` c
int f(int i) {
  int j=0;
  switch (i) {
    case 1:
      for(j=0;j<10;j++) {
      /* No break; process case 2 as well */
    case 2: /* switch jumps inside the for block */
        j++;
      /* No break; process case 3 as well */
    case 3:
        j++;
      }
      break;
  default:
    /* Default action */
    break;
  }
  return j;
}
```

### Implementation Details

When `   i = 1  `, the entire `for` loop is executed. When `   i = 2  `, two increments to `j` are made before the loop starts. When `   i = 3  `, one increment to `j` is made before the loop starts. The default case is no loop. Consequently, the function has the following behavior:

|                  |                     |
|------------------|---------------------|
| `i` | `f(i)` |
| 1                | 12                  |
| 2                | 12                  |
| 3                | 11                  |
| Other values     | 0                   |

## Compliant Solution

The compliant solution separates the `switch` and `for` blocks:

**Compliant:**
``` c
int f(int i) {
  int j=0;
  switch (i) {
    case 1:
      /* No break; process case 2 as well */
    case 2:
      j++;
      /* No break; process case 3 as well */
    case 3:
      j++;
      break;
    default:
      /* Default action */
      return j;
  }
  for(j++;j<10;j++) {
    j+=2;
  }
  return j;
}
```

## Noncompliant Code Example (Duff's Device)

Duff's device is a curious optimization applied to code intended to perform a serial copy. That is, it copies a series of bytes into one memory output in turn. A simple code to do this would be as follows:

``` java
size_t count; /* Must be nonzero */
char *to;     /* Output destination */
char *from;   /* Points to count bytes to copy */

do {
  *to = *from++;     /*
                      * Note that the "to" pointer
                      * is NOT incremented.
                      */
} while (--count > 0);
```

However, this code might be unacceptably slow because the `while` condition is performed `count` times. The classic code for Duff's device unrolls this loop to minimize the number of comparisons performed:

**Noncompliant:**
``` c
int n = (count + 7) / 8;
switch (count % 8) {
  case 0: do { *to = *from++;
  case 7:      *to = *from++;
  case 6:      *to = *from++;
  case 5:      *to = *from++;
  case 4:      *to = *from++;
  case 3:      *to = *from++;
  case 2:      *to = *from++;
  case 1:      *to = *from++;
          } while (--n > 0);
}
```

In this code, the first iteration of the loop is subject to the `switch` statement, so it performs `   count % 8  ` assignments. Each subsequent iteration of the loop performs 8 assignments. (Being outside the loop, the `switch` statement is ignored.) Consequently, this code performs `count` assignments, but only `n` comparisons, so it is usually faster.

The code is widely considered to be valid C and C++ and is supported by all compliant compilers. When describing Duff's device, the creator [Duff 1988 ] noted,

> Many people... have said that the worst feature of C is that switches don't break automatically before each case label. This code forms some sort of argument in that debate, but I'm not sure whether it's for or against.

## Compliant Solution (Duff's Device)

This is an alternative implementation of Duff's device, which separates the `switch` statement and loop:

**Compliant:**
``` c
int n = (count + 7) / 8;
switch (count % 8) {
  case 0: *to = *from++; /* Fall through */
  case 7: *to = *from++; /* Fall through */
  case 6: *to = *from++; /* Fall through */
  case 5: *to = *from++; /* Fall through */
  case 4: *to = *from++; /* Fall through */
  case 3: *to = *from++; /* Fall through */
  case 2: *to = *from++; /* Fall through */
  case 1: *to = *from++; /* Fall through */
}
while (--n > 0) {
  *to = *from++;
  *to = *from++;
  *to = *from++;
  *to = *from++;
  *to = *from++;
  *to = *from++;
  *to = *from++;
  *to = *from++;
}
```

## Risk Assessment

| Recommendation | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| MSC20-C | Medium | Probable | Yes | No | **P8** | **L2** |
