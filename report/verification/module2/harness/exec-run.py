from pathlib import Path
import os
import subprocess

root = Path.home() / 'os-lab/lab5-module2-exec-20261130-02'
env = dict(os.environ)
env['PATH'] = str(Path.home() / 'compiler-lab/tools/riscv-elf-toolchains/bin') + ':' + env['PATH']
qemu = str(Path.home() / 'os-lab/tools/qemu-4.1.1/bin/qemu-system-riscv64')
harness = (root / 'exec-tests.inc').read_text()
failures = []
for case in range(2, 8):
    folder = root / f'case-{case}'
    code = folder / 'code'
    (code / 'kern/process/exec-tests.inc').write_text(f'#define EXEC_TEST_CASE {case}\n' + harness)
    command = ['make', '-j2', 'LDFLAGS=-m elf64lriscv -nostdlib --gc-sections --wrap=syscall']
    if case == 2:
        command += ['build-pgdir']
    elif case >= 4:
        command += ['build-execinput']
    with (folder / 'build.log').open('w') as log:
        result = subprocess.run(command, cwd=code, env=env, stdout=log, stderr=subprocess.STDOUT)
    print(f'case-{case} build exit={result.returncode}', flush=True)
    if result.returncode:
        failures.append(case)
        print((folder / 'build.log').read_text()[-3000:], flush=True)
        continue
    command = ['timeout', '15s', qemu, '-machine', 'virt', '-nographic', '-bios', 'default',
               '-device', 'loader,file=bin/ucore.img,addr=0x80200000']
    with (folder / 'run-01.log').open('w') as log:
        result = subprocess.run(command, cwd=code, stdout=log, stderr=subprocess.STDOUT)
    content = (folder / 'run-01.log').read_text()
    print(f'case-{case} QEMU exit={result.returncode}', flush=True)
    for line in content.splitlines():
        if '[exec-test]' in line or 'kernel_execve:' in line or 'panic' in line:
            print(line, flush=True)
    if result.returncode or '[exec-test]' not in content or 'panic' in content:
        failures.append(case)
print('failed cases:', failures, flush=True)
raise SystemExit(bool(failures))
