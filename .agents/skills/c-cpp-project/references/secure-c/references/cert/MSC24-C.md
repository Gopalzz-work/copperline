<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/08.recommendations/15.miscellaneous-msc/21.msc24-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# MSC24-C. Do not use deprecated or obsolescent functions

Do not use deprecated or obsolescent functions when more secure equivalent functions are available. Deprecated functions are defined by the C Standard. Obsolescent functions are defined by this recommendation.

## Deprecated Functions

The `gets()` function was deprecated by Technical Corrigendum 3 to C99 and eliminated from C11.  The Annex K `gets_s()` function is a recommended alternative to `gets()`.

## Obsolescent Functions

Functions in the first column of the following table are hereby defined to be *obsolescent functions*. To remediate invocations of obsolescent functions, an application might use inline coding that, in all respects, conforms to this guideline, or an alternative library that, in all respects, conforms to this guideline, or alternative *non-obsolescent functions*.

| ObsolescentFunction | RecommendedAlternative | Rationale |
| --- | --- | --- |
| `asctime()` | `asctime_s ()` | Non-reentrant |
| `atof ()` | `strtod ()` | No error detection |
| `atoi ()` | `strtol ()` | No error detection |
| `atol ()` | `strtol ()` | No error detection |
| `atoll ()` | `strtoll ()` | No error detection |
| `ctime ()` | `ctime_s ()` | Non-reentrant |
| `fopen ()` | `fopen_s ()` | No exclusive access to file |
| `freopen ()` | `freopen_s ()` | No exclusive access to file |
| `rewind ()` | `fseek ()` | No error detection |
| `setbuf ()` | `setvbuf ()` | No error detection |

The `   atof       ()   `, atoi `()`, atol `()`, and `   atoll       ()   ` functions are obsolescent because the `   strtod       ()   `, strtof `()`, strtol `()`, strtold `()`, strtoll `()`, strtoul `()`, and `   strtoull       ()   ` functions can emulate their usage and have more robust error handling capabilities. See INT05-C. Do not use input functions to convert character data if they cannot handle all possible inputs.

The `   fopen       ()   `and`   freopen       ()   ` functions are obsolescent because the `   fopen_s       ()   `and`   freopen_s       ()   ` functions can emulate their usage and improve security by protecting the file from unauthorized access by setting its file protection and opening the file with exclusive access [ISO/IEC WG14 N1173 ].

The `   setbuf       ()   ` function is obsolescent because `   setbuf       ()   ` does not return a value and can be emulated using `   setvbuf       ()   `. See ERR07-C. Prefer functions that support error checking over equivalent functions that don't.

The `   rewind       ()   ` function is obsolescent because `   rewind       ()   ` does not return a value and can be emulated using `   fseek       ()   `. See ERR07-C. Prefer functions that support error checking over equivalent functions that don't.

The `   asctime       ()   `and`   ctime       ()   ` functions are obsolescent because they use non-reentrant static buffers and can be emulated using `   asctime_s       ()   `and`   ctime_s       ()   `.

## Unchecked Obsolescent Functions

If you are using platforms that support Annex K, then functions in the first column of the following table are hereby defined to be *obsolescent functions, with functions in the second column being the recommended alternatives from Annex K.*

