# AI提示词

## 功能模块一：调度器框架准备、代码更新与理解

**负责人：** 2413406-黄婉文

```markdown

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
  
```