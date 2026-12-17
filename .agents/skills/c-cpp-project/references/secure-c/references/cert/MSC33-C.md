<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/03.rules/15.miscellaneous-msc/4.msc33-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# MSC33-C. Do not pass invalid data to the asctime() function

The C Standard, 7.29.3.1 [ISO/IEC 9899:2024 ], provides the following sample implementation of the `asctime()` function:

``` java
[[deprecated]] char *asctime(const struct tm *timeptr) {
  static const char wday_name[7][3] = {
    "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
  };
  static const char mon_name[12][3] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun",
    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
  };
  static char result[26];
  snprintf(
    result,
    26,
    "%.3s %.3s%3d %.2d:%.2d:%.2d %d\n",
    wday_name[timeptr->tm_wday],
    mon_name[timeptr->tm_mon],
    timeptr->tm_mday, timeptr->tm_hour,
    timeptr->tm_min, timeptr->tm_sec,
    1900 + timeptr->tm_year
  );
  return result;
}
```

This function is supposed to output a character string of 26 characters at most, including the terminating null character. If we count the length indicated by the format directives, we arrive at 25. Taking into account the terminating null character, the array size of the string appears sufficient.

However, this implementation assumes that the values of the `   struct tm  ` data are within normal ranges and does nothing to enforce the range limit. If any of the values print more characters than expected, the `snprintf()` function truncates the string. For example, if `tm_year` has the value `12345,` then 27 characters (including the terminating null character) are needed, so only the first 25 characters are stored. The string is still null-terminated, but the trailing new-line character is lost. An out-of-range `tm_wday` or `tm_mon` value also makes the sample read outside the `wday_name` or `mon_name` array. The C Standard, 7.29.3.1, paragraph 4, says that if any member of the broken-down time is outside its normal range, or if the calculated year exceeds four digits or is less than 1000, the behavior is undefined, so an implementation's `asctime()` is not required to behave like the sample for such values.

The *POSIX ® Base Specifications* [IEEE Std 1003.1:2013 ] says the following about the `asctime()` and `asctime_r()` functions:

> These functions are included only for compatibility with older implementations. They have undefined behavior if the resulting string would be too long, so the use of these functions should be discouraged. On implementations that do not detect output string length overflow, it is possible to overflow the output buffers in such a way as to cause applications to fail, or possible system security violations. Also, these functions do not support localized date and time formats. To avoid these problems, applications should use `strftime()` to generate strings from broken-down times.

The `asctime()` function appears in the list of obsolescent functions in MSC24-C. Do not use deprecated or obsolescent functions.

## Noncompliant Code Example

This noncompliant code example invokes the `asctime()` function with potentially unsanitized data:

**Noncompliant:**
``` c
#include <time.h>
 
void func(struct tm *time_tm) {
  char *time = asctime(time_tm);
  /* ... */
}
```

## Compliant Solution ( `strftime()`)

The `strftime()` function allows the programmer to specify a more rigorous format and also to specify the maximum size of the resulting time string:

**Compliant:**
``` c
#include <time.h>

enum { maxsize = 26 };
 
void func(struct tm *time) {
  char s[maxsize];
  /* Current time representation for locale */
  const char *format = "%c";

  size_t size = strftime(s, maxsize, format, time);
  if (size == 0) {
    /* Handle error */
  }
}
```

This call has the same effects as `asctime()` but also ensures that no more than `maxsize` characters are printed, preventing buffer overflow. If the result, including the terminating null character, does not fit in `maxsize` characters, `strftime()` returns 0 and the contents of `s` are indeterminate, so the return value must be checked.

## Risk Assessment

On implementations that do not detect output-string-length overflow, it is possible to overflow the output buffers.

| Rule | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| MSC33-C | High | Likely | No | No | **P9** | **L2** |
