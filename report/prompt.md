# AI提示词

## 功能模块一

**负责人：** 2413406-黄婉文

````markdown

[PROMPT]
**任务**：修改 kern/trap/trap.c、kern/syscall/syscall.c，实现用户态系统调用功能模块。需要实现或补全以下函数：

void exception_handler(struct trapframe *tf);
void syscall(void);
static int sys_exit(uint64_t arg[]);
static int sys_fork(uint64_t arg[]);
static int sys_wait(uint64_t arg[]);
static int sys_exec(uint64_t arg[]);
static int sys_yield(uint64_t arg[]);
static int sys_kill(uint64_t arg[]);
static int sys_getpid(uint64_t arg[]);
static int sys_putc(uint64_t arg[]);
static int sys_pgdir(uint64_t arg[]);

该模块负责把用户态通过 ecall 发起的请求接入内核，再把内核处理结果写回用户态寄存器。分工如下：

- exception_handler 识别 CAUSE_USER_ECALL 用户态系统调用异常，转交 syscall，并把 epc 前移，避免返回后重复执行同一条 ecall。
- syscall 从当前进程 trapframe 取出系统调用号和参数，按统一编号分发到各 sys_* 函数，并把返回值写回用户可见返回寄存器。
- 各 sys_* 函数把统一编号的系统调用请求转换成具体内核语义，调用 do_exit、do_fork、do_wait、do_execve、do_yield、do_kill 等进程管理层入口。
- RESTORE_ALL 宏负责异常返回时恢复完整上下文，并根据 sstatus 中保存的返回特权级信息正确执行 sret，使用户态与内核态异常返回都能走同一条恢复路径。

完成后，用户程序应能通过用户库封装发起系统调用，内核能正确接收、分发、处理并返回；ecall 进入内核后不会因 epc 未前移而反复触发；返回用户态前寄存器、sepc、sstatus 均被正确恢复。

**操作要求**：必须在项目中修改实际文件，而不是仅展示代码。保留现有代码，只在需要实现或补全的位置修改；不要删除既有逻辑，不要引入与当前实验无关的功能。需要完整实现函数主体、必要的静态辅助函数、系统调用分发表、模块内部静态变量等。

**输出要求**：直接进行文件操作。使用下面 [RELY]、[GUARANTEE]、[SPECIFICATION] 中的信息；以工程真实代码为准，不要凭记忆臆造宏名、结构体字段、系统调用号或函数签名。实现应能通过编译，并满足本实验对用户态系统调用进入、分发、处理、返回的行为要求。

[RELY]
关键宏与常量：CAUSE_USER_ECALL；SYS_exit、SYS_fork、SYS_wait、SYS_exec、SYS_yield、SYS_kill、SYS_getpid、SYS_putc、SYS_pgdir；E_INVAL、E_NO_MEM、E_UNIMP 等错误码；PTE_U、PTE_R/W/X/V 等页表权限位；SSTATUS_SPP、SSTATUS_SPIE、SSTATUS_SIE。以上以工程 error.h、unistd.h、trap.h、riscv.h 为准。

关键数据结构：struct trapframe，包含通用寄存器（如 gpr.a0~a5、gpr.sp、gpr.ra 等）以及 status、sepc、badaddr、cause 等 CSR 子集，字段名以工程为准；struct pushregs；struct proc_struct，包含 tf、mm、pid、state 等字段；struct mm_struct；全局变量 current。

可调用已有函数/符号：do_exit(int error_code)；do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf)；do_wait(int pid, int *code_store)；do_execve(const char *name, size_t len, unsigned char *binary, size_t size)；do_yield(void)；do_kill(int pid)；user_mem_check(struct mm_struct *mm, uintptr_t addr, size_t len, bool write)；cputchar(int c)；print_trapframe(struct trapframe *tf)；print_pgdir(void) 或工程中页表打印接口；current、current->tf、current->mm、current->pid。

[GUARANTEE]
必须实现或修改的接口：

void exception_handler(struct trapframe *tf);
void syscall(void);
static int sys_exit(uint64_t arg[]);
static int sys_fork(uint64_t arg[]);
static int sys_wait(uint64_t arg[]);
static int sys_exec(uint64_t arg[]);
static int sys_yield(uint64_t arg[]);
static int sys_kill(uint64_t arg[]);
static int sys_getpid(uint64_t arg[]);
static int sys_putc(uint64_t arg[]);
static int sys_pgdir(uint64_t arg[]);

可根据需要添加：
- 系统调用分发表或分发辅助函数，建议设为 static。
- 用户参数检查辅助函数，建议设为 static。
- 模块内部使用的宏定义。
- 模块内部静态变量。

