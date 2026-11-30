from pathlib import Path
import hashlib
import shutil

root = Path.home() / 'os-lab/lab5-module2-20261130-01'
source = root / 'source/code'
target = root / 'runtime/code'
shutil.copytree(source, target, ignore=shutil.ignore_patterns('obj', 'bin'))
proc = target / 'kern/process/proc.c'
original = proc.read_bytes()
print('production proc.c sha256:', hashlib.sha256(original).hexdigest())
proc.write_bytes(original + b'\n#include "module2-tests.inc"\n')
shutil.copyfile(root / 'module2-tests.inc', target / 'kern/process/module2-tests.inc')
init = target / 'kern/init/init.c'
text = init.read_text()
text = text.replace('    clock_init();', '    extern void module2_tests(void);\n    module2_tests();\n\n    clock_init();', 1)
init.write_text(text)
print('test copy:', target)
