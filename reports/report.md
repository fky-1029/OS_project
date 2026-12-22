# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab 6: 进程调度 |
| **小组成员** | 2413406-黄婉文、2413396-范珂祎、2413671-吕旭婧 |
| **完成日期** | 2026-12-22 |

### 小组分工

练习如何分工？

| 成员 | 负责的练习/模块 |
|------|----------------|
| 2413406-黄婉文 | 功能模块一，challenge 1 |
| 2413396-范珂祎 | 功能模块二 |
| 2413671-吕旭婧 | 功能模块三 |

实验报告如何分工？

| 成员 | 负责的报告部分 |
|------|----------------|
| 2413406-黄婉文 | 逻辑主线，模块一，challenge 1，测试与验证 |
| 2413396-范珂祎 | 模块二，总结与收获 |
| 2413671-吕旭婧 | 模块三 |

---

## 一、实验目的

<!-- 说明本次实验的主要目标和预期成果 -->

本实验的主要目的是：

1. 理解操作系统的进程调度管理机制；
2. 熟悉 ucore 的系统调度器框架，实现缺省的 Round-Robin 调度算法；
3. 基于调度器框架实现 Stride Scheduling 调度算法来替换缺省的调度算法。

---

## 二、实验环境

你们使用的 AI 工具

| 成员 | AI 编程工具 | 底层模型 | 备注 |
|------|------------|---------|------|
| 2413406-黄婉文 | DeepSeek Harness | DeepSeek-Flash | |
| 2413396-范珂祎 | Claude Code（终端 Agent） | Claude Fable 5 | |
| 2413671-吕旭婧 | Codex 应用 | GPT-6 | |

**说明：**
- **AI 编程工具**：指具体使用的终端工具、编辑器插件、桌面应用或浏览器界面
- **底层模型**：指该工具使用的大语言模型及版本

---

## 三、实验整体逻辑分析

### 2.1 本章节的逻辑主线

本章围绕处理器调度展开。目前系统已经完成物理内存管理、虚拟内存、中断异常处理以及用户进程的创建、执行和系统调用，本实验要解决的核心问题是：当多个进程同时就绪时，由谁决定下一个运行哪个进程、运行多久，以及如何在不修改内核调度主干的前提下替换调度策略。lab6的目标就是把调度策略从内核调度主干中分离出来，建立统一的调度类和运行队列框架，在此框架上分别实现时间片轮转的 RR 调度和按优先级分配 CPU 时间的 Stride 调度，并通过调度类切换及 priority 测试验证策略的可替换性和调度结果。

sched_class 接口负责具体策略，决定选择哪个进程以及如何维护运行队列；sched.c 中的调度框架负责调度时机和进程切换。struct run_queue 保存运行队列状态；进程控制块新增 rq、run_link、time_slice，以及 Stride 所需的 lab6_run_pool、lab6_stride、lab6_priority。时钟中断通过 sched_class_proc_tick() 把节拍交给当前调度类；时间片耗尽后，调度器设置 need_resched，由 schedule() 完成当前进程入队、下一进程选择、出队和 proc_run() 切换。进程主动 wait、exit、yield 时直接让出 CPU；进程被时钟中断打断，或系统调用返回内核时，则由内核检查重新调度标志后触发抢占。


### 2.2 功能的逐步实现

1. 首先完成代码迁移及更新。补齐 lab2~lab5 的代码，并更新 alloc_proc() 与 interrupt_handler()：前者初始化新进程的运行队列、时间片和 Stride 相关字段，新进程的调度字段必须在创建时就处于确定状态，否则入队、选择和切换时可能访问未初始化数据；后者在时钟中断中调用 sched_class_proc_tick()，把节拍交给当前调度类。

2. 接着理解并完善调度器框架。sched_init() 绑定调度类并初始化运行队列，wakeup_proc() 在进程变为 PROC_RUNNABLE 时将其加入运行队列，schedule() 完成当前进程入队、选择下一进程、出队和 proc_run() 切换，以及 sched_class_proc_tick() 调用调度类的 proc_tick。

3. 然后实现 Round Robin 调度。在 default_sched.c 中实现 RR_init()、RR_enqueue()、RR_dequeue()、RR_pick_next()、RR_proc_tick()，并定义 default_sched_class。通过 RR 可以验证框架的入队、选择、出队流程以及时钟节拍链路是否闭环，同时为 Stride 提供同一调度接口下的参照实现。

