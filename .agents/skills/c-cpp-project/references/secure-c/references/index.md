# CERT C index

Source: SEI CERT C Coding Standard (cmu-sei/secure-coding-standards). Text CC BY 4.0, code MIT.

Use this index to find the rule ID for a hazard. Then read `cert/<ID>.md` for the noncompliant and
compliant examples. Level: L1 = priority 12-27 (fix first), L2 = 6-9, L3 = 1-4.

## Contents

- Rules by chapter (all 122 rules)
- Key recommendations (L1 and L2 only, 59 items)

## Rules


### ARR - Arrays

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| ARR30-C | Do not form or use out-of-bounds pointers or array subscripts | High | P9 | L2 |
| ARR32-C | Ensure size arguments for variable length arrays are in a valid range | High | P6 | L2 |
| ARR36-C | Do not subtract or compare two pointers that do not refer to the same array | Medium | P4 | L3 |
| ARR37-C | Do not add or subtract an integer to a pointer to a non-array object | Medium | P8 | L2 |
| ARR38-C | Guarantee that library functions do not form invalid pointers | High | P9 | L2 |
| ARR39-C | Do not add or subtract a scaled integer to a pointer | High | P6 | L2 |

### CON - Concurrency

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| CON30-C | Clean up thread-specific storage | Medium | P2 | L3 |
| CON31-C | Do not destroy a mutex while it is locked | Medium | P4 | L3 |
| CON32-C | Prevent data races when accessing bit-fields from multiple threads | Medium | P4 | L3 |
| CON33-C | Avoid race conditions when using library functions | Medium | P4 | L3 |
| CON34-C | Declare objects shared between threads with appropriate storage durations | Medium | P4 | L3 |
| CON35-C | Avoid deadlock by locking in a predefined order | Low | P2 | L3 |
| CON36-C | Wrap functions that can spuriously wake up in a loop | Low | P2 | L3 |
| CON37-C | Do not call signal() in a multithreaded program | Low | P4 | L3 |
| CON38-C | Preserve thread safety and liveness when using condition variables | Low | P2 | L3 |
| CON39-C | Do not join or detach a thread that was previously joined or detached | Low | P3 | L3 |
| CON40-C | Do not refer to an atomic variable twice in an expression | Medium | P8 | L2 |
| CON41-C | Wrap functions that can fail spuriously in a loop | Low | P2 | L3 |
| CON43-C | Do not allow data races in multithreaded code | Medium | P4 | L3 |

### DCL - Declarations and initialization

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| DCL30-C | Declare objects with appropriate storage durations | High | P6 | L2 |
| DCL31-C | Declare identifiers before using them | Low | P3 | L3 |
| DCL36-C | Do not declare an identifier with conflicting linkage classifications | Medium | P8 | L2 |
| DCL37-C | Do not declare or define a reserved identifier | Low | P2 | L3 |
| DCL38-C | Use the correct syntax when declaring a flexible array member | Low | P3 | L3 |
| DCL39-C | Avoid information leakage when passing a structure across a trust boundary | Low | P2 | L3 |
| DCL40-C | Do not create incompatible declarations of the same function or object | Low | P2 | L3 |
| DCL41-C | Do not declare variables inside a switch statement before the first case label | Medium | P6 | L2 |
| DCL42-C | Only call functions with the unsequenced or reproducible attributes if they actually have the asserted property | - | - | - |

### ENV - Environment

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| ENV30-C | Do not modify the object referenced by the return value of certain functions | Low | P2 | L3 |
| ENV31-C | Do not rely on an environment pointer following an operation that may invalidate it | Low | P4 | L3 |
| ENV32-C | All exit handlers must return normally | Medium | P12 | L1 |
| ENV33-C | Do not call system() | High | P12 | L1 |
| ENV34-C | Do not store pointers returned by certain functions | Low | P4 | L3 |

### ERR - Error handling

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| ERR30-C | Take care when reading errno | Medium | P12 | L1 |
| ERR32-C | Do not rely on indeterminate values of errno | Low | P3 | L3 |
| ERR33-C | Detect and handle standard library errors | High | P27 | L1 |
| ERR34-C | Detect errors when converting a string to a number | Medium | P6 | L2 |

