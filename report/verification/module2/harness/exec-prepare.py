from pathlib import Path
import hashlib
import re
import shutil
import struct

root = Path.home() / 'os-lab/lab5-module2-exec-20261130-02'
source = root / 'source/code'
harness = (root / 'exec-tests.inc').read_text()
original = (source / 'kern/process/proc.c').read_bytes()
print('production proc.c sha256:', hashlib.sha256(original).hexdigest())
elf = bytearray(512)
struct.pack_into('<16sHHIQQQIHHHHHH', elf, 0,
                 b'\x7fELF\x02\x01\x01' + bytes(9), 2, 243, 1,
                 0x900020, 64, 0, 0, 64, 56, 1, 0, 0, 0)
struct.pack_into('<IIQQQQQQ', elf, 64, 1, 5, 256, 0x900020, 0, 12, 64, 1)
struct.pack_into('<III', elf, 256, 0x01200513, 0x73, 0x6f)
data = ','.join(str(x) for x in elf)
user = r'''
#include <defs.h>
#include <unistd.h>
#include "exec-case.h"
static const unsigned char target[512] = {TARGET_BYTES};
static unsigned char input[4 * 4096] __attribute__((aligned(4096)));
static long invoke(long num, long x1, long x2, long x3, long x4)
{
    register long a0 asm("a0") = num;
    register long a1 asm("a1") = x1;
    register long a2 asm("a2") = x2;
    register long a3 asm("a3") = x3;
    register long a4 asm("a4") = x4;
    asm volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a3), "r"(a4) : "memory");
    return a0;
}
int main(void)
{
    unsigned char *name = input + 4096 - 3, *binary = input + 8192 - 9;
    const char *n = "replace-old";
    for (int i = 0; i < 11; i++) name[i] = n[i];
    for (int i = 0; i < 512; i++) binary[i] = target[i];
#if EXEC_TEST_CASE == 5
    binary = NULL;
#endif
    long result = invoke(SYS_exec, (long)name, 11, (long)binary,
                         EXEC_TEST_CASE == 6 ? 64 : 512);
    invoke(SYS_getpid, result, 0, 0, 0);
    for (;;) {}
}
'''.replace('TARGET_BYTES', data)

for case in range(1, 8):
    target = root / f'case-{case}/code'
    shutil.copytree(source, target, ignore=shutil.ignore_patterns('obj', 'bin'))
    proc = original.decode('utf-8')
    pattern = r'int do_exit\(int error_code\)\s*\{\s*\(void\)error_code;\s*panic\("process exit!!\.\\n"\);\s*\}'
    proc, count = re.subn(pattern,
        'int do_exit(int error_code)\n{\n    return exec_test_exit(error_code);\n}', proc)
    assert count == 1, 'unexpected module-four placeholder; stop instead of overwriting it'
    (target / 'kern/process/proc.c').write_text(
        'static int exec_test_exit(int error_code);\n' + proc + '\n#include "exec-tests.inc"\n')
    (target / 'kern/process/exec-tests.inc').write_text(f'#define EXEC_TEST_CASE {case}\n' + harness)
    (target / 'user/execinput.c').write_text(user)
    (target / 'user/exec-case.h').write_text(f'#define EXEC_TEST_CASE {case}\n')
    init = target / 'kern/init/init.c'
    text = init.read_text().replace('    clock_init();',
        '    extern void exec_test_boot(void);\n    exec_test_boot();\n\n    clock_init();', 1)
    init.write_text(text)
    print('prepared', target)