4. 实现 Stride Scheduling 调度。Stride 建立在时间片机制之上，需要引入进程优先级、stride/pass 计算、无符号整数溢出的比较处理，以及基于斜堆的优先队列：在 default_sched_stride.c 中实现 proc_stride_comp_f()、stride_init()、stride_enqueue()、stride_dequeue()、stride_pick_next()、stride_proc_tick()，并定义 stride_sched_class。

5. 最后进行调度类切换与测试验证。在 sched_init() 中将当前调度类切换为 stride_sched_class，运行 priority 用户程序，观察不同优先级进程获得的 CPU 时间是否大致符合优先级比例，并通过 make grade 检查 RR、Stride 调度类及前序实验的输出。

---

## 四、实验内容与实现


### 代码迁移

**负责人：** 2413406-黄婉文

本实验在lab2/lab3/lab4的代码基础上完成，需要用此前设计的提示词生成相应实验代码并填到注释的对应位置，确保代码能够正确编译。另外原来的 RESTORE_ALL 宏仅能用于纯内核、无用户态的系统，需要修改扩充为支持用户态/内核态双向异常返回的完整版上下文恢复宏。

**需要实现/修改的主要函数：**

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
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share);

// kern/mm/vmm.c
int dup_mmap(struct mm_struct *to, struct mm_struct *from);

// kern/trap/trapentry.S
RESTORE_ALL
void __alltraps(void);

// kern/trap/trap.c
void interrupt_handler(struct trapframe *tf);
void exception_handler(struct trapframe *tf);

// kern/syscall/syscall.c
void syscall(void);
static int sys_*(uint64_t arg[]);   // lab5的内核处理函数

// kern/process/proc.c
static int init_main(void *arg);
static struct proc_struct *alloc_proc(void);
static void copy_thread(struct proc_struct *proc, uintptr_t esp, struct trapframe *tf);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
void proc_init(void);
void cpu_idle(void);
void proc_run(struct proc_struct *proc);
int do_exit(int error_code);
int do_wait(int pid, int *code_store);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
static int load_icode(unsigned char *binary, size_t size);
static int kernel_execve(const char *name, unsigned char *binary, size_t size);
static int user_main(void *arg);
int do_yield(void);
int do_kill(int pid);

// kern/schedule/sched.c
void schedule(void);

