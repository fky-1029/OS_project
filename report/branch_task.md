# 分支任务实验报告

**负责人：** 2413406-黄婉文

#### 任务内容

本任务需要用双重gdb的方式调试系统调用的完整流程，观察从用户态触发系统调用到返回用户态的完整过程，包括特权级切换、参数传递、内核处理等关键环节。

系统调用流程如下：用户程序调用用户库封装函数时，把系统调用号放入 a0、参数放入 a1-a5，并执行 ecall 触发从 U 态到 S 态的异常；硬件进入 trap 入口后保存现场并形成 trapframe，exception_handler 识别出 CAUSE_USER_ECALL 后将 epc 前移并调用 syscall，syscall 从 current->tf 中取出系统调用号和参数、按编号分发到对应 sys_* 函数，再调用 do_exit、do_fork、do_wait 等内核入口完成实际处理，并把返回值写回 a0；最后沿 trap 返回路径由 RESTORE_ALL 恢复通用寄存器及 sstatus、sepc 等 CSR，执行 sret 根据 sstatus 中的特权级信息返回 U 态，用户程序从 ecall 的下一条指令继续执行并取得系统调用返回值。

由于所有的系统调用接口都是对syscall函数的封装，而syscall会使用内联汇编调用ecall，从而触发中断，因此可以在调试内核时在ecall指令上打断点，让ucore运行到这个ecall指令之前停住，然后在qemu内部断点调试，跟踪qemu的ecall处理逻辑；ecall处理完之后移除掉原本的断点，让ucore停在返回用户态之前的sret指令处，找到qemu处理sret指令的代码并设置断点跟踪执行，观察控制流到用户态的返回过程。

#### 调试过程

1. 配置环境

首先在根目录执行以下命令，编译调试版的qemu：

```code
cd qemu-4.1.1
make distclean   # 清理之前的编译结果
# 重新配置，带上调试选项
./configure --target-list=riscv32-softmmu,riscv64-softmmu --enable-debug
# 重新编译
make -j$(nproc)
```

编译完成之后，可以在riscv64-softmmu目录下找到一个qemu-system-riscv64。在项目的Makefile文件中，把QEMU的地址改为该文件地址。

```code
ifndef QEMU
QEMU := $(HOME)/qemu-4.1.1/riscv64-softmmu/qemu-system-riscv64
endif
```

2. 启动gdb
   
调试过程一共要用到三个窗口：qemu模拟器、调试qemu进程、qemu中调试ucore内核（后续分别对应终端1、2、3）。包含两个gdb会话：一个使用普通的gdb命令，附加到QEMU进程本身，用于调试QEMU的源码；另一个使用riscv64-unknown-elf-gdb，通过QEMU提供的调试接口连接，用于调试运行在模拟器中的ucore内核。

（1）在终端1执行make debug，启动调试版QEMU并停在初始状态。

（2）在终端2执行`pgrep -f qemu-system-riscv64`，获取QEMU进程的PID；然后执行`sudo gdb`启动本机的gdb。在本机gdb执行`attach <PID>`附加到QEMU进程；由于QEMU 写串口或 gdbstub 套接字失败时会触发 SIGPIPE，此时 gdb 默认会停下并打印，把单步调试打断，所以要执行`handle SIGPIPE nostop noprint`指令让调试器忽略这个信号、让 QEMU 继续运行。然后执行c。

（3）终端3在项目目录下执行`make gdb`。为避免遇到Ignoring packet error，可以使用命令：`set remotetimeout unlimited`。
由于目前的makefile中用于调试的make debug和make gdb只加载了内核本身的调试信息，而不包括用户程序的调试信息，因此需要手动加载用户程序的符号。以 exit.c 为例，使用以下指令加载用户程序符号表（注意要在user_main里把KERNEL_EXECVE改为exit）：

```gdb
add-symbol-file obj/__user_exit.out
```

加载成功后，直接在用户库函数的syscall处打断点：

```gdb
break user/libs/syscall.c:18
```

3. 调试 ecall

（1）在终端3让ucore继续执行，直到停在用户态的syscall函数。由于 ecall 在 C 函数的内联汇编里，需要用单步调试`si`执行汇编指令，直到ecall的前一条指令。可以用`x/7i $pc`观察后续几条汇编指令找到ecall，直到看到以下指令：
![ecall](./images/gdb1.png)

此时可以用以下指令观察记录参数。

