# AI提示词

## 功能模块一：调度器框架准备、代码更新与理解

**负责人：** 2413406-黄婉文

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

---

## 功能模块二：Round Robin 调度算法

**负责人：** 2413396-范珂祎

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

---

## 功能模块三：Stride 调度算法

**负责人：** 2413671-吕旭婧

````markdown
[PROMPT：任务与范围]

根据上一轮只读检查，实现我负责的 uCore Lab6 功能模块三：Stride Scheduling。先重新确认远端 lab6 分支是否仍以 dbebd8ca409c07d40d0af34facb9a3f1ff3c619e 为基线；如果模块三已被其他成员修改，先说明差异，不覆盖对方的代码。

在独立的 Lab6 开发目录中，只修改正式工程的 code/kern/schedule/default_sched_stride.c。把原来的模块标记改为包含学号 2413671 的注释。本轮完成实现、检查差异和单文件编译，不提交、不推送。

[RELY：以实际工程为准]

使用当前工程的 struct sched_class、struct run_queue、struct proc_struct、le2proc() 和 libs/skew_heap.h 中的接口。结合 sched.c 的实际调用顺序实现：schedule() 会先调用 pick_next()，随后再调用 dequeue()；时钟节拍通过 sched_class_proc_tick() 转交给当前调度类。

上一轮检查发现斜堆用 comp(a, b) == -1 判断先后，因此比较函数须明确返回 -1、0 或 1。lab6_stride 和 lab6_priority 均为 uint32_t；BIG_STRIDE 尚未定义。具体常量和溢出比较写法请结合工程类型、编译结果及指导书核对，不照搬未经验证的建议。

[GUARANTEE：本轮交付]

在模块三文件中实现 proc_stride_comp_f、stride_init、stride_enqueue、stride_dequeue、stride_pick_next、stride_proc_tick，并定义名为 stride_scheduler 的 stride_sched_class。

完成后给我：实际基线提交、修改文件清单、完整差异、单文件编译命令及结果；解释六个函数如何维护运行队列，并列出尚未运行验证的情况。保留编译日志，不要把“编译通过”写成“调度算法运行通过”。

[SPECIFICATION：实现与检查要求]

1. 使用斜堆保存可运行进程；入队和出队都用斜堆接口的返回值更新 rq->lab6_run_pool，并保持 proc->rq、rq->proc_num 一致。防止重复入队、错误出队和计数下溢。
2. 比较函数处理 uint32_t stride 回绕，并按斜堆要求返回精确的 -1、0、1。
3. pick_next() 在空队列返回 NULL；非空时选堆根，按 BIG_STRIDE / priority 更新该进程的 stride，但不删除节点，因为通用 schedule() 随后会调用 dequeue()。避免优先级为零时除零，也检查过大优先级导致步长为零的情况。
4. 入队时合理处理无效或耗尽的 time_slice；proc_tick() 只递减有效时间片，耗尽时设置 need_resched，不在其中直接调用 schedule()。
5. 对照现有 test_lab6_stride_scheduler() 的模拟队列构造方式，不加入与其冲突的断言。不要削弱或修改现有测试。
6. 本轮不改 RR、sched.c、进程管理、时钟中断、公共头文件或 Makefile；不运行包含批量删除的 clean、grade。RR 尚为空时，不为获得整核链接成功而补写其他成员模块。
````


---


## Challenge 1：实现其他基本调度算法

**负责人：** 2413406-黄婉文

提示词包含两份，第一份用于实现三种调度算法，第二份用于设计三种算法分别对应的测试用例。

### 算法实现

````markdown

[PROMPT]
**任务**：在现有 Lab6 调度器框架上实现 FIFO、SJF、SRTF 三个调度类。需要新增三个调度类实现文件，补充调度类声明和调度类选择逻辑，并为 SJF/SRTF 增加进程服务时间字段及其初始化。

具体分工：
- **FIFO**：非抢占式先来先服务，按进程进入运行队列的顺序选择，直接使用 `run_queue` 中的 `run_list`。
- **SJF**：非抢占式最短作业优先，使用 `struct proc_struct` 中新增的 `sched_burst` 表示预计服务时间，每次调度选择 `sched_burst` 最小的可运行进程。
- **SRTF**：抢占式最短剩余时间优先，使用 `sched_remaining` 表示剩余服务时间，在时钟节拍中更新剩余时间，并在需要时设置 `need_resched`。

