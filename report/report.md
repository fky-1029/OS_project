# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab 5: 用户程序 |
| **小组成员** | 2413406-黄婉文、2413396-范珂祎、2413671-吕旭婧 |
| **完成日期** | 2026-12-2 |

### 小组分工

练习如何分工？

| 成员 | 负责的练习/模块 |
|------|----------------|
| 2413406-黄婉文 | 功能模块一，分支任务，challenge |
| 2413396-范珂祎 | 模块三、模块四、测试验证 |
| 2413671-吕旭婧 | 功能模块二：创建加载第一个用户进程 |

实验报告如何分工？

| 成员 | 负责的报告部分 |
|------|----------------|
| 2413406-黄婉文 | 功能模块一，分支任务，challenge，测试验证 |
| 2413396-范珂祎 | 模块三、模块四，测试验证，总结与收获 |
| 2413671-吕旭婧 | 模块二实现、提示词、调试与验证 |

---

## 一、实验目的

<!-- 说明本次实验的主要目标和预期成果 -->

本实验的主要目的是：

1. 了解第一个用户进程创建过程；
2. 了解系统调用框架的实现机制；
3. 了解ucore如何实现系统调用sys_fork/sys_exec/sys_exit/sys_wait来进行进程管理。

---

## 二、实验环境

你们使用的 AI 工具

| 成员 | AI 编程工具 | 底层模型 | 备注 |
|------|------------|---------|------|
| 2413406-黄婉文 | DeepSeek Harness | DeepSeek-Flash | |
| 2413396-范珂祎 |Claude Code（终端 Agent） | Claude Fable 5 | |
| 2413671-吕旭婧 | Codex 应用 | GPT-6 | |

**说明：**
- **AI 编程工具**：指具体使用的终端工具、编辑器插件、桌面应用或浏览器界面
- **底层模型**：指该工具使用的大语言模型及版本

---

## 三、实验整体逻辑分析

### 2.1 本章节的逻辑主线

本实验需要构造用户进程，让用户程序真正运行在用户态，并在需要操作系统支持时，通过系统调用进入内核获得服务。需要完成的模块包括系统调用入口、首个用户进程的创建与装载、用户进程的复制、以及退出、让出和终止等进程控制功能，从而把“启动内核线程”推进到“运行和管理用户程序”的完整阶段。

整个实验要解决的核心问题是用户程序如何被操作系统加载、启动、运行，并通过系统调用与内核交互，最后再正确返回用户态，主线可以概括为：准备用户程序映像、真正进入用户态、用户态与内核态的切换。

### 2.2 功能的逐步实现

本章的实现顺序由依赖关系决定：先让内核具备运行基础，再打通用户态进入内核的入口，接着让第一个用户程序真正跑起来，然后让用户进程能够被复制，最后让进程能够退出并被回收。

1. 首先完成 Lab2/3/4 代码迁移，并把 RESTORE_ALL 扩展为支持用户态与内核态双向返回的完整版本。Lab5 建立在物理内存管理、页表映射、中断异常处理、内核线程的基础之上；用户程序有独立的用户栈，中断返回时必须根据 sstatus.SPP 判断本次是返回 U 态还是 S 态，并在返回用户态前把内核栈顶写入 sscratch，否则用户态下一次中断异常会把 tf 分配到用户栈上。

2. 接着实现用户态系统调用功能，打通 ecall -> exception_handler -> syscall -> sys_* 的入口链路。用户程序运行在 U 态，所有系统服务请求都必须通过 ecall 进入内核，因此要先让 exception_handler 识别 CAUSE_USER_ECALL，同时 epc 前移，再交给 syscall 按系统调用号分发到对应函数，并把返回值写回 tf->gpr.a0。这是后续所有用户态功能的公共入口。

3. 然后创建并加载第一个用户进程，完成 init_main -> user_main -> kernel_execve -> do_execve -> load_icode -> sret 的启动链。系统调用入口准备好后，init_main 先创建 user_main 内核线程，user_main 通过 KERNEL_EXECVE 宏选择嵌入内核镜像的用户程序；kernel_execve 负责构造返回用户态所需的 trapframe，do_execve 回收旧地址空间，load_icode 解析 ELF、建立新的 VMA 和页表、装入代码段和数据段、创建用户栈，并设置用户入口和用户栈指针。这一步完成后，系统才能第一次真正运行用户程序。