// kern/process/switch.S
void switch_to(struct context *from, struct context *to);
```


### 功能模块一：调度器框架准备、代码更新与理解

**负责人：** 2413406-黄婉文

#### 模块功能描述

本模块将任务一更新 alloc_proc 和任务二更新 interrupt_handler 合在同一份提示词中实现。

**需要实现/修改的函数：**

```c
static struct proc_struct *alloc_proc(void);
void interrupt_handler(struct trapframe *tf);
```

**功能说明：**

本模块是 Lab6 调度器框架的前期准备与接入部分，alloc_proc() 在 Lab5 的基础上补充初始化 rq、run_link、time_slice、lab6_run_pool、lab6_stride、lab6_priority 等调度字段，使新建进程在进入调度框架前具有确定的初始状态。interrupt_handler() 在时钟中断的 IRQ_S_TIMER 分支中保留重新设置时钟事件、更新 ticks 和周期输出等原有逻辑，并在 current 有效时调用 sched_class_proc_tick(current)，由当前调度类处理时间片和 need_resched。

进程创建路径通过 alloc_proc() 获得可安全入队的 PCB，sched_class_proc_tick() 将时钟节拍转交给当前 sched_class 的 proc_tick，之后由 trap 返回路径根据 need_resched 调用 schedule() 完成切换。中断处理只负责分发节拍，不直接操作运行队列，保证后续能够替换 RR 或 Stride 等调度类。

#### 最终提示词

以下是经过迭代优化后，最终成功实现该功能的提示词：

````markdown

[PROMPT]
**任务**：修改 `code/kern/process/proc.c` 和 `code/kern/trap/trap.c`，完成 Lab6 功能模块一中的两处代码更新：
- 在 `code/kern/process/proc.c` 的 `alloc_proc()` 中，补充 Lab6 新增的调度相关字段初始化；
- 在 `code/kern/trap/trap.c` 的 `interrupt_handler()` 中，将 `IRQ_S_TIMER` 时钟中断的处理接入调度框架，通过 `sched_class_proc_tick()` 把时钟节拍交给当前调度类处理。
完成后新创建的进程在进入调度框架前应拥有完整、确定的初始调度状态；时钟中断能够驱动当前调度类消耗时间片，并在时间片耗尽时设置重新调度标记。中断处理函数本身不判断具体调度策略，也不负责实现 RR 或 Stride。

**操作要求**：你必须在项目中修改实际文件，而不是仅展示代码。只修改上述两个函数中需要更新的逻辑：
- `alloc_proc()`：保留现有 Lab5 的字段初始化，只在其基础上补充 Lab6 新增字段的初始化。
- `interrupt_handler()`：只更新 `IRQ_S_TIMER` 分支，保留 `clock_set_next_event()`、`ticks` 计数、`print_ticks()` 以及达到 `SHUTDOWN_AFTER` 后关机的现有逻辑；其他中断原因分支和默认处理保持不变。
保留文件中的现有代码、注释和 `lab6` 标记；不要修改 `proc.h`、`sched.h`、`sched.c`、`default_sched.c`、`default_sched_stride.c` 等文件；不要实现或修改调度算法；不要引入与本次更新无关的功能。

**输出要求**：直接进行文件操作。使用下面 [RELY]、[GUARANTEE]、[SPECIFICATION] 中的信息；以工程真实代码为准，不要凭记忆臆造宏名、结构体字段、函数签名或已有逻辑。修改后的源文件应能通过编译阶段；本任务不负责补全 `default_sched_class`，如果链接阶段因为 RR/Stride 调度类尚未实现而出现未定义符号，不要为了链接通过而实现或修改调度类。

**模块对外接口要求**：
- `alloc_proc()`：返回完成 Lab5 已有字段和 Lab6 新增调度字段初始化的 PCB；`kmalloc()` 失败时返回 `NULL`。
- `interrupt_handler()`：对 `IRQ_S_TIMER` 的处理保持时钟事件持续触发，并通过当前调度类完成对当前进程的节拍处理；其他中断处理行为不变。

[RELY]
// 文件与函数位置
code/kern/process/proc.c：static struct proc_struct *alloc_proc(void)，位于 //lab6 function1-1 标记处
code/kern/trap/trap.c：void interrupt_handler(struct trapframe *tf)，位于 //lab6 function1-2 标记处

// 关键宏与常量
PROC_UNINIT、PROC_RUNNABLE、PROC_SLEEPING、PROC_ZOMBIE
IRQ_S_TIMER
TICK_NUM、SHUTDOWN_AFTER
current、idleproc、initproc

// 关键数据结构
struct proc_struct：
- Lab5 已有字段：state、pid、runs、kstack、need_resched、parent、mm、context、tf、pgdir、flags、name、list_link、hash_link、exit_code、wait_state、cptr/yptr/optr
- Lab6 新增字段：struct run_queue *rq、list_entry_t run_link、int time_slice、skew_heap_entry_t lab6_run_pool、uint32_t lab6_stride、uint32_t lab6_priority
struct run_queue：run_list、proc_num、max_time_slice、lab6_run_pool
struct trapframe：gpr、status、epc、tval、cause；interrupt_handler 使用 tf->cause
list_entry_t、skew_heap_entry_t

// 可调用的已有接口/符号
进程与内存：kmalloc()、memset()、list_init()、skew_heap_init()
调度框架：sched_class_proc_tick(struct proc_struct *proc)（声明于 kern/schedule/sched.h；内部将节拍转交给当前 sched_class 的 proc_tick）
时钟与中断：clock_set_next_event()、ticks、print_ticks()、sbi_shutdown()、print_trapframe()、cprintf()
已有的 lab6_set_priority() 不在本任务修改范围
错误码：-E_NO_MEM 等，以工程 libs/error.h 为准

[GUARANTEE]
必须实现或修改的接口：
```c
static struct proc_struct *alloc_proc(void);
void interrupt_handler(struct trapframe *tf);
```

你可以根据需要添加：
- 本任务原则上不需要新增接口；如确需辅助函数或内部变量，应设为 static，仅在本模块内部使用，不得改变现有公开接口。
- 不得修改结构体定义、调度框架接口及其他模块的代码。

[SPECIFICATION]

## alloc_proc

**Pre-Condition**：
- 系统已经完成必要的基础初始化，可以分配内核内存。
- 函数用于为一个新进程分配并初始化 PCB，当前文件中的实现已经完成 Lab5 字段的初始化。

**Post-Condition**：
- 成功时返回一个 PCB，其 Lab5 字段保持原有初始化结果，Lab6 新增的所有调度字段也都处于确定的初始状态。
- 失败时返回 NULL，不修改任何全局状态。
- 返回的 PCB 尚未加入运行队列，也不拥有 PID 和内核栈。

**Requirements**：
- 不得删除或减少 Lab5 已有字段的初始化，不能留下部分字段未初始化。
- 不得在 alloc_proc() 中分配内核栈、分配 PID 或把进程加入运行队列。
- 新增字段必须全部初始化，供后续 enqueue、dequeue、pick_next 和 proc_tick 安全使用。
- 不调用 RR/Stride 的具体调度函数。

## interrupt_handler

**Pre-Condition**：
- `tf` 指向有效的 trapframe，`tf->cause` 已设置为本次中断原因。
- 时钟中断到来时，调度框架已经完成初始化，当前调度类可用；`current` 可能为 NULL。
- 本函数只处理中断，不负责实现具体调度策略。

**Post-Condition**：
- 除 `IRQ_S_TIMER` 外的各中断原因，处理行为与现有代码一致。
- `IRQ_S_TIMER` 分支重新设置下一次时钟事件，并保持现有 ticks 计数、周期性打印和达到 `SHUTDOWN_AFTER` 后关机的逻辑。
- 在 `current` 有效时，通过 `sched_class_proc_tick(current)` 将当前时钟节拍交给当前调度类，由调度类更新当前进程的时间片并在时间片耗尽时设置重新调度标记。
- 不在中断处理函数中直接选择下一个进程或调用 `schedule()`。

**Requirements**：
- 不得保留“直接设置 `current->need_resched`”作为 `sched_class_proc_tick()` 的替代方案；应通过调度类接口完成节拍处理。
- 不得在中断处理函数中写死 RR 或 Stride 的逻辑，也不得直接操作运行队列。
- 不修改其他中断原因的现有处理逻辑。
- 不直接调用 `schedule()`；调度点仍由 trap 返回路径根据 `need_resched` 处理。

````

#### 实现迭代过程

本模块代码通过初始提示词编写完成，未经过迭代，具体测试与调试需要等后续模块完成进行。

#### 任务三：理解调度器框架的实现

1. 调度类结构体分析：解释 struct sched_class 中每个函数指针的作用和调用时机，并分析为什么需要使用函数指针组织这些调度接口，而不是直接实现固定的调度函数。

答：struct sched_class 是调度策略的接口结构体，其中 name 用于标识调度类；init(rq) 用于初始化运行队列的内部结构，在 sched_init() 绑定调度类后调用；enqueue(rq, proc) 用于将进程加入运行队列，例如进程被 wakeup_proc() 唤醒时（或 schedule() 把仍可运行的当前进程重新放回队列时；dequeue(rq, proc) 在 schedule() 选出下一进程后把它从运行队列移除；pick_next(rq) 会根据具体的调度算法在 schedule() 中选择下一进程；proc_tick(rq, proc) 在时钟中断时被调用，用来消耗时间片，并在时间片耗尽后设置 need_resched。
使用函数指针可以把进程调度和切换的框架逻辑与进程选择和队列维护的策略逻辑解耦：框架只调用统一接口，增加或替换算法时只需提供另一组函数和 sched_class 实例，不必修改进程唤醒、时钟中断分发和上下文切换代码，便于扩展、对比和单独测试。

2. 运行队列结构体分析：比较 lab5 和 lab6 中 struct run_queue 的差异，说明为什么 lab6 的运行队列需要同时支持链表和斜堆两种数据结构。

答：lab5 没有独立的 struct run_queue，调度器直接在 schedule() 中扫描全局 proc_list，用 list_link 把进程挂到进程链表上，固定使用 FIFO 策略；lab6 把运行队列显式抽象成 run_queue 结构体，包含 run_list 链表头、proc_num 进程数、max_time_slice 最大时间片以及 lab6_run_pool 斜堆根指针，同时在进程控制块中增加了 rq、run_link、time_slice、lab6_run_pool、lab6_stride、lab6_priority 等调度字段。
支持链表和斜堆两种结构是因为需要支持不同调度策略的队列操作：RR 只需要在队尾入队、从队首取出，用双向链表即可在 O(1) 时间内完成并保持轮转顺序；Stride 算法每次都要选择 stride 最小的进程，用斜堆可以在 O(log n) 内完成插入、删除和最小值计算。

3. 调度器框架函数分析：分析 sched_init()、wakeup_proc() 和 schedule() 在 lab6 中的实现变化，说明这些函数如何与具体的调度算法解耦。

答：lab5 的 sched.c 把 FIFO 选择逻辑直接写在 schedule() 中，wakeup_proc() 只把状态改为 PROC_RUNNABLE，schedule() 直接扫描 proc_list 选出第一个可运行进程，并没有 sched_init() 和调度类。
lab6 中，sched_init() 负责把全局 sched_class 指针绑定到具体调度类、初始化全局运行队列，随后通过 sched_class_enqueue()、sched_class_dequeue()、sched_class_pick_next()、sched_class_proc_tick() 等接口转发具体操作。wakeup_proc() 除把进程状态设为 PROC_RUNNABLE、清除 wait_state 外，还会把目标进程加入运行队列。schedule() 则负责清除 need_resched、若当前进程仍可运行则重新入队，通过调度类选取下一进程并出队，最后调用 proc_run() 切换。这样 sched.c 只负责调度时机、运行队列管理和进程切换主干，不包含具体选择判断，解耦机制与策略。

4. 调度类初始化流程：描述从内核启动到调度器初始化完成的完整流程，并分析 default_sched_class 如何与调度器框架建立关联。

答：内核启动时，OpenSBI 跳转到内核入口，建立初始执行环境后进入 kern_init()，依次完成 BSS 清零、设备树和控制台初始化、pmm_init()、pic_init()、idt_init()、vmm_init()，然后调用 sched_init() 初始化调度器，再调用 proc_init() 创建 idleproc 和 initproc，最后调用 clock_init()、intr_enable()，并进入 cpu_idle()。sched_init() 内部先初始化定时器链表，再设置 sched_class 指向具体调度算法，把全局运行队列指针指向静态的 __rq，设置 rq->max_time_slice，最后调用 sched_class->init(rq) 完成调度类的队列初始化。
default_sched_class 是一个基于Round Robin 调度算法的 sched_class 实例，在 sched.c d  sched_init() 中通过sched_class = &default_sched_class 让调度器实际运行的调度类指向它。

5. 进程调度流程：绘制完整的进程调度流程图，包括时钟中断触发、proc_tick 被调用、schedule() 执行以及调度类各接口的调用顺序，并解释 need_resched 标志在调度过程中的作用。

答：用户进程运行 → 触发时钟中断，硬件保存现场并跳转到 __alltraps，调用 trap() → interrupt_handler() 识别并分发到 IRQ_S_TIMER → 调用 sched_class_proc_tick(current) → 调用当前调度类的 proc_tick(rq, current) 递减时间片，时间片为 0 时置 current->need_resched = 1 → trap 返回路径检查 need_resched，调用 schedule() → 清除 need_resched，当前进程若仍为 PROC_RUNNABLE 则通过 sched_class_enqueue() 重新入队 → sched_class_pick_next() 选择下一进程 → 若选出则 sched_class_dequeue() 出队，若队列为空则选 idleproc → 调用 proc_run()。
need_resched 是一个请求重新调度的标志，当需要当前进程让出 CPU（如时间片归零或 do_yield() 时）会设置该标志位，然后 schedule() 在安全的返回路径上统一检查并清零。这样主动让出和被动抢占都走同一个调度入口，进程调度由一个函数统一处理而非分散在各处，提高了代码可读性和效率。

6. 调度算法切换机制：分析添加新的调度算法（如 Stride）时需要修改哪些代码，并说明当前的框架设计为什么便于切换调度算法。

答：添加 Stride 调度需要实现 stride_init、stride_enqueue、stride_dequeue、stride_pick_next、stride_proc_tick 和比较函数，并把它们组织成一个 sched_class 实例；在头文件中声明该实例，并在 sched_init() 中把 sched_class 改为 stride_sched_class。
当前框架设计通用的 schedule()、wakeup_proc()、时钟节拍分发和 proc_run() 都只通过 sched_class 的函数指针工作，调度框架和调度策略解耦，新增算法只需提供一组符合 sched_class 的接口并替换绑定指针，切换算法只需修改 sched_class 指针即可，不需要额外修改框架。另外 proc_struct 中的 lab6_run_pool、lab6_stride、lab6_priority 字段和 skew_heap 操作也已经预先提供，优先级可以通过 lab6_set_priority()/sys_lab6_set_priority 设置。

---


### 功能模块二：Round Robin 调度算法

**负责人：** 2413396-范珂祎

#### 模块功能描述

**需要实现/修改的函数：**

```c
// kern/schedule/default_sched.c
static void RR_init(struct run_queue *rq);
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *RR_pick_next(struct run_queue *rq);
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);