**操作要求**：你必须在项目中修改实际文件，而不是仅展示代码。需要完成以下修改：
- 新增 `kern/schedule/fifo_sched.c`、`kern/schedule/sjf_sched.c`、`kern/schedule/srtf_sched.c`；
- 修改 `kern/schedule/default_sched.h`，声明三个调度类实例；
- 修改 `kern/schedule/sched.c` 的 `sched_init()`，使其能够把当前 `sched_class` 指向其中一个新调度类；保留现有 RR/Stride 调度类的声明和实现，不要覆盖；
- 修改 `kern/process/proc.h`，在 `struct proc_struct` 中增加 `uint32_t sched_burst;` 和 `uint32_t sched_remaining;`；
- 修改 `kern/process/proc.c` 的 `alloc_proc()`，将新增字段初始化为 0。

只做上述与本任务相关的修改。不要修改 `schedule()`、`wakeup_proc()`、`proc_run()` 的框架逻辑，不要修改 RR/Stride 调度类，不要实现测试用例或测试用系统调用；新增 `.c` 文件由现有构建规则自动编译，不需要修改 Makefile。

**输出要求**：直接进行文件操作。使用下面 [RELY]、[GUARANTEE]、[SPECIFICATION] 中的信息；以工程真实代码为准，不要凭记忆臆造结构体字段、宏名或函数签名。新增实现应能独立编译；本任务不负责补全 RR/Stride 调度类，如果链接阶段因其他未实现的调度类出现未定义符号，不要在本任务中补写它们。

**注意事项**：
- 三个调度类的 `enqueue`、`dequeue`、`pick_next` 必须正确维护 `proc->rq`、`run_link` 和 `rq->proc_num`，不能重复入队或遗留无效队列节点。
- 调度类的 `pick_next` 只负责选择进程，不负责把选中进程从队列中删除；框架会在 `pick_next` 之后调用 `dequeue`。
- FIFO 和 SJF 是非抢占式算法，`proc_tick` 不得主动为普通进程设置 `need_resched`；SRTF 才在时间片/剩余时间变化时设置 `need_resched`。
- 调度类函数不应直接调用 `schedule()` 或 `proc_run()`，也不应在其中真正切换上下文。
- 服务时间的单位为时钟节拍，具体数值由上层或测试设置；调度器不负责从程序代码中估计服务时间。

**模块对外接口**：
- 三个调度类分别通过 `fifo_sched_class`、`sjf_sched_class`、`srtf_sched_class` 暴露统一接口。
- 调度类名称分别为 `"fifo_scheduler"`、`"sjf_scheduler"`、`"srtf_scheduler"`。
- 每个调度类提供 `init`、`enqueue`、`dequeue`、`pick_next`、`proc_tick` 五项操作。

[RELY]
// 已存在的调度框架结构
struct sched_class
struct run_queue 

struct proc_struct 
// 本任务新增：uint32_t sched_burst; uint32_t sched_remaining;

// 可使用的已有接口/符号
list_init()、list_add_before()、list_del_init()、list_next()、list_empty()、le2proc()
assert()、MAX_TIME_SLICE、PROC_RUNNABLE

// 现有声明与选择点
kern/schedule/default_sched.h 用于声明调度类实例
kern/schedule/sched.c 的 sched_init() 负责绑定当前 sched_class 并初始化运行队列

[GUARANTEE]
必须实现或修改的接口：

```c
// 新增 kern/schedule/fifo_sched.c
static void fifo_init(struct run_queue *rq);
static void fifo_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void fifo_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *fifo_pick_next(struct run_queue *rq);
static void fifo_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class fifo_sched_class;

// 新增 kern/schedule/sjf_sched.c
static void sjf_init(struct run_queue *rq);
static void sjf_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void sjf_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *sjf_pick_next(struct run_queue *rq);
static void sjf_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class sjf_sched_class;

// 新增 kern/schedule/srtf_sched.c
static void srtf_init(struct run_queue *rq);
static void srtf_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void srtf_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *srtf_pick_next(struct run_queue *rq);
static void srtf_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class srtf_sched_class;

// 修改 kern/schedule/default_sched.h
extern struct sched_class fifo_sched_class;
extern struct sched_class sjf_sched_class;
extern struct sched_class srtf_sched_class;

// 修改 kern/schedule/sched.c
void sched_init(void);

// 修改 kern/process/proc.h
struct proc_struct // 增加：
// uint32_t sched_burst;
// uint32_t sched_remaining;

// 修改 kern/process/proc.c
static struct proc_struct *alloc_proc(void);
```

