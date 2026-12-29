"""Run with the compiled tests/driver.c executable as the only argument."""
from pathlib import Path
from subprocess import run
from sys import argv
from tempfile import TemporaryDirectory


def check(source, *, output=None, error=None, flags=()):
    path = root / 'main.S'
    path.write_bytes(source.encode())
    result = run([argv[1], path, *flags], capture_output=True, text=True)
    if error is not None:
        assert result.returncode == 1 and error in result.stderr, result
        assert not result.stdout, result
    else:
        assert result.returncode == 0 and not result.stderr, result
        assert result.stdout == output, result


with TemporaryDirectory() as tmp:
    root = Path(tmp)
    headers = root / 'headers'
    headers.mkdir()
    (root / 'local.h').write_text('#define WIDTH 5\n')
    (headers / 'local.h').write_text('#error wrong header\n')
    (headers / 'values.h').write_text('''#ifndef VALUES_H
#define VALUES_H
#include "values.h"
#define FLAGS_5 9
#define SELECT(x) FLAGS_ ## x
#define VALUE SELECT(5)
#endif
''')
    check('''#include "local.h"
#include <values.h>
#if defined(__ASSEMBLER__) && defined TARGET && !defined(BAD) && WIDTH == 5
mov $VALUE, %eax
#else
#error wrong target
#endif
#undef TARGET
#ifndef TARGET
.byte FLAG
#endif
''', flags=('-DTARGET', '-DFLAG=3', '-I' + str(headers)), output='mov $9, %eax\n.byte 3\n')
    check('#define N 4\\\r\n2\r\n.ascii "N /* // π😀"\n.byte N/* a\nb */+1\n',
          output='.ascii "N /* // π😀"\n.byte 42 +1\n')
    check('#if 0\n#include <missing>\n#if (\n#error skipped\n#endif\n'
          '#elif 0 && 1/0\n#error skipped\n#elif 1 ? (2+3*4 == 14) : 1/0\nret\n'
          '#elif 1/0\n#error skipped\n#endif', output='ret\n')
    check('#define A B\n#define B A\nA\n', output='A\n')
    check('#if 0\n#error disabled\n#endif\n', output='')
    check('ret\n#error unexpected width\n', error='main.S:2: #error unexpected width')
    check('#include <local.h>\n', flags=('-I' + str(headers),), error='local.h:1: #error wrong header')
    check('#include "missing"', error='include not found: missing')
    check('#include "main.S"', error='include nesting limit')
    check('#if defined(\n', error='expected name')
    check('#if 1/0\n', error='division by zero')
    check('#if 1\n#else\n#else\n', error='unexpected #else')
    check('#ifdef OPEN\n', error='unterminated conditional')
    check('/*', error='unterminated block comment')
    check('a\0b', error='NUL')
    check('ret', flags=('-D1',), error='expected macro name')
print('Assembly preprocessing checks passed')