| ObsolescentFunction | RecommendedAlternative |
| --- | --- |
| bsearch() | bsearch_s() |
| fprintf() | fprintf_s() |
| fscanf() | fscanf_s() |
| fwprintf() | fwprintf_s() |
| fwscanf() | fwscanf_s() |
| getenv() | getenv_s() |
| gmtime() | gmtime_s() |
| localtime() | localtime_s() |
| mbsrtowcs() | mbsrtowcs_s() |
| mbstowcs() | mbstowcs_s() |
| memcpy() | memcpy_s() |
| memmove() | memmove_s() |
| printf() | printf_s() |
| qsort() | qsort_s() |
| scanf() | scanf_s() |
| snprintf() | snprintf_s() |
| sprintf() | sprintf_s() |
| sscanf() | sscanf_s() |
| strcat() | strcat_s() |
| strcpy() | strcpy_s() |
| strerror() | strerror_s() |
| strlen() | strnlen_s() |
| strncat() | strncat_s() |
| strncpy() | strncpy_s() |
| strtok() | strtok_s() |
| swprintf() | swprintf_s() |
| swscanf() | swscanf_s() |
| vfprintf() | vfprintf_s() |
| vfscanf() | vfscanf_s() |
| vfwprintf() | vfwprintf_s() |
| vfwscanf() | vfwscanf_s() |
| vprintf() | vprintf_s() |
| vscanf() | vscanf_s() |
| vsnprintf() | vsnprintf_s() |
| vsprintf() | vsprintf_s() |
| vsscanf() | vsscanf_s() |
| vswprintf() | vswprintf_s() |
| vswscanf() | vswscanf_s() |
| vwprintf() | vwprintf_s() |
| vwscanf() | vwscanf_s() |
| wcrtomb() | wcrtomb_s() |
| wcscat() | wcscat_s() |
| wcscpy() | wcscpy_s() |
| wcslen() | wcsnlen_s() |
| wcsncat() | wcsncat_s() |
| wcsncpy() | wcsncpy_s() |
| wcsrtombs() | wcsrtombs_s() |
| wcstok() | wcstok_s() |
| wcstombs() | wcstombs_s() |
| wctomb() | wctomb_s() |
| wmemcpy() | wmemcpy_s() |
| wmemmove() | wmemmove_s() |
| wprintf() | wprintf_s() |
| wscanf() | wscanf_s() |

For information on the `tmpfile()` and `tmpfile_s()` functions, see FIO21-C. Do not create temporary files in shared directories.
For information on the `memset()` and `memset_explicit()` functions, see MSC06-C. Beware of compiler optimizations.

To remediate invocations of obsolescent functions, an application might use any of the following recommended functions from ISO/IEC TR 24731-2, *Extensions to the C Library—Part II: Dynamic Allocation Functions* [ISO/IEC TR 24731-2 ]:

| `asprintf` | `aswprintf` | `fmemopen` | `fscanf` | `fwscanf` | `getdelim` | `getline` |
| --- | --- | --- | --- | --- | --- | --- |
| `getwdelim` | `getwline` | `open_memstream` | `open_wmemstream` | `strdup` | `strndup` |  |

## Noncompliant Code Example

In this noncompliant code example, the obsolescent functions `strcat()` and `strcpy()` are used:

**Noncompliant:**
``` java
#include <string.h>
#include <stdio.h>
 
enum { BUFSIZE = 32 };
void complain(const char *msg) {

  static const char prefix[] = "Error: ";
  static const char suffix[] = "\n";
  char buf[BUFSIZE];

  strcpy(buf, prefix);
  strcat(buf, msg);
  strcat(buf, suffix);
  fputs(buf, stderr);
}
```

## Compliant Solution

In this compliant solution, `strcat()` and `strcpy()` are replaced by `strcat_s()` and `strcpy_s()`:

**Compliant:**
``` c
#define __STDC_WANT_LIB_EXT1__
#include <string.h>
#include <stdio.h>
 
enum { BUFFERSIZE = 256 };

void complain(const char *msg) {
  static const char prefix[] = "Error: ";
  static const char suffix[] = "\n";
  char buf[BUFFERSIZE];

  strcpy_s(buf, BUFFERSIZE, prefix);
  strcat_s(buf, BUFFERSIZE, msg);
  strcat_s(buf, BUFFERSIZE, suffix);
  fputs(buf, stderr);
}
```

## Risk Assessment

The deprecated and obsolescent functions enumerated in this guideline are commonly associated with software vulnerabilities.

| Recommendation | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| MSC24-C | High | Probable | Yes | No | **P12** | **L1** |