你可以根据需要添加：
- 只在本模块内部使用的 static 辅助函数；
- 模块内部使用的宏定义；
- 不得改变现有公开接口和 `sched_class`/`run_queue` 结构体定义。

[SPECIFICATION]

**Pre-Condition**：
- `rq` 指向有效的 `struct run_queue`，`proc` 指向有效的 `struct proc_struct`。
- 调度类回调由调度框架在关中断的临界区内调用。

**Post-Condition**：
- 三个调度类都使用 `run_list` 维护可运行进程，不使用 `lab6_run_pool`。
- `enqueue` 之后，进程的 `proc->rq` 指向对应运行队列，`run_link` 在链表中，`rq->proc_num` 正确增加。
- `dequeue` 之后，进程从 `run_list` 中移除，`proc->rq = NULL`，`rq->proc_num` 正确减少。
- `pick_next` 不删除选中进程，不修改 `proc_num`；队列为空时返回 `NULL`。
- 进程服务时间相等时，按进程当前在 `run_list` 中的先后顺序选择。
- 调度类函数不调用 `schedule()`/`proc_run()`，不进行真实上下文切换。

**共同实现要求**：
- `init` 初始化空的 `run_list`、`proc_num = 0`，并保证 `max_time_slice` 符合调度框架约定。
- `enqueue` 使用链表尾插，使等待顺序与入队顺序一致。
- `dequeue` 使用 `list_del_init()` 移除节点，避免留下悬挂链表指针。
- `proc_tick` 只处理当前进程的时钟节拍，不直接切换进程。

````

### 测试用例设计

````markdown

[PROMPT]
**任务**：为 FIFO、SJF、SRTF 调度类设计并实现共享测试用例。每次运行只测试 `sched_init()` 当前绑定的调度类，由测试入口接收的 `struct sched_class *cls` 决定；实验者分别切换调度类、运行三次，再人工比较指标。测试代码只输出当前算法的时间线和指标，不在一次运行中调用或汇总其他调度类，也不要求 AI 执行 QEMU 或给出最终对比分析。

**操作要求**：必须在项目中修改实际文件：
- 新增 `kern/schedule/sched_challenge_test.c` 和 `kern/schedule/sched_challenge_test.h`；
- 测试入口为 `void sched_challenge_test(struct sched_class *cls);`；
- 在 `kern/schedule/sched.c` 中包含测试头文件，并在 `sched_init()` 末尾调用 `sched_challenge_test(sched_class);`；
- **不使用编译宏**，每次 `make qemu` 启动时都执行当前调度类的测试；
- 不修改三个调度类的实现、`struct sched_class`、`struct run_queue`、`struct proc_struct`、框架其他函数、用户程序和系统调用。

测试在 `sched_init()` 中、`proc_init()` 之前执行，`current`、`idleproc`、`initproc` 可能为 NULL。测试使用局部 mock `proc_struct` 和局部 `run_queue`，不依赖这些全局进程；如果临时设置全局 `current`，测试结束后必须恢复。测试不调用真实的 `proc_run()`，不进行真实上下文切换，不使用 `panic`。输出统一使用明确前缀（如 `[SchedTest]`），避免与原有启动输出混淆。

**输出要求**：直接修改文件，实现测试代码和指标输出。本任务不要求运行 QEMU，也不要求 AI 在回答中汇总三种算法的结果；测试运行和人工比较由实验者完成。