**模块对外接口要求**：
- 用户态需要看到语义清晰的库函数接口，如 exit、fork、wait、waitpid、exec、yield、kill、getpid、cprintf 以及页表查看相关接口。
- 内核态需要提供统一系统调用入口 exception_handler 和 syscall，并保证每个系统调用返回时把结果正确放入用户可见返回寄存器。
- 对外表现上，用户程序应像在普通操作系统中一样使用系统调用，而不需要关心异常入口、寄存器传参和 trap 返回细节。

[SPECIFICATION]

exception_handler
- 入参 tf 有效，current 有效。
- 若异常为 CAUSE_USER_ECALL，调用 syscall()，并将 tf 中 epc 前移，通常加 4。
- 其他异常按工程原有逻辑处理，不得误把内核异常当作用户系统调用。
- 不得在此函数中直接实现具体系统调用语义。

syscall
- 由 exception_handler 在用户态 ecall 分支调用。
- 从 current->tf 取系统调用号和参数，按编号分发到对应 sys_* 函数。
- 将返回值写回用户可见返回寄存器，通常为 a0。
- 非法或未实现编号返回明确错误码，不得越界访问分发表。

sys_exit
- 调用 do_exit((int)arg[0])。
- 不得直接修改进程状态或释放资源。

sys_fork
- 以工程约定的 clone_flags 和 current->tf 调用 do_fork。
- 返回 do_fork 的返回值；失败返回负错误码。
- 不得自行复制页表或进程结构。

sys_wait
- arg[0] 为 pid，arg[1] 为用户退出码存放地址。
- 若 arg[1] 非 0，先做 user_mem_check 确认可写。
- 调用 do_wait((int)arg[0], (int *)arg[1])。
- 用户地址非法时返回 -E_INVAL。

sys_exec
- 参数顺序以工程和用户库封装为准，通常包括程序名、名字长度、二进制地址、二进制大小。
- 对程序名、二进制等用户指针做 user_mem_check 读权限检查。
- 调用 do_execve(name, len, binary, size)。
- 用户指针非法时返回 -E_INVAL；不得在此函数中直接解析 ELF 或替换页表。

sys_yield
- 调用 do_yield() 并返回结果。
- 不得直接修改 need_resched 或调用调度器内部函数。

sys_kill
- 调用 do_kill((int)arg[0]) 并返回结果。
- 不得直接修改目标进程状态位。

sys_getpid
- 返回 current->pid。
- 按工程约定处理内核线程 PID 语义。

sys_putc
- 调用 cputchar((int)arg[0])，返回 0 或工程约定值。
- 不得直接操作串口或 SBI 细节。

sys_pgdir
- 调用工程中的页表打印接口，如 print_pgdir()，返回 0 或工程约定值。
- 优先复用工程已有接口，不重复实现页表遍历打印。

**注意事项**：
- 系统调用编号和参数位置必须与用户态封装一致。通常 a0 保存系统调用号，a1 到 a5 保存参数，返回值写回 a0；具体以 libs/unistd.h 和 user/libs/syscall.c 为准。
- exception_handler 识别到 CAUSE_USER_ECALL 后必须把 epc 前移，通常加 4，否则返回用户态后会重复执行同一条 ecall。
- syscall 分发表必须边界正确，未实现或非法编号不能被当作有效请求处理；分发前要保证 current 和 current->tf 有效。
- 涉及用户指针的参数（如 exec 的程序名/二进制、wait 的退出码存放地址等）不能直接信任，必须结合 user_mem_check 和当前进程地址空间做合法性判断。
- 会改变进程状态、进程树关系或页表内容的处理，都要和当前进程的 trapframe、mm_struct、proc_struct 保持同步，避免返回值已写回但进程上下文未切换好。

````

<a id="module2-prompts"></a>

## 功能模块二

**负责人：** 2413671-吕旭婧

下面按发送顺序保留四条实际用户提示词，不合并为一条“最终提示词”。前三条原消息中的排版反斜杠和转义字符也保留；独立文本与来源哈希见 [提示词索引](verification/module2/prompts/index.json)。

<a id="module2-stage1"></a>

### 第 1 阶段：只读检查

[原文文件](verification/module2/prompts/01-inspection.txt)