4. 实现用户进程复制功能，完成 do_fork -> copy_mm -> dup_mmap -> copy_range 的地址空间复制链路。do_fork 负责分配 PCB、内核栈、PID，建立进程树并唤醒新进程；copy_mm 负责判断是共享父进程地址空间还是复制一份新的地址空间；dup_mmap 按 VMA 区间复制合法的用户虚拟内存区域；copy_range 则按页复制父进程的页面内容，并在子进程页表中建立新的映射，同时正确处理权限位和页引用计数。

5. 最后补全进程退出、等待、让出和终止功能，实现完整的进程生命周期。do_exit 负责释放当前进程的用户地址空间和页表，把进程置为 PROC_ZOMBIE 并记录退出码，同时把子进程挂到 initproc 名下、唤醒等待的父进程，最后调用 schedule；do_wait 负责在父进程中回收僵尸子进程，释放其内核栈和 PCB；do_yield 把当前进程标记为需要重新调度；do_kill 给目标进程设置 PF_EXITING 并在必要时唤醒它。

---


## 四、实验内容与实现

<!-- 
说明：本部分按照 exercises 文档中的练习顺序组织
每个功能模块或者练习中可能包含多项任务，请根据实际情况调整
-->

### 代码迁移

**负责人：** 2413406-黄婉文

本实验在lab2/lab3/lab4的代码基础上完成，需要用此前设计的提示词生成相应实验代码并填到注释的对应位置，确保代码能够正确编译。另外原来的 RESTORE_ALL 宏仅能用于纯内核、无用户态的系统，需要修改扩充为支持用户态/内核态双向异常返回的完整版上下文恢复宏。

**需要实现/修改的函数：**

```c
// kern/mm/default_pmm.c
static void default_init(void);
static void default_init_memmap(struct Page *base, size_t n);
static struct Page *default_alloc_pages(size_t n);
static void default_free_pages(struct Page *base, size_t n);
static size_t default_nr_free_pages(void);

// kern/mm/pmm.c
static void page_init(void);
static void page_mapping_invalidate(pde_t *pgdir, uintptr_t la, bool table_entries_may_have_changed);
static void page_mapping_put(struct Page *page);
int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm);
void page_remove(pde_t *pgdir, uintptr_t la);

// kern/trap/trap.c
void interrupt_handler(struct trapframe *tf);
void exception_handler(struct trapframe *tf);

// kern/trap/trapentry.S
RESTORE_ALL：支持用户态/内核态双向异常返回
void __alltraps(void);

// kern/process/proc.c 
static int init_main(void *arg);
static struct proc_struct *alloc_proc(void);
static void copy_thread(struct proc_struct *proc, uintptr_t esp, struct trapframe *tf);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
void proc_init(void);
int do_exit(int error_code);
void cpu_idle(void);
void proc_run(struct proc_struct *proc);

// kern/schedule/sched.c
void schedule(void);

// kern/process/switch.S
void switch_to(struct context *from, struct context *to);
```

其中，RESTORE_ALL 会先根据 tf->status 中的 SSTATUS_SPP 判断本次返回的目标特权级：若返回内核态，则保持 SAVE_ALL 设置的 sscratch = 0；若返回用户态，则把当前内核栈顶 sp + 36*REGBYTES 写回 sscratch，以便用户态下一次 trap 时 SAVE_ALL 能通过 csrrw sp, sscratch, sp 从用户栈切换到内核栈，最后再从 trapframe 恢复用户 sp；同时，恢复 sstatus、sepc 的临时寄存器由 t0 改为不会被提前覆盖的 s1 和 s2，而 x2、sp 仍在最后恢复。


### 功能模块一：用户态系统调用功能

**负责人：** 2413406-黄婉文

#### 模块功能描述

**需要实现/修改的函数：**

```c
// kern/trap/trap.c
void exception_handler(struct trapframe *tf);

// kern/syscall/syscall.c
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
```

**功能说明：**

本模块是用户态程序进入内核的公共入口，用户库按照约定把系统调用号放入 a0、参数放入 a1~a5，然后执行 ecall；trapentry.S 负责保存现场并切换到内核栈，trap.c 识别 CAUSE_USER_ECALL，先将 epc 前移 4 字节，再调用 syscall；syscall.c 从 current->tf 中取出调用号和参数，按编号查表分发到 sys_exit、sys_fork、sys_wait、sys_exec、sys_yield、sys_kill、sys_getpid、sys_putc、sys_pgdir；各 sys_* 调用 proc.c 中的 do_exit、do_fork、do_wait、do_execve、do_yield、do_kill 等下层入口，以及 cputchar、页表查看等已有接口。处理完成后，返回值写回 tf->gpr.a0，异常返回路径恢复 sstatus、sepc 和通用寄存器，最后由 sret 回到用户态继续执行。

需要处理的主要场景包括：