```gdb
i r pc
p/x $a0
p/x $a1
```
![args](./images/gdb2.png)
如图，可以看到 ecall 由 cprintf 触发， a0 = 30 表示系统调用号是 SYS_putc，a1 是待输出字符'I'。

（2）此时在终端2的 QEMU 侧 gdb 设置与 ecall 相关的断点（通过`ctrl+c`先打断执行），然后继续执行：

```gdb
break riscv_raise_exception if exception == 8   # 只有用户态ecall才打断，否则会不断触发其他异常
break riscv_cpu_do_interrupt if cs->exception_index == 8  # 重要
continue
```

（3）在终端3执行 `si` 让ucore执行ecall，终端2中qemu的gdb会停在异常处理路径上。如图，qemu触发了riscv_raise_exception异常处理，此时异常号exception=8表示用户态ecall，pc=0x800102指向用户态ecall指令。可用`p/x env->pc`查看当前pc。
![exception](./images/gdb3.png)

riscv_raise_exception会把exception_index设为8，然后返回cpu_exec；cpu_exec会调用cpu_handle_exception，从而触发riscv_cpu_do_interrupt。执行c，直到触发断点。
![interrupt](./images/gdb4.png)

用`next`继续执行 QEMU 源码。如图，QEMU 执行了 riscv_cpu_do_interrupt()，进入 S-mode 分支，并设置sstatus、scause、sepc、sbadaddr、pc等一系列参数。
![qemu syscall](./images/gdb5.png)
![qemu syscall](./images/gdb6.png)

可用以下指令查看当前状态。sepc 保存了异常返回地址，对应 ecall 指令；scause为8，表示RISCV_EXCP_U_ECALL即用户态ecall；特权级priv从用户态0提升为内核态1；mstatus包含 SPP、SUM 等状态位；sscratch 保存内核栈地址。

```gdb
p/x env->scause
p/x env->sepc
p/x env->pc
p env->priv
p/x env->mstatus
p/x env->stvec
```

riscv_cpu_do_interrupt执行完毕后，会返回到cpu_handle_exception，将exception_index设为-1并退出，然后返回cpu主执行流。

（4）QEMU 处理完异常后，控制流进入 ucore 的 __alltraps。终端3中上一条si已经执行完成，继续执行si可以看到：__alltraps首先调用SAVE_ALL保存中断帧，包括通用寄存器和sscratch、sstatus、sepc、stval、scause，然后设置栈指针并跳转到trap。
![SAVE ALL](./images/gdb7.png)

继续执行si，接着调用 trap -> trap_dispatch -> exception_handler。
![Trap](./images/gdb8.png)

此时 ucore 的 exception_handler 会识别出用户态系统调用 CAUSE_USER_ECALL，然后执行 `tf->epc += 4`，保证 sret 返回用户态后不会再次执行同一条 ecall（可以用p/x $pc查看）；最后执行syscall()，从当前 trapframe 取出调用号和参数，分发给对应内核函数，并把返回值写回 a0。
![exception_handler](./images/gdb9.png)

syscall接收tf传来的参数，分发到sys_putc执行。此时终端2触发了qemu的riscv_raise_exception，会执行 cputchar，将特权级提升为M-mode，然后调用OpenSBI的输出接口，输出字符 'I'。

4. 调试sret

（1）系统调用处理完成后，控制流会回到 __trapret。在终端3中设置断点：

```gdb
break __trapret
continue
```

此时gdb应该会停在sret之前，可以用以下指令观察参数：

```gdb
x/20i $pc
p/x $sepc
p/x $sstatus
```

此时 sepc 已经被 RESTORE_ALL 设置为 ecall 的下一条指令；sstatus.SPP 为 0，表示接下来要返回 U 态。
![RESTORE_ALL](./images/gdb11.png)

（2）在终端3继续执行到sret前一条指令，然后回到终端2，在 QEMU 侧设置 sret 相关断点：

```gdb
break helper_sret
continue
```

然后在终端3继续执行sret，终端2中qemu的gdb会停在helper_sret中。查看：

```gdb
p/x env->pc
p/x env->sepc
p env->priv
p/x env->mstatus
```

此时sepc为ecall下一条指令，priv=1即内核态。继续单步调试，可以看到 QEMU 模拟sret的过程，包括：读取 sstatus.SPP；因为 SPP = 0，目标特权级为 U；pc = sepc；SIE = SPIE；SPIE = 1；SPP = 0；返回用户态，继续执行 ecall 的下一条指令。此时一次完整的系统调用流程就走完了。
![helper_sret](./images/gdb12.png)
![DONE](./images/gdb13.png)