````text
[PROMPT：任务与范围]\
\
我负责 uCore Lab5 模块二：创建、加载第一个用户进程。请先只读检查工程，明确待修改位置、依赖和验证路线。\
\
仓库：https\://github.com/fky-1029/OS_project.git\
指导书：D:\lvxujing\Download\CodexHomework\操作系统\lab5\lab5.txt\
\
先核对远端 lab5 的实际提交。讨论窗口看到的是 cca2559；以本轮查询为准。建议一个独立的 Lab5 开发目录，不切换或覆盖 Lab1–Lab4 工作区。本轮不修改文件、不提交、不推送。\
\
[RELY：检查依据]\
\
模块二涉及 proc.c 中的 init_main、alloc_proc、kernel_thread、do_wait、user_main、kernel_execve、do_execve、load_icode。\
\
请结合实际 proc_struct、mm_struct、trapframe、ELF 定义、页操作、地址空间回收接口和用户程序构建规则检查。现有模块一及支持用户态的 Trap 代码由组员提供，保留其实现。\
\
[GUARANTEE：本轮交付]\
\
列出模块二各函数的现状、允许修改的位置、与其他模块的依赖、建议实现顺序和独立验证办法。明确哪些是已检查事实、哪些需要运行确认。\
\
[SPECIFICATION：检查重点]\
\
1\. 区分 Lab4 遗留实现、Lab5 新字段和空白标记。说明旧函数如何更新而不产生重复定义，以及宏、静态函数的声明顺序是否影响编译。\
2\. 梳理 proc_init → init_main → user_main → kernel_execve → do_execve/load_icode 的启动链。核对当前 Trap 返回机制，说明装载完成后如何真正进入 U 态，不能只假设直接调用 do_execve 就会运行用户程序。\
3\. 核对 ELF 文件与段边界、内存权限、BSS 清零、用户栈和 trapframe 要求，以及分配失败时的清理路径。说明依赖的接口是否已经实现。\
4\. 检查 do_wait 与模块四 do_exit 的父子关系、睡眠唤醒和僵尸回收约定，列出需要协调的字段和状态。不要替其他成员实现它们。\
5\. 检查用户程序如何编译、嵌入和选择，现有测试与评分实际覆盖什么。区分可单独验证的装载行为，以及依赖系统调用、fork、exit/wait 的整组用例。\
6\. 检查已有 Ubuntu 工具链、QEMU 4.1.1 和启动入口是否可用。不安装软件，不改环境，不执行带批量删除的 clean 或 grade。\
\
不要把已有报告或设计文档视为代码和运行结果已经完成；按源码与实际证据说明。

````

<a id="module2-stage2"></a>

### 第 2 阶段：装载实现

[原文文件](verification/module2/prompts/02-loader.txt)

````text
[PROMPT]\
根据上一轮检查结果，开始实现 Lab5 模块二的第一部分：更新 alloc_proc、kernel_thread，实现 load_icode。本轮先完成进程字段初始化和 ELF 装载，不一次性实现全部八个函数。\
\
[RELY]\
以实际核实的远端 lab5 为基线，在“操作系统/lab5/OS_project-lab5-module2”建立独立开发目录和本地开发分支。记录基线提交；如果远端已有更新，先比较更新内容，保留组员实现。\
\
沿用当前工程的进程结构、Sv39 页表、内存管理接口和 Trap 返回机制。模块一已经实现的系统调用及 trapentry.S 不改。不得切换或修改 Lab1—Lab4 工作区。\
\
[GUARANTEE]\
本轮只修改模块二所需的 proc.c 内容，包括必要的静态声明和局部辅助函数。更新原有函数，避免重复定义，模块二标记使用学号 2413671。\
\
保留已有测试和断言，不实现模块三、四，不修改公共内存管理函数。禁止批量删除，不运行 clean、grade，不提交或推送。\
\
区分“已实现”“已编译”和“已运行验证”。Ubuntu 不可用时如实记录，不安装其他环境或更换实验工具版本。\
\
[SPECIFICATION]\
1\. 更新 alloc_proc，完整初始化 Lab5 新增字段，并与现有 proc_init、copy_mm 的约定保持一致。核对 kernel_thread 的 trapframe、入口和 CLONE_VM 语义，只做必要修改。\
\
2\. 实现 load_icode：\
&#x20;  \- 检查 ELF 头、程序头表和 PT_LOAD 段的文件边界、地址范围及溢出。\
&#x20;  \- 根据段权限建立 VMA 和用户页映射，处理非页对齐内容复制，清零新页及 BSS。\
&#x20;  \- 检查入口是否有效，处理段之间及段与栈之间的冲突。检查规则应结合工程用户链接脚本，避免无依据地拒绝合法 ELF。\
&#x20;  \- 按工程实际用户地址范围建立用户栈，明确保护页策略。当前没有缺页补栈机制，不能依赖尚未实现的按需分配。\
&#x20;  \- 构造用户 trapframe，设置入口、16 字节对齐的 sp 和正确的 SPP、SPIE、SIE；成功时正确安装 mm、页表及引用计数，处理必要的地址与指令缓存同步。\
&#x20;  \- 分阶段处理失败清理，明确每项资源由谁持有，不能误释放共享内核映射，也不能把部分装载状态留给 current。\
\
3\. 对上一轮指出的 exit_range 回收问题，进一步给出具体代码依据及其对本轮失败清理的影响。若确实需要修改公共函数，单独列出最小修复建议，不在本轮擅自修改，也不要用省略清理绕过问题。其他不依赖该修复的工作继续完成。\
\
4\. 本轮暂不实现 init_main、user_main、kernel_execve、do_execve 和 do_wait。说明本次 load_icode 对调用方的前置条件、成功状态与失败状态，供下一轮衔接。\
\
5\. Ubuntu 已恢复，本讨论窗口已实测 SSH 连接成功，指定路径的 QEMU 为 4.1.1。请连接 ubuntu-vm，确认编译器等工具版本，在独立的 Lab5 验证目录同步本轮源码并进行编译检查。\
\
如果其他未完成模块影响整核链接，先完成本轮源码的单独编译，记录具体依赖；不要补写其他成员代码来强行通过。能够开展的装载专项运行验证放在独立测试副本中，正式源码保持职责边界。\
\
完成后给出修改文件和函数、主要实现逻辑、实际检查结果、剩余依赖。保留真实错误和修正记录，报告与提示词归档暂放到后续阶段。

