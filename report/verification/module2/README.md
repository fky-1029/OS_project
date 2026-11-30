# Lab5 模块二验证证据

负责人：2413671-吕旭婧。代码基线：`cca2559f3a3231e1cccd75d34cd9b7f041a91d82`；开发分支：`module2/2413671-elf-loader`。本目录整理已经发生的验证，没有在整理报告时重新构建、运行 clean/grade 或生成新运行结论。

## 结论范围

八个模块二函数已实现，正式 proc.c 单文件编译通过。装载、进入 U 态、普通用户 exec 和等待回收经过独立副本验证。**正式整核最后一次仍因 `do_yield/do_kill` 未定义而链接失败；正式 do_exit 仍是占位，do_fork/copy_mm 尚未完成 Lab5 语义。这里不是全组通过证明。**

原始验证目录均位于 Windows 的 `D:\lvxujing\Download\CodexHomework\操作系统\lab5`，Ubuntu 目录位于 `/home/lvxujing/os-lab`：

| 代号 | 原 Windows 目录 | 原 Ubuntu 目录 | 本目录 |
|---|---|---|---|
| L | `verification-module2-20261130-01` | `lab5-module2-20261130-01` | `loader/` |
| E | `verification-module2-exec-20261130-02` | `lab5-module2-exec-20261130-02` | `exec/` |
| W | `verification-module2-wait-20261201-03` | `lab5-module2-wait-20261201-03` | `wait/` |

目录名反映创建轮次，不表示某个跨午夜测试的精确完成时间。日志按原字节复制，未修改 PASS、数量或错误文本。`MANIFEST.sha256` 记录本目录其他文件的 SHA-256。

## 每份证据说明

| 文件 | 可以核对的结论 |
|---|---|
| [当前源码哈希](current-source-sha256.txt) | 当前正式 proc.c 和有关公共文件的完整 SHA-256；正式 proc.c 应为 `41a33476b34d8e5f600e6c9999a8f050c9b8c5a5d0f7eddc97e83246bebd5f96`。 |
| [未改函数检查](source-checks-wait.json) | W 轮保存的检查结果：新增 do_wait 时没有改此前启动、装载和 exec 等函数体。哈希按当时函数抽取方式计算，不能与整个文件的哈希混用。 |
| [L 元数据](loader/verification-metadata.log) | GCC 15.1.0、binutils 2.45、GDB 16.3.90、make 4.3 和指定 QEMU 4.1.1；该轮正式 proc.c 哈希为 `b761d79d…`，不是最终文件。 |
| [L 单文件编译](loader/proc-build.log) | 装载轮正式 proc.c 的单独编译输出。 |
| [L 整核构建](loader/whole-build.log) | 最初整核链接缺 `do_execve/do_wait/do_yield/do_kill`，也保留了原有 testbss 故意越界的编译警告。 |
| [L 专项运行](loader/specialist-run-02.log) | 30 个 ELF 拒绝用例、264 个页面及 4 个堆分配失败位置、15 个工程 ELF 的内容/BSS/栈检查、页与堆对象平衡、首次 U 态 ecall，以及公共 exit_range 两个问题的复现。 |
| [hello ELF](loader/hello-elf.log)、[testbss ELF](loader/testbss-elf.log) | 实际工具链生成的 ELF 入口和段布局，支持“结合用户链接脚本处理合法 ELF”的说明。 |
| [E 元数据](exec/verification.json) | E 轮七个 case 的结果、正式 proc.c 哈希 `1c85d81a…`、测试替代范围。 |
| [E 单文件编译](exec/proc-build.log)、[E 整核构建](exec/whole-build.log) | 本轮单文件通过，整核仍缺 `do_wait/do_yield/do_kill`。 |
| [E case-1](exec/case-1-run-01.log)、[case-2](exec/case-2-run-01.log) | 默认 hello 与 TEST 指定 pgdir，经正式启动函数进入 U 态，确认 cause=8、SPP=0；观察范围是首次 ecall 附近。 |
| [E case-3](exec/case-3-run-01.log) | 无效输入、PTE 缺页和权限检查、快照 OOM 保留旧映像；SUM=0 跨页输入；模拟最后/共享引用处理。 |
| [E case-4](exec/case-4-run-01.log) | 原模块一 SYS_exec 分发，旧用户输入保存后替换映像，沿普通 Trap 返回路径运行新用户程序。 |
| [E case-5](exec/case-5-run-01.log) | 非法 SYS_exec 指针返回原用户程序。 |
| [E case-6](exec/case-6-run-01.log)、[case-7](exec/case-7-run-01.log) | 旧映像脱离后的截断 ELF、装载 OOM，调用退出桩而不返回失效用户代码。 |
| [链接符号](exec/linker-symbols.log) | pgdir 的 `_start` 是内核中的数据地址，`_size` 为 `A` 类绝对符号，取值作长度。 |
| [日志收集错误](exec/evidence-collection-error-01.log) | 原 FileNotFoundError、case-1 日志路径与后续 case 不同的原因，以及收集脚本的修正。不是操作系统运行崩溃。 |
| [W 元数据](wait/verification.json) | 最终源码哈希、真实成员状态、临时模型、两个验证 case 的总结。 |
| [W 单文件编译](wait/proc-build.log)、[W 正式整核构建](wait/whole-build.log) | 当前正式文件单独编译通过；正式整核只剩 `do_yield/do_kill` 未定义。 |
| [W case-1](wait/case-1-run-01.log) | 等待专项：14 次退出、14 次 PCB 回收和 14 次栈回收，睡眠/唤醒各 11 次，最后进程数 2。14 是进程数，不是测试用例数。每次回收检查了父子关系、哈希、全局链和计数。 |
| [W case-2](wait/case-2-run-01.log) | 实际 init_main/hello/模块一 SYS_exit/do_wait 的衔接，hello 打印完成后回收 1 个子进程，init 继续休眠；exit 和 fork 挂链由测试模型提供。 |

