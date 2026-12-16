# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab 6: 进程调度 |
| **小组成员** | 2413406-黄婉文、2413396-范珂祎、2413671-吕旭婧 |
| **完成日期** | YYYY-MM-DD |

### 小组分工

练习如何分工？

| 成员 | 负责的练习/模块 |
|------|----------------|
| 2413406-黄婉文 | [练习或模块名称] |
| 2413396-范珂祎 | [练习或模块名称] |
| 2413671-吕旭婧 | [练习或模块名称] |

实验报告如何分工？

| 成员 | 负责的报告部分 |
|------|----------------|
| 2413406-黄婉文 | [练习或模块名称] |
| 2413396-范珂祎 | [练习或模块名称] |
| 2413671-吕旭婧 | [练习或模块名称] |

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
| 2413396-范珂祎 |Claude Code（终端 Agent） | Claude Fable 5 | |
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


### 功能模块二：Round Robin 调度算法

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



### Challenge 1：[Challenge标题]

**负责人：** [学号-姓名]

[按照Challenge的具体要求进行解答]

---


### Challenge 2：[Challenge标题]

**负责人：** [学号-姓名]

[按照Challenge的具体要求进行解答]

---



## 五、测试与验证

<!-- 根据该实验的具体情况，提供完整的测试运行截图，应包含：
- 编译及运行成功的输出（make qemu），可能有多个
- 测试通过的结果（make grade），只有一个
-->

**测试截图：**

![测试结果截图](./images/test_result.png)

---

## 六、实验总结与收获

### 对操作系统的理解

1. 列出你们认为本实验中重要的知识点，以及与对应的 OS 原理中的知识点，并简要说明二者的含义、关系和差异
2. 列出你们认为 OS 原理中很重要、但在本实验中没有对应上的知识点

### AI 协作开发的经验

[写出你们在与 AI 协作过程中实际收获的经验或者感悟]

---