````

<a id="module2-stage3"></a>

### 第 3 阶段：exec 与启动

[原文文件](verification/module2/prompts/03-exec.txt)

````text
[PROMPT]\
继续完成 Lab5 模块二的程序启动与 exec 部分。这一轮接通 init_main、user_main、kernel_execve、do_execve 与已经实现的 load_icode；do_wait 留到下一轮和组员的 fork、exit 一起验证。\
\
[RELY]\
沿用当前独立开发分支 module2/2413671-elf-loader 和已验证的 load_icode，不重新建立工程。先核对当前工作区与远端 lab5 是否出现组员更新，保留他们的修改。\
\
已知 load_icode 要求 current->mm 为 NULL、使用启动页表，ELF 缓冲区在调用期间保持内核可读；成功后装好新映像和 trapframe，但不会自行跳到 U 态。当前 sys_exec 会把用户提供的 name、len、binary、size 传给 do_execve。kernel_execve 则使用内核中嵌入的用户 ELF。\
\
[GUARANTEE]\
正式源码只改模块二负责的 proc.c。保留模块一、三、四及公共内存管理实现，不为通过链接在正式工程中补写其他成员函数。继续保留实际提示词、错误和验证记录；不运行 clean/grade，不提交或推送。\
\
[SPECIFICATION]\
1\. 实现 do_execve，分别处理首次从内核线程启动程序，以及已有用户地址空间时替换程序。先弄清用户指针在当前 Sv39/SUM 设置下能否直接由内核读取；不能只凭 user_mem_check 通过就直接 memcpy。对名称和 ELF 长度设置合理边界，先安全保存旧地址空间中的必要输入，再切回启动页表并按引用计数释放旧 mm。调用 load_icode 后正确设置进程名。明确旧映像已经销毁而新映像装载失败时如何退出，避免返回到已失效的用户代码。\
\
2\. 实现 kernel_execve。调用 do_execve 成功后，使用工程现有的 forkrets(current->tf) 进入 Trap 返回路径；核对此时硬件 satp、current->pgdir、trapframe 和返回用户态的条件。失败路径应返回明确错误，交给调用方处理。普通用户 SYS_exec 应沿原有 syscall 返回路径使用新 trapframe。\
\
3\. 实现 user_main，按照 Makefile 的 TEST/TESTSTART/TESTSIZE 选择嵌入的用户程序，默认运行 hello。检查链接器生成的 \_start/\_size 符号用法，不能解引用 \_size。实现 init_main 创建 user_main、检查创建失败并准备等待回收；不要让 initproc 意外返回并调用尚未完成的退出路径。需要 do_wait 才能完成的部分，明确指出依赖。\
\
4\. 处理函数声明顺序和模块二标记，保证没有隐式声明、重复定义或误用定义在后面的宏。先单独编译正式 proc.c，再尝试整核构建，记录仍缺少哪些组员函数。\
\
5\. 在独立验证副本中做能够独立完成的启动测试：至少确认 init_main 实际创建 user_main，默认 hello 和 TEST 指定程序的选择有效，kernel_execve 经 forkrets/sret 进入 U 态，并在首次用户 ecall 观察到 cause=8、SPP=0。临时测试桩只能放在验证副本；不得据此声称正式工程全部通过。另测无效用户指针、截断 ELF、装载失败，以及用户 exec 输入来自旧地址空间的情形。\
\
完成后说明四个函数各做了什么、实际运行到哪一步、正式构建仍被哪些组员工作阻塞，并列出下一轮 do_wait 需要与模块三、四对齐的具体接口。

````

<a id="module2-stage4"></a>

### 第 4 阶段：do_wait

[原文文件](verification/module2/prompts/04-wait.txt)

````text
[PROMPT]
继续完成 Lab5 模块二最后一个函数 do_wait，并验证它与现有启动流程的衔接。先检查远端 lab5 是否有组员的新提交，确认模块三、四当前状态，再在现有 module2/2413671-elf-loader 分支上工作。

[RELY]
当前 init_main 已调用 do_wait(0, NULL)。proc.h 中 WT_CHILD 是可中断等待状态；wakeup_proc 会将睡眠进程改为可运行并清除 wait_state。现有 set_links/remove_links、unhash_proc 和调度函数可供核对，但基线 do_fork 还没有维护完整父子链，do_exit 仍是占位实现。