## 测试副本到底替代了什么

- **L：**在测试内核入口直接调用装载器，验证内容和清理，最后由测试入口调用 forkrets。系统调用观察器截获首次 ecall，不证明当时尚未实现的 kernel_execve 已接通。故障注入替换分配入口；复现 exit_range 时截获一次危险父目录释放，再安全回收。
- **E：**临时提供 do_wait/do_yield/do_kill 和 do_exit 钩子。系统调用观察器会转交原模块一分发器；额外用户程序 execinput 提供来自旧地址空间的跨页输入。case-3 的第二个 mm 持有者是引用计数模型，不是真实 fork。
- **W：**仅在验证副本中让 do_fork 的登记使用 set_links；没有实现用户 mm 复制。do_exit、kill、yield 是生命周期模型；调度观察器在特定位置注入退出或伪唤醒。真实 do_wait、schedule、wakeup_proc、Trap 和模块一分发器参与运行。case-1 将 init 线程入口转到专项测试，case-2 保留真实 init_main。

小型测试源码与准备脚本保留在 [harness/](harness/)：

| 文件 | 用途 |
|---|---|
| [loader-tests.inc](harness/loader-tests.inc)、[loader-prepare.py](harness/loader-prepare.py) | 审查 L 轮 30/264/4/15 的检查和测试入口。最终 loader-tests.inc 包含第二次补充的前置条件、非对齐和空段测试；原准备脚本对应最初建副本操作。 |
| [exec-tests.inc](harness/exec-tests.inc)、[exec-prepare.py](harness/exec-prepare.py)、[exec-run.py](harness/exec-run.py) | 审查 E 轮七个 case、替代的函数及原执行命令。case-1 原先手动构建，其余由 runner 执行。 |
| [wait-tests.inc](harness/wait-tests.inc)、[wait-prepare.py](harness/wait-prepare.py) | 审查等待模型、链表/哈希/计数/一次回收断言，以及真实启动 case。 |

这些脚本保留原始验证目录，用于复核测试方法，不是保证在最终工作区一键复现历史快照的脚本。重新运行需要先核对对应轮次源码哈希，在新的独立目录准备副本；本目录未打包整个测试树、obj/bin、ELF 产物、压缩源码包或大型反汇编文件。

## 原提示词与源码哈希

[prompts/index.json](prompts/index.json) 记录四阶段提示词的聊天来源、原消息标识和原文本哈希；[prompt.md](../../prompt.md#module2-prompts) 按发送顺序嵌入原文。独立文本文件保留原消息的转义字符和换行，不用此前经过排版整理的 request.txt 冒充逐字符原文。没有归档 AI 的私有推理，也没有编造补充对话。

当前正式代码与各轮快照的哈希不同是正常的：L 为 `b761d79d…`，E 为 `1c85d81a…`，W/当前为 `41a33476…`。本次只整理文档，正式源码未更改。

在仓库根目录可这样核对当前文件：

```powershell
Get-FileHash -Algorithm SHA256 -LiteralPath '.\code\kern\process\proc.c'
Get-Content -LiteralPath '.\report\verification\module2\current-source-sha256.txt'
```

<a id="screenshots"></a>

## 截图位置与回看命令

目前没有截图。本节只给待补位置，未创建任何不存在的图片链接。请在真实终端执行下面的日志回看命令后截图，图片标题写“历史隔离验证日志回看”，不要写“正式整核运行通过”。

先在 PowerShell 进入当前仓库：

```powershell
Set-Location -LiteralPath 'D:\lvxujing\Download\CodexHomework\操作系统\lab5\OS_project-lab5-module2'
```

**截图 1：放在报告模块二验证表后，展示装载与失败清理。**

```powershell
Write-Output 'L 轮：历史装载隔离验证日志回看'
Get-Content -LiteralPath '.\report\verification\module2\loader\specialist-run-02.log' | Select-String -Pattern '30 malformed|allocation rollback|real ELF|aggregate page|U-mode ecall'
```

**截图 2：接在截图 1 后，展示普通用户 exec 的真实返回路径。**

```powershell
Write-Output 'E 轮 case-4：历史用户 exec 隔离验证日志回看'
Get-Content -LiteralPath '.\report\verification\module2\exec\case-4-run-01.log' -Tail 8
```

**截图 3：接在截图 2 后，展示 wait 计数与 hello 输出。**

```powershell
Write-Output 'W 轮：历史等待及启动衔接隔离验证日志回看；fork/exit 为测试模型'
Get-Content -LiteralPath '.\report\verification\module2\wait\case-1-run-01.log' -Tail 8
Get-Content -LiteralPath '.\report\verification\module2\wait\case-2-run-01.log' -Tail 9
```

截图到位后再插入报告。若要查看正式链接失败，可运行：

```powershell
Get-Content -LiteralPath '.\report\verification\module2\wait\whole-build.log' -Tail 12
```