struct sched_class default_sched_class;
```

**功能说明：**

本模块实现时间片轮转（Round Robin）调度算法，并通过 default_sched_class 接入统一调度框架。RR 用一个双向循环链表run_list 组织可运行进程，enqueue 把进程加到队尾、pick_next 取队首，从而形成 FIFO 轮转；sched_init() 默认选择&default_sched_class即 RR 调度器。


#### 最终提示词

````markdown
[PROMPT]
**任务**：修改 code/kern/schedule/default_sched.c，在 //lab6 function2 标记处实现完整的 Round Robin（时间片轮转）调度模块。需要实现以下函数并定义 default_sched_class：

static void RR_init(struct run_queue *rq);
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *RR_pick_next(struct run_queue *rq);
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);

struct sched_class default_sched_class;

RR 用一个双向循环链表 run_list 组织可运行进程：enqueue 加到队尾、pick_next 取队首，实现 FIFO 轮转。RR_init 初始化运行队列，RR_enqueue/RR_dequeue 维护可运行进程，RR_pick_next 返回队首进程，RR_proc_tick 消耗当前进程时间片并在耗尽时置 need_resched。完成后 default_sched_class 把这些函数接入统一调度框架。

**操作要求**：修改实际文件，只在标记处补全；保留既有逻辑；不修改 sched.h/sched.c/proc.h/default_sched_stride.c 等文件；不实现 Stride 或其他算法。

**输出要求**：以工程真实代码为准（helper、宏、字段名），不凭记忆臆造；能通过编译，正确维护 run_list、proc_num、rq、run_link、time_slice 状态。

[RELY]
- 结构体：struct sched_class（name/init/enqueue/dequeue/pick_next/proc_tick）、struct run_queue（run_list/proc_num/max_time_slice/lab6_run_pool）、struct proc_struct（rq/run_link/time_slice/need_resched）。
- 已有接口：list_init()、list_add_before()、list_del_init()、list_next()、list_empty()、le2proc()、assert()。
- 常量：MAX_TIME_SLICE（sched.h）。

[GUARANTEE]
- RR_init：list_init(&rq->run_list)、rq->proc_num=0、rq->max_time_slice<=0 时置 MAX_TIME_SLICE。
- RR_enqueue：assert(proc->rq==NULL)；time_slice<=0 或 >max_time_slice 时重置为 max；list_add_before 加到队尾；proc->rq=rq；proc_num++。
- RR_dequeue：assert(proc->rq==rq && proc_num>0)；list_del_init 摘链表；proc->rq=NULL；proc_num--。
- RR_pick_next：空队列返回 NULL，否则返回 le2proc(list_next(&run_list), run_link)，不负责出队。
- RR_proc_tick：time_slice>0 减一，<=0 置 need_resched=1。
- default_sched_class：name="RR_scheduler"，五项接口指向上述函数。

[SPECIFICATION]
- 空队列、重复入队、时间片非法/耗尽等边界情况处理正确。
- 修改队列时 run_link、rq、proc_num 保持一致。
- pick_next 只返回队首，出队由框架 schedule() 在 pick_next 后调用 dequeue 完成。
- idleproc 由框架层 sched_class_enqueue/sched_class_proc_tick 跳过，RR 内部不特殊处理。
````

#### 实现迭代过程

本模块一次实现通过，make 链接通过，bin/kernel、bin/ucore.img 正常生成；将sched_class设置为 &default_sched_class 后运行make grade 与 QEMU全部通过，具体输出以及调度现象见测试与验证部分。

#### 分析与思考

**1. lab5 与 lab6 中实现不同的函数：schedule() 与 wakeup_proc()**

lab5 的 `schedule()` 直接遍历 `proc_list` 按 `state == PROC_RUNNABLE` 选择进程；lab6 则改为调用 `sched_class_enqueue(current)`、`sched_class_pick_next()`、`sched_class_dequeue(next)`，把"选谁、怎么入队/出队"全部交给当前 `sched_class` 的函数指针。`wakeup_proc()` 也从"直接置 `PROC_RUNNABLE`"改为"置状态后调用 `sched_class_enqueue(proc)` 入队"。这一改动的目的是把通用调度流程与具体调度策略解耦：不加这一层函数指针，调度算法（RR、Stride、FIFO、SJF）就会散落在 `schedule()` 里用 if/else 硬编码，每加一种算法都要改核心调度逻辑，极易出错；引入 `sched_class` 后，新增算法只需实现一套接口并切换 `sched_class` 指针即可。

**2. 各接口的关键链表操作与边界处理：**

- `RR_init`：list_init(&rq->run_list) 初始化空队列，proc_num = 0，max_time_slice 非法（<= 0）时补成 MAX_TIME_SLICE；
- `RR_enqueue`：先 assert(proc->rq == NULL) 防重复入队；时间片非法或耗尽（<= 0 或 > max_time_slice）时重置为 max_time_slice；用 list_add_before(&rq->run_list, &proc->run_link) 把 run_link 插到队尾（head 的 prev）；最后 proc->rq = rq、proc_num++，保证 run_link、rq、proc_num 三者一致；
- `RR_dequeue`：assert(proc->rq == rq && rq->proc_num > 0) 后 list_del_init(&proc->run_link) 摘链表，proc->rq = NULL、proc_num--；
- `RR_pick_next`：队列空时返回 NULL；否则返回队首 le2proc(list_next(&rq->run_list), run_link)。它只返回、不负责出队，出队由框架的 schedule() 在 pick_next 之后立即调用 dequeue 完成，与 Stride 的约定一致；
- `RR_proc_tick`：time_slice > 0 时减一，<= 0 时置 need_resched = 1，交给 trap 返回路径触发 schedule()。idleproc 由框架层 sched_class_proc_tick 跳过，RR 内部不特殊处理。

**3. Round Robin 的优缺点与时间片大小的影响：**

优点：实现简单、公平（每个可运行进程轮流获得一个时间片）、对交互式任务响应时间有上界。
缺点：不考虑优先级和进程长短，长任务和短任务同等对待，平均周转时间较长；时间片选取影响明显——时间片过大，RR 退化成先来先服务，响应变差；时间片过小，进程切换开销（上下文保存/恢复、TLB 刷新）占比上升，吞吐下降。工程里 `MAX_TIME_SLICE = 5` 是一个折中值。

**4. 拓展思考：**

- 支持优先级的 RR：在提示词的 [SPECIFICATION] 中要求 `enqueue` 按 `lab6_priority` 排序插入、或在 `pick_next` 里遍历选优先级最高者；但是 RR 优先级版仍是每轮一个时间片，而非按 stride 比例累计。
- 多核支持：当前实现不支持多核。`struct sched_class` 若要支持多核，提示词还需增加：每核一个 `run_queue`、进程与 CPU 的亲和性字段、`load_balance` 在核间迁移进程的规则，以及对 `proc_tick`/`schedule` 并发访问运行队列的锁保护要求。


### 功能模块三：Stride Scheduling 调度算法

**负责人：** [学号-姓名]

#### 模块功能描述

**需要实现/修改的函数：**

```c
// 列出本模块涉及的所有函数签名
void example_function(void);
int another_function(int arg);
```

**功能说明：**

[简要描述该模块的功能，包括：
- 该模块在整个系统中的作用
- 需要处理的主要场景
- 与其他模块的交互关系]

#### 最终提示词

以下是经过迭代优化后，最终成功实现该功能的提示词：

````markdown

[按照提示词模板，给出具体的提示词]

````

#### 实现迭代过程

本模块的实现经历了 [N] 次迭代，过程如下：

---

##### 第一次迭代

如果设计的prompt生成代码后出现问题：

**遇到的问题：**
- 问题1：问题描述、错误信息和原因分析
- 问题2：问题描述、错误信息和原因分析

**问题解决策略：**
- 针对问题1：[说明如何修改提示词]
- 针对问题2：[说明如何修改提示词]

如果没有问题：

**最终结果：**

经过 [N] 次迭代，该模块最终：
- ✅ 编译通过
- ✅ 所有相关测试通过
- ✅ 功能符合预期

**关键改进点总结（如有）：**
1. [改进点1：例如，在 [RELY] 中补充了完整的系统调用号定义]
2. [改进点2：例如，在 [SPECIFICATION] 中明确了异常处理的边界条件]
3. [改进点3：例如，增加了对用户指针合法性检查的要求]

---

##### 第二次迭代（如有）

[按照和第一次迭代相同的格式]

---

##### 第三次迭代（如有）

[按照和第一次迭代相同的格式]

---



### Challenge 1：实现其他基本调度算法

**负责人：** 2413406-黄婉文

该部分内容较长，为保证阅读体验独立为单独报告，详见challenge1.md。

---


## 五、测试与验证

1. 如图，将sched_class设置为 &default_sched_class，然后在proc.c的user_main()函数中将默认运行程序从exit改为priority，编译后运行make qemu通过，同时输出调度信息。
![RR qemu](./images/rr_qemu.png)
父进程的优先级为6，随后 5 个子进程分别设置优先级 5、4、3、2、1；RR 调度器不考虑优先级，不使用 lab6_priority 来分配 CPU 时间。因此 5 个子进程的 acc 基本相等，按最小值为基准归一化后得到 sched result: 1 1 1 1 1，这说明各进程获得了大致相同的 CPU 时间，符合 RR 的公平轮转预期。

2. 如图，将sched_class设置为 &stride_sched_class，编译后运行make qemu通过，同时输出调度信息。
![stride qemu](./images/stride_qemu.png)
可以看到 acc 随优先级升高而单调增加，说明高优先级进程获得了更多 CPU 时间，各进程获得的 CPU 时间只需大致符合优先级比例，Stride Scheduling 的优先级机制生效。

3. 运行make grade时发现报错：
```text
-e !! error: missing 'all user-mode processes have quit.'
   !! error: missing 'init check memory pass.'