[GUARANTEE]
正式工程只修改本人负责的 proc.c 模块二区域及确实必要的声明，不代写或覆盖模块三、四。保留此前已通过验证的装载和 exec 代码。临时桩与故障注入只放在独立验证副本。禁止批量删除，不运行 clean/grade，不提交或推送。

[SPECIFICATION]
1. 实现 do_wait：pid==0 等待任一子进程；正数只等待自己的指定子进程；无符合条件的子进程和非法 pid 按工程约定返回 -E_BAD_PROC。成功返回 0，若 code_store 非 NULL，则写入子进程 exit_code。

2. 对仍存活的目标子进程，设置 PROC_SLEEPING 和 WT_CHILD 后调用 schedule，醒来重新检查。核对检查子进程、设置睡眠状态、子进程变僵尸并唤醒父进程之间的临界区，避免丢失唤醒。等待期间若本进程带 PF_EXITING，应按已有 -E_KILLED 和 do_exit 约定处理；说明 initproc 是否需要特殊处理。

3. 对僵尸子进程，在确认退出码可安全写入后，再摘除哈希、父子兄弟链和全局链，更新进程计数，释放内核栈及 PCB。避免重复回收。请核对 remove_links 是否已同时承担全局链和计数处理，不能再重复减计数。

4. code_store 可能是用户地址。检查 VMA 之外，还要检查实际 PTE 的有效位、用户位和写权限，并通过可靠方式写回；不能仅凭 user_mem_check 通过就直接解引用用户指针。检查失败时返回错误，保留僵尸子进程供以后重试。内核调用 do_wait(0, NULL) 也要正常工作。

5. 在独立验证副本中测试：先退出后等待、先等待后退出、指定子进程、任意子进程、非自己子进程、重复等待、无子进程、无效或缺页的退出码地址、等待时被 kill、多个子进程及孤儿转交。至少检查返回值、退出码、父子链、哈希、全局链、进程计数和回收次数。测试桩须标明替代了哪些组员代码。

6. 如果模块三、四已有更新，优先用实际实现做集成验证；若仍未完成，单独编译正式 proc.c，并用独立副本验证 do_wait。报告正式整核链接的真实结果，不把隔离测试写成全组通过。

完成后给我：do_wait 的实际逻辑、测试结果、仍需组员落实的 fork/exit 接口、正式构建状态，以及有没有发现需要回改此前模块二代码的问题。提示词和日志继续保留，报告归档放到下一阶段。
````

## 功能模块三

**负责人：** 2413396-范珂祎

### prompt：复制用户进程（do_fork / copy_mm / dup_mmap / copy_range）

````markdown
[PROMPT]
**任务**：修改 kern/process/proc.c、kern/mm/vmm.c、kern/mm/pmm.c，实现"复制用户进程"功能模块。需要实现或补全以下函数：

int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
int dup_mmap(struct mm_struct *to, struct mm_struct *from);
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share);

分工：do_fork 组织全局流程（建 PCB、内核栈、地址空间、上下文、PID、登记、唤醒）；copy_mm 决定共享或复制；dup_mmap 复制 vma；copy_range 复制物理页。子进程应继承父进程的程序和数据，又能独立运行、调度、退出。

**操作要求**：修改实际文件，只在标记处补全；保留既有逻辑；完整实现函数主体与必要错误回滚；不修改 struct context 等共享结构。

**输出要求**：以工程真实代码为准（helper、宏、字段名），不凭记忆臆造；能通过编译，满足 fork 语义（父进程得子进程 PID，子进程返回 0）。

[RELY]
- 结构体：struct proc_struct（含 parent、mm、pgdir、cptr/yptr/optr、wait_state、exit_code）、struct mm_struct、struct vma_struct、struct trapframe、struct Page。
- 已有 helper：alloc_proc、setup_kstack、put_kstack、copy_thread、get_pid、set_links、remove_links、unhash_proc、hash_proc、wakeup_proc、setup_pgdir、put_pgdir、mm_create、mm_destroy、mm_count_inc/dec、lock_mm/unlock_mm、exit_mmap、mm_map、vma_create、insert_vma_struct、find_vma、get_pte、pte2page、page_insert、alloc_page、page2kva、memcpy、PADDR。
- 常量：CLONE_VM、PTE_USER、PGSIZE、PTSIZE、USER_ACCESS、E_NO_MEM、E_NO_FREE_PROC、MAX_PROCESS、boot_pgdir_pa。