### EXP - Expressions

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| EXP30-C | Do not depend on the order of evaluation for side effects | Medium | P8 | L2 |
| EXP32-C | Do not access a volatile object through a nonvolatile reference | Low | P6 | L2 |
| EXP33-C | Do not read uninitialized memory | High | P12 | L1 |
| EXP34-C | Do not dereference null pointers | High | P18 | L1 |
| EXP35-C | Do not modify objects with temporary lifetime | Low | P6 | L2 |
| EXP36-C | Do not cast pointers into more strictly aligned pointer types | Low | P2 | L3 |
| EXP37-C | Call functions with the correct number and type of arguments | Medium | P4 | L3 |
| EXP39-C | Do not access a variable through a pointer of an incompatible type | Medium | P2 | L3 |
| EXP40-C | Do not modify constant objects | Low | P2 | L3 |
| EXP42-C | Do not compare padding data | Medium | P12 | L1 |
| EXP43-C | Avoid undefined behavior when using restrict-qualified pointers | Medium | P4 | L3 |
| EXP44-C | Do not rely on side effects in operands to sizeof, \_Alignof, or \_Generic | Low | P3 | L3 |
| EXP45-C | Do not perform assignments in selection statements | Low | P6 | L2 |
| EXP46-C | Do not use a bitwise operator with a Boolean-like operand | Low | P6 | L2 |
| EXP47-C | Do not call va_arg with an argument of the incorrect type | Medium | P6 | L2 |

### FIO - Input/output

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| FIO30-C | Exclude user input from format strings | High | P18 | L1 |
| FIO32-C | Do not perform operations on devices that are only appropriate for files | Medium | P2 | L3 |
| FIO34-C | Distinguish between characters read from a file and EOF or WEOF | High | P18 | L1 |
| FIO37-C | Do not assume that fgets() or fgetws() returns a nonempty string when successful | High | P18 | L1 |
| FIO38-C | Do not copy a FILE object | Low | P4 | L3 |
| FIO39-C | Do not alternately input and output from a stream without an intervening flush or positioning call | Low | P6 | L2 |
| FIO40-C | Reset strings on fgets() or fgetws() failure | Low | P6 | L2 |
| FIO41-C | Do not call getc(), putc(), getwc(), or putwc() with a stream argument that has side effects | Low | P3 | L3 |
| FIO42-C | Close files when they are no longer needed | Medium | P2 | L3 |
| FIO44-C | Only use values for fsetpos() that are returned from fgetpos() | Medium | P2 | L3 |
| FIO45-C | Avoid TOCTOU race conditions while accessing files | High | P6 | L2 |
| FIO46-C | Do not access a closed file | Medium | P2 | L3 |
| FIO47-C | Use valid format strings | High | P6 | L2 |

### FLP - Floating point

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| FLP30-C | Do not use floating-point variables as loop counters | Low | P6 | L2 |
| FLP32-C | Prevent or detect domain and range errors in math functions | Medium | P12 | L1 |
| FLP34-C | Ensure that floating-point conversions are within range of the new type | Low | P3 | L3 |
| FLP36-C | Preserve precision when converting integral values to floating-point type | Low | P2 | L3 |
| FLP37-C | Do not use object representations to compare floating-point values | Low | P3 | L3 |
| FLP38-C | Avoid undefined behavior while using type-generic macro functions | Low | P3 | L3 |

### INT - Integers

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| INT30-C | Ensure that unsigned integer operations do not wrap | High | P9 | L2 |
| INT31-C | Ensure that integer conversions do not result in lost or misinterpreted data | High | P12 | L1 |
| INT32-C | Ensure that operations on signed integers do not result in overflow | High | P18 | L1 |
| INT33-C | Ensure that division and remainder operations do not result in divide-by-zero errors | Low | P6 | L2 |
| INT34-C | Do not shift an expression by a negative number of bits or by greater than or equal to the number of bits that exist in the operand | Low | P2 | L3 |
| INT35-C | Use correct integer precisions | Low | P1 | L3 |
| INT36-C | Converting a pointer to integer or integer to pointer | Low | P4 | L3 |

### MEM - Memory management

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| MEM30-C | Do not access freed memory | High | P9 | L2 |
| MEM31-C | Free dynamically allocated memory when no longer needed | Medium | P4 | L3 |
| MEM33-C | Allocate and copy structures containing a flexible array member dynamically | Low | P2 | L3 |
| MEM34-C | Only free memory allocated dynamically | High | P9 | L2 |
| MEM35-C | Allocate sufficient memory for an object | High | P6 | L2 |
| MEM36-C | Do not modify the alignment of objects by calling realloc() | Low | P2 | L3 |

### MSC - Miscellaneous

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| MSC30-C | Do not use the rand() function for generating pseudorandom numbers | Medium | P4 | L3 |
| MSC32-C | Properly seed pseudorandom number generators | Medium | P18 | L1 |
| MSC33-C | Do not pass invalid data to the asctime() function | High | P9 | L2 |
| MSC37-C | Ensure that control never reaches the end of a non-void function | High | P6 | L2 |
| MSC38-C | Do not treat a predefined identifier as an object if it might only be implemented as a macro | Low | P2 | L3 |
| MSC39-C | Do not call va_arg() on a va_list that has an indeterminate value | Low | P2 | L3 |
| MSC40-C | Do not violate constraints | Low | P1 | L3 |
| MSC41-C | Never hard code sensitive information | High | P6 | L2 |

