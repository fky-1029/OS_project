# Challenge 1：实现其他基本调度算法

**负责人：** 2413406-黄婉文

## 算法选择

除RR/Stride之外，还有一些基本调度算法例如：FIFO（先进先出）、SJF / SRTF（最短执行时间优先 / 最短剩余时间优先）、静态优先级调度、HRRN（最高响应比优先）、Lottery（彩票调度）、MLFQ（多级反馈队列）等。本实验选择实现其中三个：

1. FIFO：把所有可运行进程按到达顺序排成队列，每次取队首进程运行，直到它主动阻塞或执行完毕。FIFO 适用于批处理、任务长度相近或对响应时间要求不高的场景，优点是实现简单、调度开销小、不会饿死进程；缺点是长作业使后续短作业的等待时间明显变长，而且对交互式进程的响应较差。

2. SJF：选择预计 CPU 执行时间最短的进程，并且进程一旦开始运行，就会一直运行到主动阻塞或执行结束。适用于作业执行时间可以预先估计或统计的批处理场景，理论上是非抢占式算法中平均等待时间最小的，能减少长作业对短作业的等待影响；缺点是需要提前知道或预测每个进程的服务时间，预测不准会导致调度效果下降，长作业还可能长期得不到调度而饥饿。代码需要为进程增加预计服务时间字段，pick_next 选择该值最小的进程，proc_tick 负责记录时间片。

3. SRTF：SJF 的抢占式版本，每次调度时比较所有可运行进程的剩余执行时间，选择剩余时间最短的进程运行；当新到达或刚被唤醒的进程剩余时间比当前进程更短时，系统会设置 need_resched，使当前进程在安全点被抢占。适用于短作业和长作业混合、需要较快响应短任务的场景，通常比 SJF 有更小的平均等待时间和平均响应时间；但需要持续维护和比较剩余时间，抢占会增加上下文切换开销，长作业同样可能饥饿。代码中需要为进程维护剩余服务时间，在 pick_next 中选择最小值，并通过 proc_tick 更新剩余时间以及在必要时触发重新调度。


## 提示词

提示词包含两份，第一份用于实现三种调度算法，第二份用于设计三种算法分别对应的测试用例，并定量分析各种调度算法在不同指标上的差异。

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

## 功能实现

### FIFO

新增 fifo_sched.c ，实现 sched_class 的五个接口，运行队列直接复用 run_list；enqueue 把进程加到队尾，pick_next 取队首，dequeue 删除节点，proc_tick 不主动设置 need_resched，保持非抢占式调度。

**需要实现/修改的函数/文件：**

```c
// 新增 kern/schedule/fifo_sched.c
static void fifo_init(struct run_queue *rq);
static void fifo_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void fifo_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *fifo_pick_next(struct run_queue *rq);
static void fifo_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class fifo_sched_class;   // name = "fifo_scheduler"

// 修改 kern/schedule/default_sched.h
extern struct sched_class fifo_sched_class;

// 修改 kern/schedule/sched.c
void sched_init(void);   // 测试 FIFO 时 sched_class = &fifo_sched_class;
```


### SJF

新增 sjf_sched.c，在进程控制块中增加 sched_burst 字段，并在 alloc_proc() 中初始化该字段；enqueue/dequeue 维护运行队列，pick_next 遍历队列选择 sched_burst 最小的进程，proc_tick 不主动抢占。

**需要实现/修改的函数/文件：**

```c
// 新增 kern/schedule/sjf_sched.c
static void sjf_init(struct run_queue *rq);
static void sjf_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void sjf_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *sjf_pick_next(struct run_queue *rq);
static void sjf_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class sjf_sched_class;   // name = "sjf_scheduler"

// 修改 kern/process/proc.h
struct proc_struct 

// 修改 kern/process/proc.c
static struct proc_struct *alloc_proc(void);   // 初始化 sched_burst

// 修改 kern/schedule/default_sched.h
extern struct sched_class sjf_sched_class;

// 修改 kern/schedule/sched.c
void sched_init(void);   // 测试 SJF 时 sched_class = &sjf_sched_class;
```


### SRTF

新增 srtf_sched.c，在进程控制块中增加 sched_remaining 字段并初始化；pick_next 选择剩余时间最小的进程，proc_tick 每拍递减当前进程的剩余时间，剩余时间为 0 或队列中出现剩余时间更短的进程时设置 need_resched，enqueue 时若新进程剩余时间更短也触发重新调度，从而实现抢占。