**注意事项**：
- 测试入口只能使用传入的 `cls`，不得遍历或直接调用 `fifo_sched_class`、`sjf_sched_class`、`srtf_sched_class` 全部实例；切换 `sched_class` 后重新编译运行即可得到另一算法数据。
- mock 进程必须正确初始化 `state`、`pid`、`rq`、`run_link`、`sched_burst`、`sched_remaining`、`need_resched` 等字段。
- 模拟调度时必须维护 `rq->proc_num`、`proc->rq` 和 `need_resched`，不能只统计完成顺序。
- FIFO/SJF 按非抢占语义模拟，SRTF 按剩余时间递减和抢占语义模拟，不能混用。
- 测试可以按 `cls->name` 对当前算法的预期行为做断言，但不要在一次运行中测试多种算法。

[RELY]
```c
struct sched_class { const char *name; init; enqueue; dequeue; pick_next; proc_tick; };
struct run_queue { run_list; proc_num; max_time_slice; lab6_run_pool; };
struct proc_struct 相关字段：state、pid、runs、need_resched、rq、run_link、time_slice、sched_burst、sched_remaining；
PROC_RUNNABLE、current、MAX_TIME_SLICE、list_init()、list_next()、list_add_before()、list_del_init()、le2proc()、assert()、cprintf()
```
`sched_init()` 在 `proc_init()` 之前调用；测试入口接收当前 `sched_class`，一次只测试一种算法。

[GUARANTEE]
```c
// 新增 kern/schedule/sched_challenge_test.h / .c
void sched_challenge_test(struct sched_class *cls);

// 修改 kern/schedule/sched.c
void sched_init(void);   // 包含测试头文件，并在末尾调用 sched_challenge_test(sched_class);
```
允许增加只在本文件内部使用的 static 辅助函数、测试数据结构和 mock 进程初始化函数；不得改变现有调度接口和结构体定义。

[SPECIFICATION]

## 测试模型

测试使用**模拟时钟和 mock 进程**：每个 mock 进程包含 PID、到达时间、服务时间；服务时间同时写入 `sched_burst` 和 `sched_remaining`。测试推进时钟时按到达时间调用 `cls->enqueue()`，当前没有进程时调用 `cls->pick_next()` 并 `cls->dequeue()`，每个节拍调用 `cls->proc_tick()`；记录开始时间、完成时间和队列状态。FIFO/SJF 的当前进程运行到完成即可，SRTF 根据 `sched_remaining` 和 `need_resched` 模拟抢占。测试结束后恢复被修改的全局状态。

每个负载输出：
- 当前算法名 `cls->name`；
- 每个进程的到达时间、服务时间、开始时间、完成时间、等待时间、周转时间、响应时间；
- 当前算法的平均等待时间、平均周转时间、平均响应时间、吞吐量、上下文切换次数。

覆盖的测试条件：
1. **同时到达、服务时间不同**：例如到达时间均为 0，服务时间为 7、3、5、1；用于观察 FIFO 按入队顺序执行、SJF/SRTF 按最短服务时间或剩余时间选择。
2. **错峰到达、长作业先运行**：例如长作业在时间 0 到达、服务时间 8，短作业分别在时间 1、2 到达、服务时间 3、1；用于观察 FIFO/SJF 不抢占、SRTF 在短作业到达时抢占。
3. **服务时间相同**：多个进程的 `sched_burst`/`sched_remaining` 相同，检查选择结果是否保持入队顺序，避免实现依赖不稳定的比较顺序。
4. **单个进程和空闲区间**：只有一个进程时完整运行结束；运行队列为空时不错误地调用 `pick_next()`，后续进程到达后能够被正常调度。
5. **长作业与持续短作业混合**：一个长作业与多个陆续到达的短作业混合，观察 FIFO 的护航效应、SJF 的长作业饥饿风险，以及 SRTF 的抢占次数和上下文切换开销。
6. **边界情况**：
   - 服务时间为 1 的进程；
   - SRTF 的 `sched_remaining` 递减到 0 时是否设置 `need_resched`；
   - 进程完成后是否从队列移除、`proc->rq` 是否清空、`proc_num` 是否归零；
   - 同一进程不会被重复入队，`pick_next()` 不删除进程，`dequeue()` 正确删除节点。

**指标**：等待时间 = 完成时间 - 到达时间 - 服务时间；周转时间 = 完成时间 - 到达时间；响应时间 = 第一次开始运行时间 - 到达时间；吞吐量 = 完成进程数 / 模拟总时间；上下文切换次数 = 每次重新选择运行进程的次数。使用cprintf() 输出。

````