### POS - POSIX

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| POS30-C | Use the readlink() function properly | High | P18 | L1 |
| POS34-C | Do not call putenv() with a pointer to an automatic variable as the argument | High | P6 | L2 |
| POS35-C | Avoid race conditions while checking for the existence of a symbolic link | High | P9 | L2 |
| POS36-C | Observe correct revocation order while relinquishing privileges | High | P18 | L1 |
| POS37-C | Ensure that privilege relinquishment is successful | High | P18 | L1 |
| POS38-C | Beware of race conditions when using fork and file descriptors | Medium | P2 | L3 |
| POS39-C | Use the correct byte ordering when transferring data between systems | Medium | P12 | L1 |
| POS44-C | Do not use signals to terminate threads | Low | P2 | L3 |
| POS47-C | Do not use threads that can be canceled asynchronously | Medium | P4 | L3 |
| POS48-C | Do not unlock or destroy another POSIX thread's mutex | Medium | P4 | L3 |
| POS49-C | When data must be accessed by multiple threads, provide a mutex and guarantee no adjacent data is also accessed | Medium | P4 | L3 |
| POS50-C | Declare objects shared between POSIX threads with appropriate storage durations | Medium | P4 | L3 |
| POS51-C | Avoid deadlock with POSIX threads by locking in predefined order | Low | P2 | L3 |
| POS52-C | Do not perform operations that can block while holding a POSIX lock | Low | P2 | L3 |
| POS53-C | Do not use more than one mutex for concurrent waiting operations on a condition variable | Medium | P8 | L2 |
| POS54-C | Detect and handle POSIX library errors | High | P27 | L1 |

### PRE - Preprocessor

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| PRE30-C | Do not create a universal character name through concatenation | Low | P2 | L3 |
| PRE31-C | Avoid side effects in arguments to unsafe macros | Low | P2 | L3 |
| PRE32-C | Do not use preprocessor directives in invocations of function-like macros | Low | P3 | L3 |

### SIG - Signals

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| SIG30-C | Call only asynchronous-safe functions within signal handlers | High | P18 | L1 |
| SIG31-C | Do not access shared objects in signal handlers | High | P18 | L1 |
| SIG34-C | Do not call signal() from within interruptible signal handlers | Low | P2 | L3 |
| SIG35-C | Do not return from a computational exception signal handler | Low | P1 | L3 |

### STR - Characters and strings

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| STR30-C | Do not attempt to modify string literals | Low | P6 | L2 |
| STR31-C | Guarantee that storage for strings has sufficient space for character data and the null terminator | High | P9 | L2 |
| STR32-C | Do not pass a non-null-terminated character sequence to a library function that expects a string | High | P12 | L1 |
| STR34-C | Cast characters to unsigned char before converting to larger integer sizes | Medium | P8 | L2 |
| STR37-C | Arguments to character-handling functions must be representable as an unsigned char | Low | P3 | L3 |
| STR38-C | Do not confuse narrow and wide character strings and functions | High | P18 | L1 |

### WIN - Microsoft Windows

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| WIN30-C | Properly pair allocation and deallocation functions | Low | P2 | L3 |

## Key recommendations


### API - Application programming interfaces

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| API01-C | Avoid laying out strings in memory directly before sensitive data | High | P18 | L1 |
| API02-C | Functions that read or write to or from an array should take an argument to specify the source or target size | High | P18 | L1 |
| API05-C | Use conformant array parameters | High | P12 | L1 |

### ARR - Arrays

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| ARR00-C | Understand how arrays work | High | P6 | L2 |
| ARR01-C | Do not apply the sizeof operator to a pointer when taking the size of an array | High | P12 | L1 |
| ARR02-C | Explicitly specify array bounds, even if implicitly defined by an initializer | Medium | P6 | L2 |

### CON - Concurrency

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| CON07-C | Ensure that compound operations on shared variables are atomic | Medium | P8 | L2 |

### DCL - Declarations and initialization

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| DCL10-C | Maintain the contract between the writer and caller of variadic functions | High | P6 | L2 |
| DCL11-C | Understand the type issues associated with variadic functions | High | P12 | L1 |
| DCL20-C | Explicitly specify void when a function accepts no arguments | Medium | P12 | L1 |
| DCL23-C | Guarantee that mutually visible identifiers are unique | Medium | P6 | L2 |

### ENV - Environment

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| ENV01-C | Do not make assumptions about the size of an environment variable | High | P9 | L2 |
| ENV03-C | Sanitize the environment when invoking external programs | High | P9 | L2 |