（3）观察结束后，删除 qemu 侧和 ucore 侧的临时断点，避免后续执行被反复打断：

```gdb
delete breakpoints
continue
```

#### 关键问题

1. 观察一下ecall指令和sret指令是如何被qemu处理的，并简单阅读一下调试中涉及到的qemu源码，解释其中的关键流程。

**答：** 用户态执行 ecall 后，QEMU 的 TCG helper 调用 riscv_raise_exception()，把 cs->exception_index 设为 8，并通过 cpu_loop_exit_restore() 跳回 cpu_exec()；随后 cpu_handle_exception() 调用 riscv_cpu_do_interrupt()，根据 medeleg 判断是否委托给 S-mode。用户 ecall 正常委托时，QEMU 设置 sstatus.SPIE/SPP/SIE、scause=8、sepc，把 pc 设为中断入口 stvec 并切换到 S-mode；然后 ucore 从 __alltraps 开始执行，经 exception_handler 把 tf->epc 加 4，再由 syscall 分发到 sys_putc。 sys_putc 内部的 cputchar 会通过 sbi_console_putchar 再执行一次 S-mode 的 ecall，由 M-mode OpenSBI 输出字符。返回时 RESTORE_ALL 恢复现场，sret 由 QEMU 的 helper_sret 模拟，读取 sstatus.SPP 和 sepc，恢复特权级、SIE/SPIE/SPP 和 PC，最终回到用户态的下一条指令。

2. 在执行ecall和sret这类汇编指令的时候，qemu进行了很关键的一步——指令翻译（TCG Translation），了解一下这个功能，思考一下另一个双重gdb调试的实验是否也涉及到了一些相关的内容。

**答：** QEMU 会由 TCG 把 guest 的基本块翻译成宿主机的 TCG 中间代码并缓存为 TranslationBlock，再由宿主机直接执行。
cpu_exec() 通过 tb_find() 查找 TB、再由 cpu_loop_exec_tb() 执行；ecall、sret 这类特权指令在翻译阶段会变成对 helper_raise_exception、helper_sret 等 helper 的调用，所以本机 gdb 看到的是 cpu_exec、tcg_cpu_exec、helper_*，而 guest gdb 看到的是 ucore 的 __alltraps、trap、syscall。在 gdb 调试页表查询的分支任务中同样涉及 QEMU 的软件地址翻译和 TLB/TB 失效，get_page_addr_code 正是 TCG 取指/翻译前把 guest 虚拟地址交给软件 MMU 的入口，TLB miss 后经 riscv_cpu_tlb_fill 进入 get_physical_address 遍历三级页表，再由 tlb_set_page 回填 TLB。

3. 记录下调试过程中的细节，以及在观察模拟器通过软件模拟硬件执行的时候了解到的知识。

**答：** 调试中发现用户符号文件必须与 QEMU 实际运行的程序一致；QEMU 侧观察到 riscv_raise_exception 只记录异常并 longjmp 回 cpu_exec，cpu_handle_exception 再调用 riscv_cpu_do_interrupt；输出经历了两次ecall，第一次从U态进入S态，委托给ucore处理异常，第二次trap 调用 sys_putc 经 cputchar 触发 SBI ecall；sret 由宿主 helper_sret 模拟。由此认识到 QEMU 用 TCG/TB 和软件 MMU 模拟硬件，宿主 gdb 看到的是模拟器实现，guest gdb 看到的才是 ucore。

4. 记录实验过程中，有哪些通过大模型解决的问题，记录下当时的情景，你的思路，以及你和大模型交互的过程。

**答：** 加载用户符号时，最初user_main加载的程序是hello.c，但加载的是exit.c的符号表，导致指令流非常奇怪，反汇编里出现 exit/fork/wait 等错位符号；模型检查发现是执行程序与符号表不匹配，修改为exit.c后恢复正常；
进入 QEMU 调试后，模型帮助区分了 qemu 的几个执行函数，指出 cpu_handle_exception、riscv_cpu_do_interrupt 的断点需要增加用户系统调用的条件，否则可能会触发大量其他中断；
查看env参数时出现问题，发现是 riscv_cpu_do_interrupt 的 env 尚未初始化，以及 scause/sepc 在 S-mode CSR 更新前可能仍是上一次中断的旧值。
