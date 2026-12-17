<!-- Source: SEI CERT C Coding Standard, https://github.com/cmu-sei/secure-coding-standards/blob/main/content/4.sei-cert-c-coding-standard/03.rules/16.posix-pos/02.pos30-c.md. CC BY 4.0, code examples MIT. Abridged. -->
# POS30-C. Use the readlink() function properly

The `readlink()` function reads where a link points to. It makes **no** effort to null-terminate its second argument, `buffer`. Instead, it just returns the number of characters it has written.

## Noncompliant Code Example

If `len` is equal to `sizeof(buf)`, the null terminator is written 1 byte past the end of `buf`:

**Noncompliant:**
``` c
char buf[1024];
ssize_t len = readlink("/usr/bin/perl", buf, sizeof(buf));
buf[len] = '\0';
```

An incorrect solution to this problem is to try to make `buf` large enough that it can always hold the result:

**Noncompliant:**
``` c
long symlink_max;
size_t bufsize;
char *buf;
ssize_t len;

errno = 0;
symlink_max = pathconf("/usr/bin/", _PC_SYMLINK_MAX);
if (symlink_max == -1) {
  if (errno != 0) {
    /* handle error condition */
  }
  bufsize = 10000;
}
else {
  bufsize = symlink_max+1;
}

buf = (char *)malloc(bufsize);
if (buf == NULL) {
  /* handle error condition */
}

len = readlink("/usr/bin/perl", buf, bufsize);
buf[len] = '\0';
```

This modification incorrectly assumes that the symbolic link cannot be longer than the value of `SYMLINK_MAX` returned by `pathconf()`. However, the value returned by `pathconf()` is out of date by the time `readlink()` is called, so the off-by-one buffer-overflow risk is still present because, between the two calls, the location of `/usr/bin/perl` can change to a file system with a larger `SYMLINK_MAX` value. Also, if `SYMLINK_MAX` is indeterminate (that is, if `pathconf()` returned `-1` without setting `errno`), the code uses an arbitrary large buffer size (10,000) that it hopes will be sufficient, but there is a small chance that `readlink()` can return exactly this size.

An additional issue is that `readlink()` can return `-1` if it fails, causing an off-by-one underflow.

## Compliant Solution

This compliant solution ensures there is no overflow by reading in only `sizeof(buf)-1` characters. It also properly checks to see if an error has occurred:

**Compliant:**
``` c
enum { BUFFERSIZE = 1024 };
char buf[BUFFERSIZE];
ssize_t len = readlink("/usr/bin/perl", buf, sizeof(buf)-1);

if (len != -1) {
  buf[len] = '\0';
}
else {
  /* handle error condition */
}
```

## Risk Assessment

Failing to properly null-terminate the result of `readlink()` can result in abnormal program termination and buffer-overflow vulnerabilities.

| Rule | Severity | Likelihood | Detectable | Repairable | Priority | Level |
| --- | --- | --- | --- | --- | --- | --- |
| POS30-C | High | Probable | Yes | Yes | **P18** | **L1** |

## CERT-CWE Mapping Notes

Key here for mapping notes

### CWE-170 and POS30-C

CWE-170 = Union( POS30-C, list) where list =



-   Non-null terminated strings fed to functions other than POSIX readlink()