- 普通服务调用：getpid 获取当前进程号，putc 向控制台输出字符，pgdir 查看页表信息；
- 进程控制调用：exit 退出当前进程，fork 复制子进程，wait 等待并回收子进程，exec 替换当前进程映像，yield 主动让出 CPU，kill 终止指定进程；
- 异常与边界处理：非法或未实现的系统调用号返回 -E_INVAL，不越界访问分发表；wait 的退出码地址、exec 的程序名和二进制地址等用户指针必须经过 user_mem_check 校验，非法地址返回 -E_INVAL；
- 退出返回：fork 在父进程中返回子进程 PID，在子进程中返回 0；exit 成功进入退出流程后不再返回；exec 成功后当前进程开始执行新程序；其他调用把结果写回 a0 后继续执行。


#### 最终提示词

以下是经过迭代优化后，最终成功实现该功能的提示词：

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

#### 实现迭代过程

本模块的实现未经历迭代，初版提示词即实现模块所有相关函数，在所有模块完成后进行编译测试。

---


### 功能模块二：创建加载第一个用户进程功能

**负责人：** 2413671-吕旭婧

#### 模块功能描述

本模块负责把已经能运行的内核线程，继续推进到装入和运行第一个用户程序，并实现程序替换和父进程等待回收。

**整体调用链：**

```text
proc_init
  → init_main：创建 user_main 内核线程，并等待子进程
  → user_main：选择嵌入的用户 ELF
  → kernel_execve
  → do_execve：准备输入、处理旧地址空间
  → load_icode：装入程序并填写用户 trapframe
  → 返回 kernel_execve → forkrets → __trapret → sret
  → 用户 _start → umain → main

用户替换程序：ecall → exception_handler → syscall → sys_exec
            → do_execve → load_icode → 原 syscall/trap 返回 → 新用户入口

父进程回收：init_main 或 sys_wait → do_wait
          → 有活子进程时睡眠 → 子进程退出并唤醒父进程
          → 再检查僵尸 → 写退出码 → 摘链 → 释放内核栈和 PCB
```

**需要实现/修改的函数：**

```c
static int init_main(void *arg);
static struct proc_struct *alloc_proc(void);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
int do_wait(int pid, int *code_store);
static int user_main(void *arg);
static int kernel_execve(const char *name, unsigned char *binary, size_t size);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
static int load_icode(unsigned char *binary, size_t size);
```

| 函数 | 实现功能 |
|---|---|
| `alloc_proc` | 在原函数中补齐 `exit_code`、`wait_state`、`cptr/yptr/optr` 初始化。 |
| `kernel_thread` | 保留现有内核线程 trapframe 和入口，传给 `do_fork` 的标志补上 `CLONE_VM`。 |
| `init_main` | 创建 `user_main`，检查失败，循环调用 `do_wait(0, NULL)`；没有子进程时休眠等待领养子进程，不返回到 init 的退出路径。 |
| `user_main` | 默认运行 `hello`，有 `TEST` 时使用 `TESTSTART/TESTSIZE`。 |
| `kernel_execve` | 调用 exec，核对硬件 satp、进程页表和用户现场，成功后调用 `forkrets(current->tf)`；失败返回错误给调用方。 |
| `do_execve` | 区分内核嵌入 ELF 和旧用户地址空间输入，保存必要数据，按引用计数处理旧 mm，调用装载器并设置进程名。 |
| `load_icode` | 检查 ELF、创建 VMA 和页映射、复制内容、清零 BSS、建立栈、填写 trapframe，最后安装新 mm。 |
| `do_wait` | 选择子进程，等待或回收；先安全写退出码，再摘链和释放资源。无匹配子进程返回 `-E_BAD_PROC`，成功返回 0。 |

#### 提示词与实现迭代过程