**需要实现/修改的函数/文件：**

```c
// 新增 kern/schedule/srtf_sched.c
static void srtf_init(struct run_queue *rq);
static void srtf_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void srtf_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *srtf_pick_next(struct run_queue *rq);
static void srtf_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class srtf_sched_class;   // name = "srtf_scheduler"

// 修改 kern/process/proc.h
struct proc_struct 

// 修改 kern/process/proc.c
static struct proc_struct *alloc_proc(void);   // 初始化 sched_burst、sched_remaining

// 修改 kern/schedule/default_sched.h
extern struct sched_class srtf_sched_class;

// 修改 kern/schedule/sched.c
void sched_init(void);   // 测试 SRTF 时 sched_class = &srtf_sched_class;
```

### 测试用例

测试用例包含以下情况：

1. 同时到达、不同服务时间：多个进程在同一时刻就绪、服务时间不同，观察 FIFO、SJF、SRTF 的选择顺序。
2. 错峰到达、长作业先运行：长作业先运行，短作业后到达，观察 FIFO、SJF 的非抢占行为和 SRTF 的抢占行为。
3. 服务时间相同：多个进程的服务时间或剩余时间相等，检查选择结果是否保持入队顺序。
4. 单进程和空闲区间：运行队列为空时不错误地选择进程；有单个进程时，它能够完整运行并结束。
5. 长作业与持续短作业混合：观察 FIFO 的护航效应、SJF 的长作业饥饿风险，以及 SRTF 的抢占次数和上下文切换开销。
6. 边界情况：进程的服务时间为 1；SRTF 的剩余时间减到 0 时是否设置 need_resched；进程完成后是否正确从队列中移除、清空 proc->rq 并更新 proc_num；进程不会重复入队；pick_next() 不删除节点；dequeue() 正确删除节点。
   
每组用例都会输出当前算法名、进程时间线，以及平均等待时间、平均周转时间、平均响应时间、吞吐量和上下文切换次数。

| 字段/指标 | 含义 |
|---|---|
| `algorithm` | 当前运行的调度算法名称 |
| `workload` | 当前共享测试负载的名称 |
| `pid` | 进程标识符 |
| `finished` | 已完成进程数/总进程数，用于判断所有进程是否完成 |
| `arrival` | 进程到达并进入就绪状态的时刻 |
| `burst` | 进程预计需要的服务时间（tick） |
| `start` | 进程第一次开始运行的时刻 |
| `finish` | 进程完成的时刻 |
| `wait` | 等待时间 = finish - arrival - burst，即进程在就绪队列中等待的总时间 |
| `turnaround` | 周转时间 = finish - arrival，即从到达到完成的全部时间 |
| `response` | 响应时间 = start - arrival，即从到达到第一次运行的时间 |
| `avg_wait` | 所有已完成进程等待时间的平均值 |
| `avg_turnaround` | 所有已完成进程周转时间的平均值 |
| `avg_response` | 所有已完成进程响应时间的平均值 |
| `throughput` | 吞吐量，输出为 完成进程数/总模拟tick数 |
| `context_switches` | 调度器重新选择运行进程的次数，包含正常调度和抢占切换 |
| `ticks` | 从开始模拟到全部进程完成的总模拟时间 |


## 测试与验证

sched_init() 末尾会通过 sched_challenge_test(sched_class) 对当前调度算法测试并输出结果，make qemu时自动执行。在 sched_init() 中让 sched_class 分别指向 fifo_sched_class、sjf_sched_class、srtf_sched_class，分别测试三种调度算法并记录指标输出，最后汇总并定量分析对比差异。

### 测试结果

经过测试，所有算法成功通过编译与测试验证。

fifo 输出如下：
![fifo](./images/fifo.png)

五组负载全部满足 finished=n/n、queue_check=PASS、order_check=PASS；同时到达负载中完成顺序为 1→2→3→4，平均等待、周转、响应时间分别为 8、12、8，上下文切换 4 次；错峰到达负载中完成顺序为 1→2→3，平均等待、周转、响应时间分别为 5、9、5，切换 3 次；长作业与短作业混合负载中长作业 P1 先执行，短作业 P2~P5 必须等它结束后才能运行，完成顺序为 1→2→3→4→5，平均等待时间升至 17，周转时间为 22，响应时间为 17。
结果说明 FIFO 严格按入队顺序调度、切换次数少，但长作业会造成明显的护航效应，使后续短作业等待时间大幅增加；原因是 pick_next 只取队首进程，新进程到达也不能中断当前进程。

