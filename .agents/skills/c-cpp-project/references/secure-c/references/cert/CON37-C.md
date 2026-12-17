<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/03.rules/05.concurrency-con/09.con37-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# CON37-C. Do not call signal() in a multithreaded program

Calling the `signal()` function in a multithreaded program is undefined behavior. (See undefined behavior 135.)

## Noncompliant Code Example

This noncompliant code example invokes the `signal()` function from a multithreaded program:

**Noncompliant:**
``` c
#include <signal.h>
#include <stddef.h>
#include <threads.h>
 
volatile sig_atomic_t flag = 0;

void handler(int signum) {
  flag = 1;
}

/* Runs until user sends SIGUSR1 */
int func(void *data) {
  while (!flag) {
    /* ... */
  }
  return 0;
}

int main(void) {
  signal(SIGUSR1, handler); /* Undefined behavior */
  thrd_t tid;

  if (thrd_success != thrd_create(&tid, func, NULL)) {
    /* Handle error */
  }
  /* ... */
  return 0;
}
```

NOTE: The `SIGUSR1` signal value is not defined in the C Standard; consequently, this is not a C-compliant code example.

## Compliant Solution

This compliant solution uses an object of type `atomic_bool` to indicate when the child thread should terminate its loop:

**Compliant:**
``` c
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <threads.h>
 
atomic_bool flag = false;

int func(void *data) {
  while (!flag) {
    /* ... */
  }
  return 0;
}

int main(void) {
  thrd_t tid;

  if (thrd_success != thrd_create(&tid, func, NULL)) {
    /* Handle error */
  }
  /* ... */
  /* Set flag when done */
  flag = true;

  return 0;
}
```

## Exceptions

**CON37-C-EX1:** Implementations such as POSIX that provide defined behavior when multithreaded programs use custom signal handlers are exempt from this rule [IEEE Std 1003.1-2013 ].

## Risk Assessment

Mixing signals and threads causes undefined behavior 135.

| Rule | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| CON37-C | Low | Probable | Yes | No | **P4** | **L3** |
