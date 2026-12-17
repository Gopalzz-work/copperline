<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/08.recommendations/13.memory-management-mem/03.mem01-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# MEM01-C. Store a new value in pointers immediately after free()

Dangling pointers can lead to exploitable double-free and access-freed-memory vulnerabilities. A simple yet effective way to eliminate dangling pointers and avoid many memory-related vulnerabilities is to set pointers to `NULL` after they are freed or to set them to another valid object.

## Noncompliant Code Example

In this noncompliant code example, the type of a message is used to determine how to process the message itself. It is assumed that `message_type` is an integer and `message` is a pointer to an array of characters that were allocated dynamically. If `message_type` equals `value_1`, the message is processed accordingly. A similar operation occurs when `message_type` equals `value_2`. However, if `   message_type == value_1  ` evaluates to true and `   message_type == value_2  ` also evaluates to true, then `message` is freed twice, resulting in a double-free vulnerability.

**Noncompliant:**
``` c
char *message;
int message_type;

/* Initialize message and message_type */

if (message_type == value_1) {
  /* Process message type 1 */
  free(message);
}
/* ...*/
if (message_type == value_2) {
   /* Process message type 2 */
  free(message);
}
```

## Compliant Solution

Calling `free()` on a null pointer results in no action being taken by `free()`. Setting `message` to `NULL` after it is freed eliminates the possibility that the `message` pointer can be used to free the same memory more than once.

**Compliant:**
``` c
char *message;
int message_type;

/* Initialize message and message_type */

if (message_type == value_1) {
  /* Process message type 1 */
  free(message);
  message = NULL;
}
/* ... */
if (message_type == value_2) {
  /* Process message type 2 */
  free(message);
  message = NULL;
}
```

## Exceptions

**MEM01-C-EX1:** If a nonstatic variable goes out of scope immediately following the `free()`, it is not necessary to clear its value because it is no longer accessible.

**Compliant:**
``` c
void foo(void) {
  char *str;
  /* ... */
  free(str);
  return;
}
```

## Risk Assessment

Setting pointers to `NULL` or to another valid value after memory is freed is a simple and easily implemented solution for reducing dangling pointers. Dangling pointers can result in freeing memory multiple times or in writing to memory that has already been freed. Both of these problems can lead to an attacker executing arbitrary code with the permissions of the vulnerable process.

| Recommendation | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| MEM01-C | High | Unlikely | Yes | Yes | **P9** | **L2** |