模块按四个阶段推进，分为只读检查、装载实现、exec 与启动、do_wait四个部分的提示词。本部分内容较长，具体见prompt.md：
[模块二提示词](prompt.md#功能模块二)

#### 遇到的问题与处理

| 真实记录 | 调试过程及处理 |
|---|---|
| VMA 检查不能保证用户页可访问 | 读源码发现并用缺页、权限不足和 SUM=0 用例验证的问题。输入逐页查 PTE，输出先查完所有页再写，避免内核直接访问不可靠用户指针。 |
| exit_range 父目录回收判断不完整 | 原代码只扫描局部范围，却据此决定是否释放整个父目录；另一个分支又可能留下空目录。装载轮用隔离测试复现了提前释放和空目录泄漏，测试截获危险释放以便安全收尾。本模块使用局部完整清理，公共函数保留。 | 

---


### 功能模块三：复制用户进程功能

**负责人：** 2413396-范珂祎

#### 模块功能描述

**需要实现/修改的函数：**

```c
// kern/process/proc.c
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);

// kern/mm/vmm.c
int dup_mmap(struct mm_struct *to, struct mm_struct *from);

// kern/mm/pmm.c
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share);
```

**功能说明：**

本模块负责把父进程的执行环境复制成一个新的子进程，使其拥有独立的进程控制块、内核栈、trapframe 和用户地址空间映像。`do_fork` 是整条链路的总入口，负责创建并登记子进程、准备首次调度所需的执行上下文；`copy_mm` 决定新进程是与父进程共享地址空间还是复制地址空间；`dup_mmap` 按 vma 粒度复制父进程的合法虚拟内存区域；`copy_range` 按页粒度复制页面内容并建立新页表映射。整体上，子进程既继承父进程看到的程序与数据，又能在之后独立运行、独立调度、独立退出。

需要处理的主要场景包括：

- 普通 fork：`copy_mm` 走 `mm_create + setup_pgdir + dup_mmap`，父子各有一份地址空间，`copy_range` 逐页 `memcpy` 并建新映射；
- 内核线程 / 共享地址空间线程：`oldmm == NULL` 时直接沿用内核页表 `boot_pgdir_pa`；`clone_flags` 含 `CLONE_VM` 时共享父 mm 并把引用计数加一；
- 失败回滚：`alloc_proc`、`setup_kstack`、`copy_mm` 任一步失败都沿 label 干净回收（`put_kstack`、`kfree`、`exit_mmap + put_pgdir + mm_destroy`），不留下半初始化进程或泄漏的页表。

#### 最终提示词

以下是经过迭代优化后，最终成功实现该功能的提示词：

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

#### 实现迭代过程

本模块的 `copy_range`、`dup_mmap` 一次实现通过；`do_fork` 与 `copy_mm` 在 lab4 版本基础上更新。唯一调整是 setup_pgdir/put_pgdir/set_links 等定义在 `do_fork`/`copy_mm` 之后，需在文件顶部补充前向声明。单独编译 proc.o/vmm.o/pmm.o 均未发现错误和警告，与其余模块合并后全部编译通过。

---


### 功能模块四：其余系统调用功能

**负责人：** 2413396-范珂祎

#### 模块功能描述

**需要实现/修改的函数：**

```c
// kern/process/proc.c
int do_exit(int error_code);
int do_yield(void);
int do_kill(int pid);
```

**功能说明：**

本模块负责把用户态最常用的三类进程控制动作落到内核：退出、主动让出 CPU、终止指定进程。`do_exit` 处理当前进程结束时回收用户地址空间、置僵尸态并唤醒父进程，把子进程过继给 initproc，最后让出 CPU 不再返回；`do_yield` 置 `need_resched` 让调度器重新选人；`do_kill` 给目标进程打 `PF_EXITING` 标志并适时唤醒，使其走向 `do_exit`。三者与模块二的 `do_wait` 一起构成进程生命周期的闭环。

需要处理的主要场景包括：

- 进程退出：先切回内核页表，再 `exit_mmap + put_pgdir + mm_destroy` 回收地址空间，置 `PROC_ZOMBIE`，唤醒等待的父进程，把子进程过继给 initproc；`idleproc`/`initproc` 不允许退出；
- 主动让出：只置 `need_resched`，不直接操作调度器内部；
- 终止进程：打 `PF_EXITING`，若目标正被 `WT_INTERRUPTED` 等待则唤醒；`idleproc` 不可被 kill，找不到返回 `-E_INVAL`，已退出返回 `-E_KILLED`。

#### 最终提示词

以下是经过迭代优化后，最终成功实现该功能的提示词：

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

#### 实现迭代过程

三个函数一次实现通过，`do_yield`/`do_kill` 逻辑简单，`do_exit` 重点在"先切内核页表再释放 mm"和"子进程过继 + 唤醒"两处边界。与模块三一样，仅需在 proc.c 顶部补充 `setup_pgdir`/`put_pgdir` 等前向声明。单独编译 `proc.o` 0 错误 0 警告，全量 `make` 链接通过。

---



### Challenge 1：实现 Copy on Write （COW）机制

**负责人：** 2413406-黄婉文

由于本部分篇幅过长，方便起见将其写成一份单独报告，详见report/cow.md。

---


### Challenge 2：思考题

**负责人：** 2413406-黄婉文

**说明该用户程序是何时被预先加载到内存中的？与我们常用操作系统的加载有何区别，原因是什么？**

ucore 中，用户程序是通过 KERNEL_EXECVE / KERNEL_EXECVE2 这类宏在编译链接阶段直接嵌入内核镜像的，因此内核被OpenSBI 装入内存启动时，这段用户程序二进制代码已经作为内核镜像的一部分存在于内核地址空间中了，user_main 调用 kernel_execve 时只需从内存符号取出二进制码交给 do_execve，再由 load_icode 把它装入当前进程的新地址空间；而常用操作系统中的用户程序通常存放在磁盘文件系统里，exec 时才从磁盘读取 ELF，并常配合按需分页只加载实际访问的页。ucore 这样做是因为文件系统还没有实现，因此只能把用户程序直接链接进内核。


---


### 分支任务：gdb 调试系统调用以及返回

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

---


## 五、测试与验证

<!-- 根据该实验的具体情况，提供完整的测试运行截图，应包含：
- 编译及运行成功的输出（make qemu），可能有多个
- 测试通过的结果（make grade），只有一个
-->

运行make编译内核，成功通过编译；然后运行make qemu，运行成功。如图，物理页管理、页表、VMA 检查正常通过；init_main成功创建user_main进程块，随后从内核线程切换成用户进程，fork子进程、执行用户程序并成功退出。

![make qemu](./images/qemu.png)

运行make grade进行测试。发现divzero执行报错：
```text
divzero:                 (11.3s)
  -check result:                             WRONG
   -e !! error: missing 'value is -1.'
```
分析发现是GCC编译时将除以0识别为未定义行为，在-O2下把代码优化掉了。在divzero.c的main函数前增加`__attribute__((optimize("O0")))`，显式指定-O0，防止编译器优化。

另外在测试时发现make grade执行比较慢，因为每次执行都要等待内核关机（大约10秒）。grade.sh中虽然有`DEFS+=-DDEBUG_GRADE`，但后续make时会被覆盖导致参数无效。在grade.sh开头添加`export DEFS="-DDEBUG_GRADE"`即可解决，测试时间大大减少。

如图，make grade测试全部通过。

![make grade](./images/grade.png)

---

## 六、实验总结与收获

### 对操作系统的理解

1. 列出你们认为本实验中重要的知识点，以及与对应的 OS 原理中的知识点，并简要说明二者的含义、关系和差异：

（1）进程复制与退出的本质是进程控制块、地址空间、执行现场三者的一致。`do_fork` 不能只复制页表，还要复制 trapframe、内核栈和父子关系；`do_exit` 必须先切回内核页表再释放用户地址空间，否则会在已释放的页表上取指；`copy_range` 里 `share` 与按页复制是共享和"写时拷贝前身的分界；这些对应 OS 原理中 fork 的父子语义、进程树与僵尸进程回收。

（2）kernel_execve/do_execve/load_icode 负责解析嵌入内核的 ELF、创建新的 mm 和 VMA、建立用户页表、装入代码/数据/栈，并构造带用户入口和栈指针的 trapframe；用户执行 ecall 后，__alltraps 保存现场，exception_handler 前移 epc，syscall 按 a0 分发并把返回值写回 tf->gpr.a0，最后由 RESTORE_ALL 和 sret 返回用户态。这对应 OS 原理中的 exec/ELF 装载、进程地址空间、用户态/内核态隔离、系统调用 ABI 和上下文保存恢复；差别在于本实验的用户程序是编译期嵌入内核的静态 ELF，没有文件系统和按需分页，参数校验和系统调用表也更简化。

2. 列出你们认为 OS 原理中很重要、但在本实验中没有对应上的知识点：

未覆盖文件系统和磁盘 I/O，用户程序直接嵌入内核，没有 open/read/write、页缓存和块设备路径；虚拟内存方面只做了页表建立和缺页处理的简化版本，没有真正的按需分页、页面置换、swap 和 mmap；进程间通信、信号、线程/共享内存，以及多核下的锁竞争、死锁和内存一致性都没有涉及；调度器只有单核 FIFO 轮转，没有优先级、CFS、实时调度和多核负载均衡；设备部分缺少完整驱动、DMA 和中断下半部。

### AI 协作开发的经验

1. 先拉取队友最新提交、定位自己模块的标记，再按源码和report逐字段核对接口后一次性实现；
2. 用 make 单独编译隔离测试代码，再用 gdb 断点抓寄存器和内存定位启动问题，区分环境差异和代码 bug；
3. 要把报错信息完整贴给 AI，有时 bug 不一定发生在报错文件内部；
4. 环境问题是正常且常见的，涉及核心配置文件尽量亲自修改，否则AI可能会进行负向优化导致更多错误。


---

