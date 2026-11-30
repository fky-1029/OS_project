from pathlib import Path
import hashlib
import re
import shutil

root = Path.home() / 'os-lab/lab5-module2-wait-20261201-03'
source = root / 'source/code'
original = (source / 'kern/process/proc.c').read_text()
print('production proc.c sha256:', hashlib.sha256((source / 'kern/process/proc.c').read_bytes()).hexdigest())
harness = (root / 'wait-tests.inc').read_text()
for case in (1, 2):
    target = root / f'case-{case}/code'
    shutil.copytree(source, target, ignore=shutil.ignore_patterns('obj', 'bin'))
    text, count = re.subn(
        r'int do_exit\(int error_code\)\s*\{\s*\(void\)error_code;\s*panic\("process exit!!\.\\n"\);\s*\}',
        'int do_exit(int error_code)\n{\n    return wait_test_exit(error_code);\n}', original)
    assert count == 1, 'module-four placeholder changed; stop instead of overwriting member code'
    registration = '        list_add(&proc_list, &(proc->list_link));\n        nr_process++;'
    assert text.count(registration) == 1
    text = text.replace(registration, '        set_links(proc); /* TEST: model module-three child registration */', 1)
    (target / 'kern/process/proc.c').write_text(
        'struct proc_struct;\nstatic int wait_test_exit(int);\nstatic void set_links(struct proc_struct *);\n'
        + text + '\n#include "wait-tests.inc"\n')
    (target / 'kern/process/wait-tests.inc').write_text(f'#define WAIT_TEST_CASE {case}\n' + harness)
    init = target / 'kern/init/init.c'
    init.write_text(init.read_text().replace('    clock_init();',
        '    extern void wait_test_boot(void);\n    wait_test_boot();\n\n    clock_init();', 1))
    print('prepared:', target)