[GUARANTEE]
- do_fork：先判 nr_process，再 alloc_proc、setup_kstack、copy_mm、copy_thread，临界区内 get_pid + hash_proc + set_links，最后 wakeup_proc；失败沿 label 回滚；父子关系正确接入进程树。
- copy_mm：oldmm==NULL 时 proc->mm=NULL、proc->pgdir=boot_pgdir_pa；CLONE_VM 时共享并 mm_count_inc；否则 mm_create + setup_pgdir + dup_mmap；成功时 proc->pgdir=PADDR(mm->pgdir)（物理地址供 satp）。
- dup_mmap：遍历 from 的 vma，为每个建相同区间/权限的副本并 copy_range；失败返回 -E_NO_MEM。
- copy_range：share 时 page_insert 共享；否则 alloc_page + memcpy + page_insert；权限取 *ptep & PTE_USER；边界与断言正确。

[SPECIFICATION]
- do_fork 返回子进程 PID 或负错误码；子进程首次运行经 forkret->forkrets->__trapret。
- copy_mm 区分内核线程、共享线程、普通 fork 三条路径，不混用。
- dup_mmap 保持 vma 区间有序、权限一致，不产生非法/重叠区间。
- copy_range 源页内容完整、目标映射有效、权限语义一致，引用计数正确，父子后续运行不互相破坏地址空间。
````

## 功能模块四

**负责人：** 2413396-范珂祎

### prompt：其余系统调用（do_exit / do_yield / do_kill）

````markdown
[PROMPT]
**任务**：修改 kern/process/proc.c，实现"其余系统调用"功能模块（退出、让出、终止）。需要实现或补全以下函数：

int do_exit(int error_code);
int do_yield(void);
int do_kill(int pid);

分工：do_exit 负责回收资源、置僵尸态、唤醒父进程、过继子进程；do_yield 让出 CPU；do_kill 触发目标进程退出。三者保证进程生命周期闭环。

**操作要求**：修改实际文件，只在标记处补全；保留既有逻辑；不删除 do_wait 等模块二逻辑。

**输出要求**：以工程真实代码为准（helper、宏、字段名）；能通过编译，与 do_wait 的僵尸态/wait_state 契约一致。

[RELY]
- 结构体/全局：current、idleproc、initproc、struct proc_struct（mm、state、exit_code、wait_state、cptr/yptr/optr、flags、parent）。
- 已有 helper：exit_mmap、put_pgdir、mm_destroy、mm_count_dec、wakeup_proc、find_proc、schedule、flush_tlb、write_csr、PADDR。
- 常量：PROC_ZOMBIE、PF_EXITING、WT_CHILD、WT_INTERRUPTED、SATP_MODE_SV39、RISCV_PGSHIFT、boot_pgdir_pa、E_INVAL、E_KILLED。

[GUARANTEE]
- do_exit：idleproc/initproc 禁止退出；先切内核页表再回收 mm；置 PROC_ZOMBIE + exit_code；唤醒等待父进程；子进程过继 initproc；最后 schedule() 不再返回。
- do_yield：置 current->need_resched=1 返回 0。
- do_kill：find_proc 命中且非 idleproc，未退出则打 PF_EXITING 并唤醒中断等待者，返回 0/-E_KILLED/-E_INVAL。

[SPECIFICATION]
- do_exit 与 do_wait 的僵尸态/wait_state 契约一致，不产生孤儿僵尸或永久睡眠的父进程。
- 过继子进程时若子进程已 ZOMBIE，需唤醒 initproc。
- do_kill 不直接回收目标进程，只引导其进入退出路径。
````

## challenge 1

**负责人：** 2413406-黄婉文

### prompt 1：COW机制实现

````markdown

[PROMPT]
**任务**：在已实现 fork 全量复制（do_fork → copy_mm → dup_mmap → copy_range）的基础上，实现 Copy on Write（COW）机制。需要修改或补充以下位置：

- kern/mm/mmu.h：新增软件 COW 标志 PTE_COW，并确认 PTE 权限掩码。
- kern/mm/pmm.c：修改 copy_range，增加 COW 共享分支与只读共享分支。
- kern/mm/vmm.c：修改 dup_mmap，使其在 COW fork 时让 copy_range 走共享路径；补充 do_pgfault，处理 COW 写缺页。
- kern/mm/vmm.h：增加 do_pgfault 的声明。
- kern/process/proc.c：修改 copy_mm，普通用户进程 fork 时启用 COW；内核线程或 CLONE_VM 路径保持原逻辑。
- kern/trap/trap.c：exception_handler 识别 CAUSE_STORE_PAGE_FAULT，并转交 do_pgfault。

COW 的核心语义是：fork 时可写用户页不复制，父子共享同一物理页，双方 PTE 清写位并设 PTE_COW，物理页引用计数加一；任一方写该页触发 store page fault，内核判断为 COW 页后，ref > 1 则分配新页复制内容并替换写方映射，ref == 1 则直接恢复写权限；只读 vma 直接共享只读页，不设 COW。fork 修改父 PTE 后必须刷新父进程 TLB；写 fault 替换或恢复 PTE 后必须刷新当前进程 TLB；所有 PTE 修改与引用计数调整必须在关中断或持锁的临界区内完成。