### ERR - Error handling

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| ERR01-C | Use ferror() rather than errno to check for FILE stream errors | Low | P6 | L2 |
| ERR05-C | Application-independent code should provide error detection without dictating error handling | Medium | P8 | L2 |
| ERR07-C | Prefer functions that support error checking over equivalent functions that don't | Medium | P12 | L1 |

### EXP - Expressions

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| EXP00-C | Use parentheses for precedence of operation | Low | P6 | L2 |
| EXP08-C | Ensure pointer arithmetic is used correctly | High | P6 | L2 |
| EXP09-C | Use sizeof to determine the size of a type or variable | High | P6 | L2 |
| EXP10-C | Do not depend on the order of evaluation of subexpressions or the order in which side effects take place | Medium | P8 | L2 |
| EXP15-C | Do not place a semicolon on the same line as an if, for, or while statement | High | P27 | L1 |
| EXP16-C | Do not compare function pointers to constant values | Low | P6 | L2 |
| EXP19-C | Use braces for the body of an if, for, or while statement | Medium | P12 | L1 |
| EXP20-C | Perform explicit tests to determine success, true and false, and equality | Medium | P12 | L1 |

### FIO - Input/output

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| FIO01-C | Be careful using functions that use file names for identification | Medium | P12 | L1 |
| FIO17-C | Do not rely on an ending null character when using fread() | Low | P6 | L2 |
| FIO20-C | Avoid unintentional truncation when using fgets() or fgetws() | Medium | P12 | L1 |

### INT - Integers

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| INT01-C | Use size_t for all integer values representing the size of an object | Medium | P8 | L2 |
| INT04-C | Enforce limits on integer values originating from tainted sources | High | P12 | L1 |
| INT05-C | Do not use input functions to convert character data if they cannot handle all possible inputs | Medium | P8 | L2 |
| INT07-C | Use only explicitly signed or unsigned char type for numeric values | Medium | P12 | L1 |
| INT13-C | Use bitwise operators only on unsigned operands | High | P6 | L2 |
| INT15-C | Use intmax_t or uintmax_t for formatted IO on programmer-defined integer types | High | P6 | L2 |
| INT18-C | Evaluate integer expressions in a larger size before comparing or assigning to that size | High | P18 | L1 |

### MEM - Memory management

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| MEM00-C | Allocate and free memory in the same module, at the same level of abstraction | High | P12 | L1 |
| MEM01-C | Store a new value in pointers immediately after free() | High | P9 | L2 |
| MEM04-C | Beware of zero-length allocations | Low | P6 | L2 |
| MEM05-C | Avoid large stack allocations | Medium | P6 | L2 |
| MEM07-C | Ensure that the arguments to calloc(), when multiplied, do not wrap | High | P6 | L2 |

### MSC - Miscellaneous

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| MSC06-C | Beware of compiler optimizations | Medium | P12 | L1 |
| MSC15-C | Do not depend on undefined behavior | High | P9 | L2 |
| MSC17-C | Finish every set of statements associated with a case label with a break statement | Medium | P18 | L1 |
| MSC20-C | Do not use a switch statement to transfer control into a complex block | Medium | P8 | L2 |
| MSC24-C | Do not use deprecated or obsolescent functions | High | P12 | L1 |

### POS - POSIX

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| POS01-C | Check for the existence of links when dealing with files | Medium | P6 | L2 |
| POS02-C | Follow the principle of least privilege | High | P9 | L2 |

### PRE - Preprocessor

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| PRE01-C | Use parentheses within macros around parameter names | Medium | P12 | L1 |
| PRE02-C | Macro replacement lists should be parenthesized | Medium | P12 | L1 |
| PRE09-C | Do not replace secure functions with deprecated or obsolescent functions | High | P18 | L1 |
| PRE10-C | Wrap multistatement macros in a do-while loop | Medium | P12 | L1 |
| PRE11-C | Do not conclude macro definitions with a semicolon | Medium | P8 | L2 |

### SIG - Signals

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| SIG00-C | Mask signals handled by noninterruptible signal handlers | High | P9 | L2 |
| SIG02-C | Avoid using signals to implement normal functionality | High | P6 | L2 |

### STR - Characters and strings

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| STR02-C | Sanitize data passed to complex subsystems | High | P9 | L2 |
| STR06-C | Do not assume that strtok() leaves the parse string unchanged | Medium | P6 | L2 |
| STR11-C | Do not specify the bound of a character array initialized with a string literal | Low | P6 | L2 |

### WIN - Microsoft Windows

| ID | Title | Severity | Priority | Level |
| --- | --- | --- | --- | --- |
| WIN00-C | Be specific when dynamically loading libraries | High | P6 | L2 |
| WIN01-C | Do not forcibly terminate execution | High | P18 | L1 |
| WIN02-C | Restrict privileges when spawning child processes | High | P18 | L1 |
