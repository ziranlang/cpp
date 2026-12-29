# Assembly preprocessing

Compile `cpp.c` as C99 and include `cpp.h`. Pass target definitions as `NAME`
or `NAME=value` and supply the target's include search paths in order. For
example, a Debian x86-64 Linux driver can pass `__linux__`, `__x86_64__`,
`__LP64__`, `__ELF__`, `/usr/include/x86_64-linux-gnu` and `/usr/include` in
their respective arrays. Only `__ASSEMBLER__` is predefined. The reader
searches beside the including file first for quoted names. It never invokes a
system preprocessor. On success, free the returned buffer. On failure, the
output is null and the diagnostic identifies the file and line.

The ZX entry `ziran/cpp/assembly` exposes `preprocess(source)` for standalone
source strings. It returns active nonblank lines with LF terminators and
throws on preprocessing errors. File includes require the native file API.
Both use the same scanner, macro table and expression evaluator. For example,
`#define N 7` followed by `.byte N` emits `.byte 7` and a newline.

The supported subset covers literal includes, object macros, fixed-arity
function macros and simple token pasting, `#undef`, conditional groups,
`defined`, signed 64-bit integer expressions, `#error`, comments and line
splicing. Assembly directives, labels, register syntax and template operands
remain assembly text. This is not a full C translation unit preprocessor.
Variadics, stringification, complete C argument prescan and unsigned arithmetic
are outside this subset. Nesting is limited to 64 levels per operation,
arguments to 16, expansions to one million and file input and output to 64 MiB
each per call.

## Reuse

Ziran's BSD-3-Clause C99 frontend (`ziran-compiler` d74cd97,
`frontends/c99/preproc.c`) supplies the macro hash algorithm and the model
for operator precedence. Its token stream depends on the C parser, compiler
arena and fatal diagnostics. Assembly needs original spellings and line
boundaries, including `$` immediates, and recoverable library errors.
The SDK catalog had no assembly text processor. We also checked
[chibicc's MIT implementation](https://github.com/rui314/chibicc/blob/main/preprocess.c)
which uses compiler tokens and global state, and the
[GCC 14.2 preprocessing phases](https://gcc.gnu.org/onlinedocs/gcc-14.2.0/cpp/Initial-processing.html).
No external preprocessor source was imported.

## Native tests

```sh
out=$(mktemp -d "$TMPDIR/zcpp-XXXXXXXX")
cc -std=c99 -Wall -Wextra -Werror -pedantic cpp.c tests/driver.c -o "$out/driver"
python3 tests/check.py "$out/driver"
rm "$out/driver"
rmdir "$out"
```