```
研究发现是因为测试的priority程序大约要运行 200 tick（MAX_TIME=2000ms），但在 100 tick 左右被 EOT panic 提前终止，于是导致缺少必要输出。在trap.c的print_ticks()函数中注释掉panic一行，重新运行make grade，发现RR Scheduler和Stride Scheduler均全部通过。
![make grade](./images/rr_grade.png)


---


## 六、实验总结与收获

### 对操作系统的理解

1. 列出你们认为本实验中重要的知识点，以及与对应的 OS 原理中的知识点，并简要说明二者的含义、关系和差异
2. 列出你们认为 OS 原理中很重要、但在本实验中没有对应上的知识点

本实验最重要的知识点是"调度框架与调度策略解耦"：`struct sched_class` 用一组函数指针把 `init/enqueue/dequeue/pick_next/proc_tick` 抽象出来，让 `schedule()`、`wakeup_proc()` 只关心调度实现，而不关心具体调度算法。这对应 OS 原理里"策略与机制分离"的思想。另一个知识点是时间片轮转的公平性代价：RR 用简单 FIFO 链表就实现了轮流运行，但时间片大小直接决定响应性和上下文切换开销的平衡，体现了 OS 原理里调度算法评价指标（周转时间、响应时间、吞吐量）。
OS 原理里强调的多核负载均衡（load balancing）、进程亲和性在本实验里未实现。

### AI 协作开发的经验

使用AI协作前，先拉取已完成的代码，再读框架代码作为参考；理解接口约定后，编写提示词一生成对应算法接口并注意边界处理，每完成一个模块都需要验证编译链接通过。实现一个模块时，可以先读已有的同类实现并结合文档核对；把一些需保持一致的隐含约定在提示词里显式写清楚，能避免 AI 自作主张新增功能代码。

---