**操作要求**：必须在项目中修改实际文件，而不是仅展示代码。保留现有代码，只在需要实现或补全的位置修改；不要删除既有逻辑，不要引入与当前实验无关的功能。需要完整实现 COW 分支、必要的静态辅助函数和缺页处理逻辑。修改 copy_range 时必须与工程现有的 page_insert 引用计数语义保持一致，明确“谁负责 ref 加一、谁负责 ref 减一”，不得出现重复加一或漏减。

**输出要求**：直接进行文件操作。使用下面 [RELY]、[GUARANTEE]、[SPECIFICATION] 中的信息；以工程真实代码为准，不要凭记忆臆造宏名、结构体字段或函数签名。实现应能通过编译，并满足本实验对 COW fork、写时复制、只读共享和引用计数的行为要求。

[RELY]
// 关键宏与常量
PTE_V、PTE_R、PTE_W、PTE_X、PTE_U
PTE_COW（新增软件位，建议 0x100，即 RSW bit 8）
PGSIZE
VM_WRITE
CAUSE_STORE_PAGE_FAULT
E_NO_MEM、E_FAULT、E_INVAL

以上以工程 libs/riscv.h、kern/mm/mmu.h、kern/mm/vmm.h、kern/trap/trap.h、libs/error.h 为准。

// 关键数据结构
struct Page：包含 ref、flags、property、page_link
struct mm_struct：包含 mmap_list、mmap_cache、pgdir、map_count、mm_count、mm_lock
struct vma_struct：包含 vm_start、vm_end、vm_flags
struct trapframe：包含 gpr、status、epc、tval、cause
pde_t、pte_t

// 可调用的已有函数/符号
页表与页面：
get_pte、page_insert、pte2page、page2kva、page2pa、alloc_page、free_page、
page_ref_inc、page_ref_dec、tlb_invalidate、memcpy、flush_tlb

地址空间：
mm_create、setup_pgdir、put_pgdir、dup_mmap、copy_range、
find_vma、lock_mm、unlock_mm、exit_mmap、mm_destroy

进程与异常：
do_fork、copy_thread、do_exit、current、current->mm、current->tf、current->pid、
local_intr_save、local_intr_restore

// 引用计数职责
page_insert 负责：
- 新页 ref 加一；
- 替换 PTE；
- 旧页与当前 PTE 不同且旧页存在时，旧页 ref 减一。

copy_range 子进程映射时只调用 page_insert，不再手动 page_ref_inc。
do_pgfault 慢路径也只调用 page_insert，不再额外调用 page_remove_pte。

// 地址空间约定
mm->pgdir 是 pde_t *，供 get_pte、page_insert、copy_range、do_pgfault 使用。
proc->pgdir 是 uintptr_t 物理地址，供 proc_run 写 satp 使用。
不得把 current->pgdir 传给 page_insert 或 copy_range。

[GUARANTEE]
必须实现或修改的接口：

```c
// kern/mm/mmu.h
#define PTE_COW 0x100
// kern/mm/pmm.c 
int copy_range(pde_t *to, pde_t *from,uintptr_t start, uintptr_t end, bool share);
// kern/mm/vmm.c 
int dup_mmap(struct mm_struct *to, struct mm_struct *from);
int do_pgfault(struct mm_struct *mm, uint32_t cause, uintptr_t addr);
// kern/mm/vmm.h 
int do_pgfault(struct mm_struct *mm, uint32_t cause, uintptr_t addr);
// kern/process/proc.c 
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
// kern/trap/trap.c 
void exception_handler(struct trapframe *tf);
```

你可以根据需要添加：

- COW 相关静态辅助函数，建议设为 static。
- 模块内部使用的宏定义。
- 模块内部静态变量。

**模块对外接口要求**：
- fork 语义不变：父进程返回子进程 PID，子进程从 0 返回，父子地址空间逻辑独立，写互不可见。
- 只读页在 fork 后可共享，不产生多余复制。
- 写 COW 页时能正确触发 page fault 并完成按需复制，后续写入不再触发 fault。
- 引用计数正确：每增加一个映射 ref 加一，每删除一个映射 ref 减一，共享页在最后一位持有者释放时才真正释放。

[SPECIFICATION]

1. 普通 fork 后，父子进程写同一全局变量互不影响。
2. 子进程写 COW 页时触发一次 store page fault，复制后再次写入不再触发 fault。
3. 父进程写 COW 页时同样触发一次 fault，子进程数据不受影响。
4. 只读代码页 fork 后共享只读，不设置 PTE_COW；写代码页按非法访问处理。
5. 多个子进程共享同一页时，ref 正确增加；子进程退出后 ref 正确减少。
6. 只剩最后一个 COW 映射时，写操作不分配新页，直接恢复可写。
7. 所有进程退出后，COW 页和普通页都能正确释放，nr_free_pages 恢复。
8. forktest、forktree、exit 等现有用户程序仍能通过。