sjf 输出如下：
![sjf](./images/sjf.png)

五组负载的 queue_check 和 order_check 全部通过；同时到达负载的平均等待、周转、响应时间分别降到 3、7、3，完成顺序变为按服务时间从短到长 4→2→3→1（P4=1、P2=3、P3=5、P1=7），说明已知服务时间时 SJF 能显著降低平均等待时间；错峰到达负载中完成顺序为 1→3→2，平均等待/周转/响应为 4/8/4，切换仍为 3 次；长短作业混合负载中短作业先执行，完成顺序为 2→3→4→5→1，平均等待/周转/响应降到 2/8/2。
这说明 SJF 在非抢占条件下能选择当前最短作业，相比 FIFO 明显减少短作业等待，但它不会打断正在运行的长作业：错峰负载中 P1 仍先运行到第 8 个 tick，短作业响应时间较高；长短混合负载中长作业 P1 要等待 8 个 tick 才能开始，如果短作业持续到达，长作业会一直得不到调度，这同样因为 sjf 属于非抢占式调度，新到达的更短作业必须等到下一个调度点才能生效。

srtf 输出如下：
![srtf](./images/srtf.png)

五组负载同样全部通过 queue_check 和 order_check；同时到达负载结果与 SJF 相同，平均等待、周转、响应为 3、7、3，切换 4 次；错峰到达负载中 SRTF 的平均等待降到 1、平均周转降到 5、平均响应为 0，完成顺序变为 3→2→1，上下文切换增至 5 次；长作业与短作业混合负载的结果为平均等待 2、平均周转 8、平均响应 2，切换 5 次，与 SJF 基本相同，说明当短作业已经在运行队列中且未出现新的更短进程时，SRTF 与 SJF 的选择结果一致。
可见 SRTF 的主要优势是在有短作业中途到达时能立即抢占长作业，显著改善短作业的等待时间和响应时间，但会带来更多上下文切换，并推迟长作业完成。

### 差异分析

| 测试负载 | 算法 | 平均等待 | 平均周转 | 平均响应 | 吞吐量（完成数/ticks） | 上下文切换 |
|---|---|---:|---:|---:|---:|---:|
| 同时到达、不同服务时间 | FIFO | 8 | 12 | 8 | 4/16 | 4 |
| 同时到达、不同服务时间 | SJF | 3 | 7 | 3 | 4/16 | 4 |
| 同时到达、不同服务时间 | SRTF | 3 | 7 | 3 | 4/16 | 4 |
| 错峰到达、长作业先运行 | FIFO | 5 | 9 | 5 | 3/12 | 3 |
| 错峰到达、长作业先运行 | SJF | 4 | 8 | 4 | 3/12 | 3 |
| 错峰到达、长作业先运行 | SRTF | 1 | 5 | 0 | 3/12 | 5 |
| 长作业与持续短作业混合 | FIFO | 17 | 22 | 17 | 5/28 | 5 |
| 长作业与持续短作业混合 | SJF | 2 | 8 | 2 | 5/28 | 5 |
| 长作业与持续短作业混合 | SRTF | 2 | 8 | 2 | 5/28 | 5 |

从上表可以看出，调度策略主要影响等待、周转、响应和上下文切换次数。FIFO 长作业先运行时短作业等待明显，长短混合负载平均等待达到 17，体现护航效应；SJF 每次选择 sched_burst 最短的进程，同时到达负载的平均等待从 8 降到 3，长短混合负载从 17 降到 2，但它不抢占当前运行的长作业，因此错峰负载中长作业仍先运行到完成，短作业响应较慢；SRTF 则会抢占当前进程，错峰负载中短作业到达后能抢占长作业，使平均等待从 4 降到 1、平均响应从 4 降到 0，代价是上下文切换从 3 增加到 5，长作业完成时间推迟。

结果证明，FIFO 适用于作业长度相近、对响应时间要求不高且希望调度开销小的批处理或简单系统，但不适合长作业先到达、短作业集中的场景；SJF 适用于作业执行时间可以事先估计、以降低平均等待时间为目标的批处理场景，但对持续到达的短作业较多的环境容易出现长作业饥饿；SRTF 适用于短作业和长作业混合、需要让短作业尽快响应、允许抢占式调度的分时或交互式场景，但需接受更多的上下文切换开销和长作业等待时间变长的风险。