````

### prompt 2：COW 测试

````markdown
[PROMPT]
**任务**：为 COW 机制生成测试接口和用例代码，覆盖[SPECIFICATION]中的场景，并在代码中生成相应测试接口。

**操作要求**：必须在项目中新增或修改实际文件，而不是仅展示代码。用户态测试程序用 cprintf 输出测试名和 PASS/FAIL，任一测试失败时通过 exit 返回非 0；内核态自检函数风格参照 default_check / buddy_check，失败时 assert 终止，成功时输出 cow_check() succeeded!。如果提示词中有内容与代码框架冲突，以现有代码为准。

**输出要求**：直接进行文件操作。使用下面 [RELY]、[GUARANTEE]、[SPECIFICATION] 中的信息；以工程真实代码为准，不要凭记忆臆造函数名或结构体字段。测试代码必须只通过公开接口访问 COW 行为，不得绕过 COW 逻辑直接读写页表或篡改引用计数。

[RELY]
关键宏与常量：PGSIZE；VM_WRITE；CAUSE_STORE_PAGEFAULT；SYS_exit、SYS_fork、SYS_wait、SYS_getpid、SYS_yield；PROC_RUNNABLE、PROC_ZOMBIE；CLONE_VM、CLONE_FS、CLONE_FILES 等 clone 标志（以工程定义为准）。以上以工程 riscv.h、vmm.h、unistd.h、proc.h 为准。

关键数据结构：struct Page（含 ref、flags）；struct mm_struct；struct vma_struct；struct proc_struct（含 mm、pgdir、pid、parent）；struct trapframe。

可调用函数/符号：用户态可用 fork、exit、wait、getpid、cprintf、memset、memcpy；内核态可用 nr_free_pages()、alloc_page()、free_page()、copy_mm()、dup_mmap()、copy_range()、do_fork()、do_exit()、do_wait()、page_ref_inc()、page_ref_dec()、get_pte()、pte2page()、tlb_invalidate()、current、current->mm、current->pgdir、cprintf、assert。

[GUARANTEE]
必须实现或修改的接口：

```c
// user/cow_test.c（新增）
int main(void);
static void cow_test_**(void);    // 用户态测试程序

// kern/process/proc.c
// 改为 kernel_execve 启动 __user_cow_test.out，或在 user_main 中直接调用内联测试函数
static int user_main(void *arg);

// cow_check 入口与子测试
void cow_check(void);      // COW 自检入口
static void cow_check_**(void);    // 内核态自检函数
```

可根据需要添加：
- 测试用 static 辅助函数和宏。
- 测试用静态变量。
- 用户态测试程序的私有全局变量和数组。

**模块对外接口要求**：
- 用户态测试程序应输出每条测试的名称和 PASS/FAIL，全部通过时 exit(0)，任一失败时 exit(非 0)。
- 内核态 cow_check() 应输出 cow_check() succeeded!，任一断言失败时通过 assert 终止并打印失败位置。
- 现有测试程序在 COW 启用后应继续正确运行。

[SPECIFICATION]

- 父子双向写隔离：fork 后子进程写共享变量父进程应看到旧值，父进程写子进程也应看到旧值。
- 首次写触发缺页：COW 页第一次写应触发一次页错误，第二次写同一页不再触发。
- 只读页共享：fork 后读代码段或只读数据不复制，写只读页按非法访问处理。
- 最后一个 COW 映射：子进程先退出、父进程再写时，应直接恢复可写且不分配新页。
- 多共享者：多个子进程共享同一页时，一个子进程写不应影响其他子进程和父进程。
- 嵌套 fork：在已经是 COW 的页上再次 fork，引用计数和共享关系应保持正确。
- 多页与边界：数据段、BSS、栈、页内偏移、跨页写都应整页复制且内容正确。
- 生命周期：反复 fork、写、退出后空闲页数量应恢复，不能泄漏或重复释放。
- 失败路径：COW 分配新页失败或 fork 中途失败时，进程应安全退出且旧页不被破坏。
- 分支路径：CLONE_VM 线程共享写应直接可见，内核线程 fork 不应进入 COW。
- TLB 正确性：父进程 fork 后立即写共享页必须触发缺页，否则说明父 TLB 未刷新。
- 回归测试：exit、forktest、forktree、spin 等现有程序应继续通过。

**注意事项**：
- 用户态测试只能通过 fork、exit、wait、写共享变量、cprintf 等公开接口观察行为，不得直接访问页表、物理页号或引用计数。
- 页错误次数、复制次数、引用计数、TLB 是否刷新、失败路径、CLONE_VM 分支这些底层机制无法在用户态可靠观测，应放在内核态自检中完成。
- 用户态测试程序需通过 Makefile 编译并由 kernel 以嵌入二进制方式加载；若工程中新增用户程序的方式与现有 user/ 目录一致，照搬现有 Makefile 规则即可。

````
