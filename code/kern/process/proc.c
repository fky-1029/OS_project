#include <proc.h>
#include <kmalloc.h>
#include <string.h>
#include <sync.h>
#include <pmm.h>
#include <error.h>
#include <sched.h>
#include <elf.h>
#include <vmm.h>
#include <trap.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <unistd.h>
#include <riscv.h>

/* ------------- process/thread mechanism design&implementation -------------
(an simplified Linux process/thread mechanism )
introduction:
  ucore implements a simple process/thread mechanism. process contains the independent memory sapce, at least one threads
for execution, the kernel data(for management), processor state (for context switch), files(in lab6), etc. ucore needs to
manage all these details efficiently. In ucore, a thread is just a special kind of process(share process's memory).
------------------------------
process state       :     meaning               -- reason
    PROC_UNINIT     :   uninitialized           -- alloc_proc
    PROC_SLEEPING   :   sleeping                -- try_free_pages, do_wait, do_sleep
    PROC_RUNNABLE   :   runnable(maybe running) -- proc_init, wakeup_proc,
    PROC_ZOMBIE     :   almost dead             -- do_exit

-----------------------------
process state changing:

  alloc_proc                                 RUNNING
      +                                   +--<----<--+
      +                                   + proc_run +
      V                                   +-->---->--+
PROC_UNINIT -- proc_init/wakeup_proc --> PROC_RUNNABLE -- try_free_pages/do_wait/do_sleep --> PROC_SLEEPING --
                                           A      +                                                           +
                                           |      +--- do_exit --> PROC_ZOMBIE                                +
                                           +                                                                  +
                                           -----------------------wakeup_proc----------------------------------
-----------------------------
process relations
parent:           proc->parent  (proc is children)
children:         proc->cptr    (proc is parent)
older sibling:    proc->optr    (proc is younger sibling)
younger sibling:  proc->yptr    (proc is older sibling)
-----------------------------
related syscall for process:
SYS_exit        : process exit,                           -->do_exit
SYS_fork        : create child process, dup mm            -->do_fork-->wakeup_proc
SYS_wait        : wait process                            -->do_wait
SYS_exec        : after fork, process execute a program   -->load a program and refresh the mm
SYS_clone       : create child thread                     -->do_fork-->wakeup_proc
SYS_yield       : process flag itself need resecheduling, -- proc->need_sched=1, then scheduler will rescheule this process
SYS_sleep       : process sleep                           -->do_sleep
SYS_kill        : kill process                            -->do_kill-->proc->flags |= PF_EXITING
                                                                 -->wakeup_proc-->do_wait-->do_exit
SYS_getpid      : get the process's pid

*/

// the process set's list
list_entry_t proc_list;

#define HASH_SHIFT 10
#define HASH_LIST_SIZE (1 << HASH_SHIFT)
#define pid_hashfn(x) (hash32(x, HASH_SHIFT))

// has list for process set based on pid
static list_entry_t hash_list[HASH_LIST_SIZE];

// idle proc
struct proc_struct *idleproc = NULL;
// init proc
struct proc_struct *initproc = NULL;
// current proc
struct proc_struct *current = NULL;

static int nr_process = 0;

void kernel_thread_entry(void);
void forkrets(struct trapframe *tf);
void switch_to(struct context *from, struct context *to);

static int setup_kstack(struct proc_struct *proc);
static void put_kstack(struct proc_struct *proc);
static int get_pid(void);
static void hash_proc(struct proc_struct *proc);
static void forkret(void);
static int user_main(void *arg);
static void set_links(struct proc_struct *proc);
static void remove_links(struct proc_struct *proc);
static void unhash_proc(struct proc_struct *proc);
static int setup_pgdir(struct mm_struct *mm);
static void put_pgdir(struct mm_struct *mm);
static void cow_check(void);

// init_main - the second kernel thread used to create user_main kernel threads
//lab5 function2 2413671 update init_main
static int
init_main(void *arg)
{
    (void)arg;
    int pid = kernel_thread(user_main, NULL, 0);
    if (pid <= 0)
    {
        panic("init_main: cannot create user_main: %d.\n", pid);
    }
    cprintf("init_main: created user_main, pid = %d.\n", pid);

    while(1)
    {
        int ret = do_wait(0, NULL);   // 等待子进程退出
        if (ret == 0)
        {
            // do_wait 返回 0 说明确实回收了一个子进程；
            // cptr 为空说明 init 已经没有剩余子进程
            if (current->cptr == NULL)
            {
                cprintf("all user-mode processes have quit.\n");
                cprintf("init check memory pass.\n");
            }
            continue;
        }

        if (ret != -E_BAD_PROC)
        {
            panic("init_main: wait failed: %d.\n", ret);
        }

        // 如果 do_wait 返回 -E_BAD_PROC，说明当前没有子进程需要等待，init 进程可以进入休眠状态
        bool intr_flag;
        local_intr_save(intr_flag);
        if (current->cptr == NULL)
        {
            current->state = PROC_SLEEPING;
            current->wait_state = WT_CHILD; // 设置等待状态为等待子进程
            schedule();
        }
        local_intr_restore(intr_flag);
    }
}

// alloc_proc - 分配 PCB 并置为安全空白状态，不分配内核栈或 PID，也不挂接链表
//lab5 function2 2413671 update alloc_proc
static struct proc_struct * alloc_proc(void)
{
    struct proc_struct *proc = kmalloc(sizeof(struct proc_struct));
    if (proc != NULL)
    {
        proc->state = PROC_UNINIT;
        proc->pid = -1;
        proc->runs = 0;
        proc->kstack = 0;
        proc->need_resched = 0;
        proc->parent = NULL;
        proc->mm = NULL;
        memset(&(proc->context), 0, sizeof(struct context));
        proc->tf = NULL;
        proc->pgdir = 0;
        proc->flags = 0;
        memset(proc->name, 0, sizeof(proc->name));
        list_init(&(proc->list_link));
        list_init(&(proc->hash_link));
        proc->exit_code = 0;    // 新增退出码
        proc->wait_state = 0;   // 新增等待状态
        proc->cptr = proc->yptr = proc->optr = NULL;    // 新增父子/兄弟关系指针
    }
    return proc;
}

// copy_thread - 在新线程内核栈顶构造 trapframe，并设置首次运行到 forkret 的上下文
static void
copy_thread(struct proc_struct *proc, uintptr_t esp, struct trapframe *tf)
{
    proc->tf = (struct trapframe *)(proc->kstack + KSTACKSIZE) - 1;
    if (tf != NULL)
    {
        *(proc->tf) = *tf;
    }
    else
    {
        memset(proc->tf, 0, sizeof(struct trapframe));
    }
    proc->tf->gpr.a0 = 0;
    proc->tf->gpr.sp = (esp == 0) ? (uintptr_t)proc->tf : esp;
    proc->context.ra = (uintptr_t)forkret;
    proc->context.sp = (uintptr_t)proc->tf;
}


//lab5 function3 2413396 update copy_mm & do_fork

// copy_mm - 决定子进程与父进程共享还是复制地址空间，并把页表根写入 proc->pgdir
//   oldmm == NULL      : 内核线程，无用户地址空间，直接沿用内核页表 boot_pgdir_pa
//   clone_flags 含 CLONE_VM : 线程共享父进程 mm，引用计数 +1
//   普通 fork           : mm_create + setup_pgdir + dup_mmap，通过 COW 共享用户页
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc)
{
    struct mm_struct *mm, *oldmm = current->mm;
    if (oldmm == NULL)
    {   // 内核线程，无用户地址空间，直接沿用内核页表 boot_pgdir_pa
        proc->mm = NULL;
        proc->pgdir = boot_pgdir_pa;
        return 0;
    }
    if (clone_flags & CLONE_VM)
    {   // 线程共享父进程 mm，引用计数 +1
        mm = oldmm;
        goto good_mm;
    }

    int ret = -E_NO_MEM;
    if ((mm = mm_create()) == NULL) // 分配 mm_struct
    {
        goto bad_mm;
    }
    if (setup_pgdir(mm) != 0)   // 分配页表
    {  
        goto bad_pgdir_cleanup_mm;
    }
    // 加锁以防止在复制地址空间时父进程的 mm 被修改
    lock_mm(oldmm);
    {   
        ret = dup_mmap(mm, oldmm);  // 复制父进程的虚拟内存区和页表到子进程的 mm
    }
    unlock_mm(oldmm);
    if (ret != 0)
    {
        goto bad_dup_cleanup_pgdir;
    }

good_mm:    // 成功创建或共享 mm，增加引用计数并设置 proc->mm 和 proc->pgdir
    mm_count_inc(mm);
    proc->mm = mm;
    proc->pgdir = PADDR(mm->pgdir);
    return 0;

bad_dup_cleanup_pgdir:  // 复制地址空间失败，清理 pgdir 和 mm
    exit_mmap(mm);
    put_pgdir(mm);
bad_pgdir_cleanup_mm:   // 清理页表失败，销毁 mm
    mm_destroy(mm);
bad_mm:
    return ret;
}

// do_fork - 创建新线程/进程：PCB、内核栈、地址空间、上下文、PID、登记和唤醒
//   lab5 更新点：用 set_links() 替代 list_add+nr_process++，把父子/兄弟关系一起挂好，
//   并断言父进程没有处于等待子进程的状态。
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf)
{
    int ret = -E_NO_FREE_PROC;
    struct proc_struct *proc;

    if (nr_process >= MAX_PROCESS)
    {
        goto fork_out;
    }
    ret = -E_NO_MEM;
    if ((proc = alloc_proc()) == NULL)  // 分配 PCB
    {   
        goto fork_out;
    }
    proc->parent = current;
    assert(current->wait_state == 0);

    if (setup_kstack(proc) != 0)    // 分配内核栈
    {
        goto bad_fork_cleanup_proc;
    }
    if (copy_mm(clone_flags, proc) != 0)    // 复制或共享地址空间
    {
        goto bad_fork_cleanup_kstack;
    }
    copy_thread(proc, stack, tf);   // 构造 trapframe 和上下文

    bool intr_flag;
    local_intr_save(intr_flag);
    {
        proc->pid = get_pid();
        hash_proc(proc);    // 把新进程挂到哈希链表
        set_links(proc);    // lab5 更新：挂接父子/兄弟关系
    }
    local_intr_restore(intr_flag);

    wakeup_proc(proc);
    ret = proc->pid;

fork_out:
    return ret;

bad_fork_cleanup_kstack:
    put_kstack(proc);
bad_fork_cleanup_proc:
    kfree(proc);
    goto fork_out;
}

// kernel_thread - 把 fn(arg) 包装成新线程，构造首次从 kernel_thread_entry 执行的 trapframe
//lab5 function2 2413671 update kernel_thread
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags)
{
    struct trapframe tf;
    memset(&tf, 0, sizeof(struct trapframe));
    tf.gpr.s0 = (uintptr_t)fn;    // fn 是新内核线程要执行的函数入口
    tf.gpr.s1 = (uintptr_t)arg;    // arg 是传递给新内核线程的参数
    tf.gpr.ra = (uintptr_t)kernel_thread_entry;
    tf.status = (read_csr(sstatus) | SSTATUS_SPP | SSTATUS_SPIE) & ~SSTATUS_SIE;
    tf.epc = (uintptr_t)kernel_thread_entry;
    return do_fork(clone_flags | CLONE_VM, 0, &tf);  // lab5 更新：内核线程共享父进程的 mm
}

// proc_init - 初始化进程管理全局结构，创建 idleproc 和 initproc
void proc_init(void)
{
    int i;

    list_init(&proc_list);
    for (i = 0; i < HASH_LIST_SIZE; i++)
    {
        list_init(hash_list + i);
    }

    if ((idleproc = alloc_proc()) == NULL)
    {
        panic("cannot alloc idleproc.\n");
    }
    idleproc->pid = 0;
    idleproc->state = PROC_RUNNABLE;
    idleproc->kstack = (uintptr_t)bootstack;
    idleproc->need_resched = 1;
    idleproc->parent = NULL;
    idleproc->mm = NULL;
    idleproc->pgdir = boot_pgdir_pa;
    set_proc_name(idleproc, "idle");
    nr_process++;
    current = idleproc;

    int pid = kernel_thread(init_main, "Hello world!!", 0);
    if (pid <= 0)
    {
        panic("create init_main failed.\n");
    }
    initproc = find_proc(pid);
    if (initproc == NULL)
    {
        panic("find initproc failed.\n");
    }
    set_proc_name(initproc, "init");

    assert(idleproc != NULL && idleproc->pid == 0);
    assert(initproc != NULL && initproc->pid == 1);
    cow_check();
}


// cpu_idle - at the end of kern_init, the kernel will go to cpu_idle, and the
// idle process will wait until a runnable process needs to be rescheduled.
void cpu_idle(void)
{
    while (1)
    {
        if (current->need_resched)
        {
            schedule();
        }
    }
}

// proc_run - make process "proc" running on cpu
void proc_run(struct proc_struct *proc)
{
    if (proc != current)
    {
        bool intr_flag;
        struct proc_struct *prev = current, *next = proc;
        local_intr_save(intr_flag);
        {
            current = proc;
            write_csr(satp, ((uintptr_t)SATP_MODE_SV39 << 60) | (next->pgdir >> RISCV_PGSHIFT));
            flush_tlb();
            switch_to(&(prev->context), &(next->context));
        }
        local_intr_restore(intr_flag);
    }
}

//lab5 function2 2413671 update alloc_proc: see the original definition above


// set_proc_name - set the name of proc
char * set_proc_name(struct proc_struct *proc, const char *name)
{
    memset(proc->name, 0, sizeof(proc->name));
    return memcpy(proc->name, name, PROC_NAME_LEN);
}

// get_proc_name - get the name of proc
char * get_proc_name(struct proc_struct *proc)
{
    static char name[PROC_NAME_LEN + 1];
    memset(name, 0, sizeof(name));
    return memcpy(name, proc->name, PROC_NAME_LEN);
}

// set_links - set the relation links of process
// 设置 proc 的父子/兄弟关系，并把 proc 挂到全局进程链表中
static void
set_links(struct proc_struct *proc)
{
    list_add(&proc_list, &(proc->list_link));
    proc->yptr = NULL;      // 当前进程没有更年轻的兄弟进程
    // 如果当前进程的父进程有更年轻的子进程，则把当前进程挂到父进程的最年轻子进程的后面
    if ((proc->optr = proc->parent->cptr) != NULL)
    {   
        proc->optr->yptr = proc;
    }
    proc->parent->cptr = proc;  // 当前进程成为父进程的最年轻的子进程
    nr_process++;
}

// remove_links - clean the relation links of process
static void remove_links(struct proc_struct *proc)
{
    list_del(&(proc->list_link));
    // 把自己的年轻兄弟进程挂到自己的老兄弟进程后面
    if (proc->optr != NULL)
    {
        proc->optr->yptr = proc->yptr;
    }
    // 让年轻兄弟的老兄弟指向自己的老兄弟，没有更年期兄弟就让父进程的最年轻子进程指向自己的老兄弟
    if (proc->yptr != NULL)
    {
        proc->yptr->optr = proc->optr;
    }
    else
    {
        proc->parent->cptr = proc->optr;
    }
    nr_process--;
}

// get_pid - alloc a unique pid for process
static int get_pid(void)
{
    static_assert(MAX_PID > MAX_PROCESS);
    struct proc_struct *proc;
    list_entry_t *list = &proc_list, *le;
    static int next_safe = MAX_PID, last_pid = MAX_PID;
    if (++last_pid >= MAX_PID)
    {
        last_pid = 1;
        goto inside;
    }
    if (last_pid >= next_safe)
    {
    inside:
        next_safe = MAX_PID;
    repeat:
        le = list;
        while ((le = list_next(le)) != list)
        {
            proc = le2proc(le, list_link);
            if (proc->pid == last_pid)
            {
                if (++last_pid >= next_safe)
                {
                    if (last_pid >= MAX_PID)
                    {
                        last_pid = 1;
                    }
                    next_safe = MAX_PID;
                    goto repeat;
                }
            }
            else if (proc->pid > last_pid && next_safe > proc->pid)
            {
                next_safe = proc->pid;
            }
        }
    }
    return last_pid;
}


// forkret -- the first kernel entry point of a new thread/process
// NOTE: the addr of forkret is setted in copy_thread function
//       after switch_to, the current proc will execute here.
static void forkret(void)
{
    forkrets(current->tf);
}

// hash_proc - add proc into proc hash_list
static void hash_proc(struct proc_struct *proc)
{
    list_add(hash_list + pid_hashfn(proc->pid), &(proc->hash_link));
}

// unhash_proc - delete proc from proc hash_list
static void unhash_proc(struct proc_struct *proc)
{
    list_del(&(proc->hash_link));
}

// find_proc - find proc frome proc hash_list according to pid
struct proc_struct * find_proc(int pid)
{
    if (0 < pid && pid < MAX_PID)
    {
        list_entry_t *list = hash_list + pid_hashfn(pid), *le = list;
        while ((le = list_next(le)) != list)
        {
            struct proc_struct *proc = le2proc(le, hash_link);
            if (proc->pid == pid)
            {
                return proc;
            }
        }
    }
    return NULL;
}

//lab5 function2 2413671 update kernel_thread: see the original definition above


// setup_kstack - alloc pages with size KSTACKPAGE as process kernel stack
static int
setup_kstack(struct proc_struct *proc)
{
    struct Page *page = alloc_pages(KSTACKPAGE);
    if (page != NULL)
    {
        proc->kstack = (uintptr_t)page2kva(page);
        return 0;
    }
    return -E_NO_MEM;
}

// put_kstack - free the memory space of process kernel stack
static void put_kstack(struct proc_struct *proc)
{
    free_pages(kva2page((void *)(proc->kstack)), KSTACKPAGE);
}

// setup_pgdir - alloc one page as PDT
static int setup_pgdir(struct mm_struct *mm)
{   // 分配一页作为页目录表(PDT)，并把内核的页表内容复制到新页目录中
    struct Page *page;
    if ((page = alloc_page()) == NULL)
    {
        return -E_NO_MEM;
    }
    pde_t *pgdir = page2kva(page);
    memcpy(pgdir, boot_pgdir_va, PGSIZE);   // 复制内核页表内容到新页目录

    mm->pgdir = pgdir;
    return 0;
}

// put_pgdir - free the memory space of PDT
static void
put_pgdir(struct mm_struct *mm)
{
    free_page(kva2page(mm->pgdir));
}


//lab5 function2 2413671 load_icode

// 辅助函数：读取 ELF 文件中的程序头表项
static void icode_phdr(const unsigned char *binary, const struct elfhdr *elf,
           size_t index, struct proghdr *ph)
{
    memcpy(ph, binary + elf->e_phoff + index * sizeof(*ph), sizeof(*ph));
}

// 辅助函数：根据 ELF 文件的段标志计算虚拟内存区域的访问权限
static uint32_t icode_vm_flags(uint32_t flags)
{
    uint32_t vm_flags = 0;
    if (flags & ELF_PF_R) vm_flags |= VM_READ;
    // Sv39 cannot encode a writable leaf without read permission.
    if (flags & ELF_PF_W) vm_flags |= VM_READ | VM_WRITE;
    if (flags & ELF_PF_X) vm_flags |= VM_EXEC;
    return vm_flags;
}

// 辅助函数：在进程的地址空间中映射一个虚拟内存区域
static int icode_map_region(struct mm_struct *mm, uintptr_t start, uintptr_t end,
                 uint32_t vm_flags, uintptr_t first_page)
{
    int ret = mm_map(mm, start, end - start, vm_flags, NULL);
    if (ret != 0)
    {
        return ret;
    }
    uint32_t perm = PTE_U;
    if (vm_flags & VM_READ) perm |= PTE_R;
    if (vm_flags & VM_WRITE) perm |= PTE_W;
    if (vm_flags & VM_EXEC) perm |= PTE_X;
    // A PF_* == 0 segment is inaccessible to U mode. Use a supervisor-only
    // read leaf rather than an invalid Sv39 leaf with R=W=X=0.
    if (!(perm & (PTE_R | PTE_W | PTE_X))) perm = PTE_R;
    for (uintptr_t addr = first_page; addr < end; addr += PGSIZE)
    {
        struct Page *page = pgdir_alloc_page(mm->pgdir, addr, perm);
        if (page == NULL)
        {
            return -E_NO_MEM;
        }
        memset(page2kva(page), 0, PGSIZE);
    }
    return 0;
}

// 辅助函数：释放用户内存管理结构
static void icode_discard_mm(struct mm_struct *mm)
{
    assert(mm_count(mm) == 0);
    if (mm->pgdir != NULL)
    {
        list_entry_t *le = &mm->mmap_list;
        while ((le = list_next(le)) != &mm->mmap_list)
        {
            struct vma_struct *vma = le2vma(le, list_link);
            unmap_range(mm->pgdir, vma->vm_start, vma->vm_end);
        }
        for (size_t i = PDX1(USERBASE); i <= PDX1(USERTOP - 1); i++)
        {
            assert(boot_pgdir_va[i] == 0);
            pde_t root = mm->pgdir[i];
            if (!(root & PTE_V)) continue;
            pde_t *pd = page2kva(pde2page(root));
            for (size_t j = 0; j < NPDEENTRY; j++)
            {
                if (!(pd[j] & PTE_V)) continue;
                pte_t *pt = page2kva(pde2page(pd[j]));
                for (size_t k = 0; k < NPTEENTRY; k++) assert(pt[k] == 0);
                free_page(pde2page(pd[j]));
                pd[j] = 0;
            }
            free_page(pde2page(root));
            mm->pgdir[i] = 0;
        }
        put_pgdir(mm);
    }
    mm_destroy(mm);
}

// load_icode 负责加载用户程序的 ELF 文件到当前进程的地址空间中，并设置好初始的栈和入口点
// 检查 ELF 文件的有效性，分配和映射所需的内存区域，并将程序段加载到内存中
// 如果在加载过程中出现错误，则清理已经分配的资源并返回相应的错误码。
static int load_icode(unsigned char *binary, size_t size)
{
    // 检查当前进程是否有效
    if (current == NULL || current->mm != NULL || current->tf == NULL || current->pgdir != boot_pgdir_pa ||
        (read_csr(satp) & SATP64_PPN) != (boot_pgdir_pa >> RISCV_PGSHIFT))
    {
        return -E_INVAL;
    }
    if (binary == NULL || size < sizeof(struct elfhdr) || size > ~(uintptr_t)0 - (uintptr_t)binary)
    {
        return -E_INVAL_ELF;
    }

    struct elfhdr elf;  // 存储 ELF 文件头信息
    memcpy(&elf, binary, sizeof(elf));  // 复制 ELF 文件头到本地变量 elf 中
    // 检查 ELF 文件头的有效性，包括魔数、类型、机器类型、版本、程序头表大小和数量等
    if (elf.e_magic != ELF_MAGIC || elf.e_elf[0] != 2 || elf.e_elf[1] != 1 ||
        elf.e_elf[2] != 1 || elf.e_type != 2 || elf.e_machine != 243 ||
        elf.e_version != 1 || elf.e_ehsize != sizeof(elf) ||
        elf.e_phentsize != sizeof(struct proghdr) || elf.e_phnum == 0 ||
        elf.e_phoff > size ||
        elf.e_phnum > (size - elf.e_phoff) / sizeof(struct proghdr))
    {
        return -E_INVAL_ELF;
    }

    const uintptr_t stack_bottom = USTACKTOP - USTACKSIZE;
    uintptr_t first = stack_bottom;
    bool entry_ok = 0;
    // 遍历 ELF 文件的程序头表，检查每个程序段的有效性，并记录第一个需要映射的虚拟地址
    for (size_t i = 0; i < elf.e_phnum; i++)
    {
        struct proghdr ph;
        icode_phdr(binary, &elf, i, &ph);   // 读取第 i 个程序头表项到 ph 中
        // 检查程序段类型是否为 PT_LOAD，如果是 PT_DYNAMIC 或 PT_INTERP，则返回错误
        if (ph.p_type == 3 || ph.p_type == 2) return -E_INVAL_ELF;
        if (ph.p_type != ELF_PT_LOAD) continue;
        if (ph.p_filesz > ph.p_memsz || ph.p_offset > size || ph.p_filesz > size - ph.p_offset)
        {
            return -E_INVAL_ELF;
        }
        if (ph.p_memsz == 0) continue;
        // 检查程序段的虚拟地址、大小和对齐方式是否有效，确保不会与栈区域冲突
        if (ph.p_va < USERBASE || ph.p_va >= stack_bottom ||
            ph.p_memsz > stack_bottom - ph.p_va ||
            (ph.p_align > 1 && ((ph.p_align & (ph.p_align - 1)) != 0 ||
              (ph.p_va & (ph.p_align - 1)) != (ph.p_offset & (ph.p_align - 1)))))
        {
            return -E_INVAL_ELF;
        }
        // 检查程序段是否包含入口点，如果包含则设置 entry_ok 为 true
        uintptr_t end = ph.p_va + ph.p_memsz;
        if ((ph.p_flags & ELF_PF_X) && ph.p_va <= elf.e_entry && elf.e_entry < end)
        {
            entry_ok = 1;
        }
        // 检查当前程序段是否与之前的程序段有重叠，如果有重叠则返回错误
        for (size_t j = 0; j < i; j++)
        {
            struct proghdr prev;
            icode_phdr(binary, &elf, j, &prev);
            if (prev.p_type == ELF_PT_LOAD && prev.p_memsz != 0 &&
                ph.p_va < prev.p_va + prev.p_memsz && prev.p_va < end)
            {
                return -E_INVAL_ELF;
            }
        }
        // 记录第一个需要映射的虚拟地址
        uintptr_t start = ROUNDDOWN(ph.p_va, PGSIZE);
        if (start < first) first = start;
    }
    if (!entry_ok) return -E_INVAL_ELF;
    // 检查 boot_pgdir_va 中用户地址空间的页表项是否为空，确保没有冲突
    for (size_t i = PDX1(USERBASE); i <= PDX1(USERTOP - 1); i++)
    {
        if (boot_pgdir_va[i] != 0) return -E_INVAL;
    }

    int ret = -E_NO_MEM;
    struct mm_struct *mm = mm_create();
    if (mm == NULL) return ret;
    if ((ret = setup_pgdir(mm)) != 0) goto bad_mm;

    // 遍历所有程序段，将它们映射到用户地址空间中
    for (uintptr_t addr = first; addr < stack_bottom; )
    {
        uintptr_t next = stack_bottom;
        uint32_t flags = 0;
        bool covered = 0;
        for (size_t i = 0; i < elf.e_phnum; i++)
        {   // 遍历每个程序头表项，检查其是否覆盖当前地址 addr，如果覆盖则更新 next 和 flags
            struct proghdr ph;
            icode_phdr(binary, &elf, i, &ph);
            if (ph.p_type != ELF_PT_LOAD || ph.p_memsz == 0) continue;
            uintptr_t start = ROUNDDOWN(ph.p_va, PGSIZE);
            uintptr_t end = ROUNDUP(ph.p_va + ph.p_memsz, PGSIZE);
            if (start <= addr && addr < end)
            {
                covered = 1;
                flags |= icode_vm_flags(ph.p_flags);
                if (end < next) next = end;
            }
            else if (addr < start && start < next) next = start;
        }
        // 如果当前地址 addr 没有被任何程序段覆盖，则返回错误
        if (covered && (ret = icode_map_region(mm, addr, next, flags, addr)) != 0)
        {
            goto bad_mm;
        }
        addr = next;
    }
    // 对于每个程序头表项，加载其内容到对应的虚拟地址空间中
    for (size_t i = 0; i < elf.e_phnum; i++)
    {
        struct proghdr ph;
        icode_phdr(binary, &elf, i, &ph);
        if (ph.p_type != ELF_PT_LOAD) continue;
        for (size_t off = 0; off < ph.p_filesz; )
        {
            uintptr_t addr = ph.p_va + off;
            size_t count = PGSIZE - PGOFF(addr);
            if (count > ph.p_filesz - off) count = ph.p_filesz - off;
            struct Page *page = get_page(mm->pgdir, addr, NULL);
            assert(page != NULL);
            memcpy((char *)page2kva(page) + PGOFF(addr), binary + ph.p_offset + off, count);
            off += count;
        }
    }
    // 为用户栈分配内存
    ret = icode_map_region(mm, stack_bottom, USTACKTOP, VM_READ | VM_WRITE | VM_STACK, stack_bottom + PGSIZE);
    if (ret != 0) goto bad_mm;

    struct trapframe tf;
    memset(&tf, 0, sizeof(tf));
    tf.epc = elf.e_entry;   // 设置程序入口点
    tf.gpr.sp = USTACKTOP & ~(uintptr_t)15; // 设置栈指针，确保对齐到 16 字节边界
    tf.status = (read_csr(sstatus) | SSTATUS_SPIE) & ~(SSTATUS_SPP | SSTATUS_SIE);  // 设置状态寄存器
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        mm_count_inc(mm);   // 增加 mm 的引用计数，确保在切换页表时不会被释放
        current->mm = mm;   // 设置当前进程的 mm 为新创建的 mm
        current->pgdir = PADDR(mm->pgdir);
        *current->tf = tf;
        asm volatile("" ::: "memory");
        lsatp(current->pgdir);
        flush_tlb();
        asm volatile("fence.i" ::: "memory");
    }
    local_intr_restore(intr_flag);
    return 0;

bad_mm:
    icode_discard_mm(mm);
    return ret;
}

//lab5 function2 2413671 do_execve
#define EXEC_NAME_MAX 256
#define EXEC_IMAGE_MAX (4 * 1024 * 1024)

// 辅助函数：从用户空间复制数据到内核空间，确保源地址和长度合法
static bool exec_copy_user(struct mm_struct *mm, void *dst, const void *src, size_t len)
{
    uintptr_t addr = (uintptr_t)src;
    if (len > ~(uintptr_t)0 - addr || !user_mem_check(mm, addr, len, 0))
    {
        return 0;
    }
    while (len != 0)
    {
        pte_t *pte = get_pte(mm->pgdir, addr, 0);
        if (pte == NULL || (*pte & (PTE_V | PTE_U | PTE_R)) != (PTE_V | PTE_U | PTE_R))
        {
            return 0;
        }
        size_t count = PGSIZE - PGOFF(addr);
        if (count > len) count = len;
        memcpy(dst, (char *)page2kva(pte2page(*pte)) + PGOFF(addr), count);
        dst = (char *)dst + count;
        addr += count;
        len -= count;
    }
    return 1;
}

// do_execve - 执行用户程序：检查参数、保存旧地址空间、加载新程序、切换页表和 trapframe
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size)
{
    if (current == NULL || current->tf == NULL || name == NULL || len == 0 ||
        binary == NULL || size == 0)
    {
        return -E_INVAL;
    }
    if (len > EXEC_NAME_MAX || size > EXEC_IMAGE_MAX) return -E_TOO_BIG;
    if (size < sizeof(struct elfhdr)) return -E_INVAL_ELF;
    if (len > ~(uintptr_t)0 - (uintptr_t)name || size > ~(uintptr_t)0 - (uintptr_t)binary)
    {
        return -E_INVAL;
    }
    
    struct mm_struct *old_mm = current->mm;
    char local_name[EXEC_NAME_MAX + 1];
    memset(local_name, 0, sizeof(local_name));  
    struct Page *snapshot = NULL;
    size_t snapshot_pages = 0;
    int ret = -E_INVAL;
    // 当前进程没有用户地址空间，说明是内核线程，直接从用户空间复制 name 和 binary 到内核空间
    if (old_mm == NULL)    
    {
        // 检查用户空间的 name 和 binary 是否可访问，如果不可访问则返回错误
        if (!user_mem_check(NULL, (uintptr_t)name, len, 0) ||
            !user_mem_check(NULL, (uintptr_t)binary, size, 0)) return ret;
        memcpy(local_name, name, len);  // 复制用户空间的 name 到内核空间的 local_name
    }
    else    // 当前进程有用户地址空间，需要保存旧地址空间并切换到内核页表
    {
        if (old_mm->pgdir == NULL || mm_count(old_mm) <= 0) return ret;
        lock_mm(old_mm);    // 加锁以防止在复制用户空间时旧地址空间被修改
        if (!exec_copy_user(old_mm, local_name, name, len) ||
            !user_mem_check(old_mm, (uintptr_t)binary, size, 0)) goto bad_input;
        // 保存旧地址空间的快照，以便在需要时恢复
        snapshot_pages = ROUNDUP(size, PGSIZE) / PGSIZE;
        snapshot = alloc_pages(snapshot_pages);
        if (snapshot == NULL)   // 分配快照内存失败，返回错误
        {
            ret = -E_NO_MEM;
            goto bad_input;
        }
        if (!exec_copy_user(old_mm, page2kva(snapshot), binary, size)) goto bad_input;
        binary = page2kva(snapshot);    // 将 binary 指向快照内存
        unlock_mm(old_mm);
        
        bool intr_flag, release_mm;
        local_intr_save(intr_flag);
        {   // 切换到内核页表
            lsatp(boot_pgdir_pa);
            flush_tlb();
            current->pgdir = boot_pgdir_pa;
            current->mm = NULL;
            release_mm = mm_count_dec(old_mm) == 0;
        }
        local_intr_restore(intr_flag);
        if (release_mm) icode_discard_mm(old_mm);
    }

    ret = load_icode(binary, size); // 加载新程序到当前进程的地址空间中
    if (snapshot != NULL) free_pages(snapshot, snapshot_pages);
    if (ret != 0)   // 如果加载新程序失败，则恢复旧地址空间并返回错误
    {
        if (old_mm != NULL)
        {
            do_exit(ret);
            panic("do_execve: do_exit returned after image loss.\n");
        }
        return ret;
    }
    set_proc_name(current, local_name);
    return 0;

bad_input:
    unlock_mm(old_mm);
    if (snapshot != NULL) free_pages(snapshot, snapshot_pages);
    return ret; // No address-space or trapframe changes before this point.
}

// cow_check - 内核态 COW 自检：共享、写复制、最后一个映射恢复可写
static void
cow_check(void)
{
    struct mm_struct *from = mm_create();
    struct mm_struct *to = mm_create();
    assert(from != NULL && to != NULL);
    assert(setup_pgdir(from) == 0);
    assert(setup_pgdir(to) == 0);
    assert(mm_map(from, USERBASE, PGSIZE, VM_READ | VM_WRITE, NULL) == 0);
    assert(mm_map(to, USERBASE, PGSIZE, VM_READ | VM_WRITE, NULL) == 0);

    struct Page *page = alloc_page();
    assert(page != NULL);
    memset(page2kva(page), 0x5a, PGSIZE);
    assert(page_insert(from->pgdir, page, USERBASE, PTE_U | PTE_R | PTE_W) == 0);
    assert(copy_range(to->pgdir, from->pgdir, USERBASE, USERBASE + PGSIZE, 1) == 0);

    pte_t *fpte = get_pte(from->pgdir, USERBASE, 0);
    pte_t *tpte = get_pte(to->pgdir, USERBASE, 0);
    assert(fpte != NULL && tpte != NULL);
    assert((*fpte & (PTE_W | PTE_COW)) == PTE_COW);
    assert((*tpte & (PTE_W | PTE_COW)) == PTE_COW);
    assert(page_ref(page) == 2);

    assert(do_pgfault(to, CAUSE_STORE_PAGE_FAULT, USERBASE) == 0);
    tpte = get_pte(to->pgdir, USERBASE, 0);
    assert(tpte != NULL && (*tpte & PTE_W) && !(*tpte & PTE_COW));
    assert(page_ref(page) == 1);

    assert(do_pgfault(from, CAUSE_STORE_PAGE_FAULT, USERBASE) == 0);
    fpte = get_pte(from->pgdir, USERBASE, 0);
    assert(fpte != NULL && (*fpte & PTE_W) && !(*fpte & PTE_COW));
    assert(page_ref(page) == 1);

    exit_mmap(to);
    put_pgdir(to);
    mm_destroy(to);
    exit_mmap(from);
    put_pgdir(from);
    mm_destroy(from);
    assert(page_ref(page) == 0);

    cprintf("cow_check() succeeded!\n");
}

//lab5 function2 2413671 do_wait
// 存储子进程退出码到用户空间，返回 1 表示成功，0 表示失败
static bool wait_store_exit_code(struct mm_struct *mm, int *store, int code)
{
    uintptr_t addr = (uintptr_t)store;
    if (sizeof(code) > ~(uintptr_t)0 - addr || !user_mem_check(mm, addr, sizeof(code), 1)) return 0;
    if (mm == NULL)
    {
        // 如果是内核空间，则直接将退出码存储到内核空间的 store 中
        memcpy(store, &code, sizeof(code));
        return 1;
    }
    // 如果是用户空间，则需要将退出码拷贝到用户空间
    void *dest[2];
    size_t lengths[2], parts = 0, left = sizeof(code);
    while (left != 0)
    {   // 遍历用户空间的页表，找到对应的物理页并计算每页的拷贝长度
        pte_t *pte = get_pte(mm->pgdir, addr, 0);
        uint32_t required = PTE_V | PTE_U | PTE_R;
        if (pte == NULL || (*pte & required) != required) return 0;
        if (!(*pte & PTE_W))
        {
            if (!(*pte & PTE_COW)) return 0;
            if (do_pgfault(mm, CAUSE_STORE_PAGE_FAULT, addr) != 0) return 0;
            pte = get_pte(mm->pgdir, addr, 0);
            if (pte == NULL || !(*pte & PTE_W)) return 0;
        }
        assert(parts < 2);
        size_t count = PGSIZE - PGOFF(addr);
        if (count > left) count = left;
        dest[parts] = (char *)page2kva(pte2page(*pte)) + PGOFF(addr);
        lengths[parts++] = count;
        addr += count;
        left -= count;
    }
    const char *src = (const char *)&code;
    for (size_t i = 0; i < parts; i++)
    {   
        memcpy(dest[i], src, lengths[i]);
        src += lengths[i];
    }
    return 1;
}

// do_wait - 等待子进程退出：查找僵尸子进程、回收资源、返回退出码
int do_wait(int pid, int *code_store)
{
    if (current == NULL || pid < 0 || pid >= MAX_PID) return -E_BAD_PROC;
    for (;;)
    {
        bool intr_flag;
        local_intr_save(intr_flag);
        if (current->flags & PF_EXITING)   // 如果当前进程已经被杀死，直接返回 -E_KILLED
        {
            bool protected = current == idleproc || current == initproc;
            local_intr_restore(intr_flag);
            // 如果当前进程是 idleproc 或 initproc，则不能被杀死
            if (protected) return -E_KILLED;
            do_exit(-E_KILLED);
            panic("do_wait: do_exit returned for a killed waiter.\n");
        }
        struct proc_struct *child = NULL;
        bool has_child = 0;
        if (pid != 0)
        {   // 如果指定了 pid，则只查找该 pid 对应的子进程
            struct proc_struct *proc = find_proc(pid);
            if (proc != NULL && proc->parent == current)
            {
                has_child = 1;
                if (proc->state == PROC_ZOMBIE) child = proc;  
            }
        }
        else
        {   // 如果 pid 为 0，则查找所有子进程
            for (struct proc_struct *proc = current->cptr; proc != NULL; proc = proc->optr)
            {
                has_child = 1;
                if (proc->state == PROC_ZOMBIE)
                {
                    child = proc;
                    break;
                }
            }
        }
        if (child != NULL)  // 如果找到了僵尸子进程，则回收它的资源并返回
        {
            // 回收子进程的资源，包括释放内核栈、释放进程结构体等
            assert(child != idleproc && child != initproc);
            assert(child->mm == NULL && child->cptr == NULL);
            // 如果指定了退出码存储地址，则将子进程的退出码存储到该地址
            if (code_store != NULL && !wait_store_exit_code(current->mm, code_store, child->exit_code))
            {
                local_intr_restore(intr_flag);
                return -E_INVAL; 
            }
            unhash_proc(child);   // 从哈希表中移除子进程
            remove_links(child);  // 从父进程的子进程链表中移除子进程
            local_intr_restore(intr_flag);
            put_kstack(child);
            kfree(child);
            return 0;
        }
        if (!has_child)
        {
            local_intr_restore(intr_flag);
            return -E_BAD_PROC;
        }
        // 如果没有找到僵尸子进程，则将当前进程置为睡眠状态，等待子进程退出
        current->state = PROC_SLEEPING;
        current->wait_state = WT_CHILD;
        schedule();
        local_intr_restore(intr_flag);
    }
}


//lab5 function4 2413396

// do_exit - 当前进程退出：回收用户地址空间、置僵尸态、唤醒等待的父进程、
//   把子进程过继给 initproc，最后 schedule() 让出 CPU（不再返回）。
int do_exit(int error_code)
{
    if (current == idleproc)
    {
        panic("idleproc exit.\n");
    }
    if (current == initproc)
    {
        panic("initproc exit.\n");
    }

    struct mm_struct *mm = current->mm;
    if (mm != NULL)
    {
        // 先切回内核页表，再释放用户地址空间，避免在已释放的页表上取指
        write_csr(satp, ((uintptr_t)SATP_MODE_SV39 << 60) | (boot_pgdir_pa >> RISCV_PGSHIFT));
        flush_tlb();
        if (mm_count_dec(mm) == 0)
        {
            exit_mmap(mm);
            put_pgdir(mm);
            mm_destroy(mm);
        }
        current->mm = NULL;
    }
    current->state = PROC_ZOMBIE;
    current->exit_code = error_code;

    bool intr_flag;
    struct proc_struct *proc;
    local_intr_save(intr_flag);
    {
        // 唤醒正在等待子进程退出的父进程
        proc = current->parent;
        if (proc->wait_state == WT_CHILD)
        {
            wakeup_proc(proc);
        }
        // 把本进程的所有子进程过继给 initproc
        while (current->cptr != NULL)
        {
            proc = current->cptr;
            current->cptr = proc->optr;

            proc->yptr = NULL;
            if ((proc->optr = initproc->cptr) != NULL)
            {
                initproc->cptr->yptr = proc;
            }
            proc->parent = initproc;
            initproc->cptr = proc;
            if (proc->state == PROC_ZOMBIE)
            {
                if (initproc->wait_state == WT_CHILD)
                {
                    wakeup_proc(initproc);
                }
            }
        }
    }
    local_intr_restore(intr_flag);

    schedule();
    panic("do_exit will not return!! %d.\n", current->pid);
}

// do_yield - 主动让出 CPU：置 need_resched，调度器下次会重新调度
int do_yield(void)
{
    current->need_resched = 1;
    return 0;
}

// do_kill - 给目标进程打上退出标志，若它正被中断式等待则唤醒，让它走到 do_exit
int do_kill(int pid)
{
    struct proc_struct *proc;
    if ((proc = find_proc(pid)) != NULL && proc != idleproc)
    {
        if (!(proc->flags & PF_EXITING))  // 如果进程已经在退出状态，则不需要再次设置退出标志
        {
            proc->flags |= PF_EXITING;
            if (proc->wait_state & WT_INTERRUPTED)   // 如果进程正在等待中断返回，则唤醒它
            {
                wakeup_proc(proc);
            }
            return 0;
        }
        return -E_KILLED;
    }
    return -E_INVAL;
}


#define __KERNEL_EXECVE(name, binary, size) ({           \
    cprintf("kernel_execve: pid = %d, name = \"%s\".\n", \
            current->pid, name);                         \
    kernel_execve(name, binary, (size_t)(size));         \
})

// 将对应用户程序的 ELF 文件的起始地址和大小传递给 kernel_execve 函数
#define KERNEL_EXECVE(x) ({                                    \
    extern unsigned char _binary_obj___user_##x##_out_start[], \
        _binary_obj___user_##x##_out_size[];                   \
    __KERNEL_EXECVE(#x, _binary_obj___user_##x##_out_start,    \
                    _binary_obj___user_##x##_out_size);        \
})

#define __KERNEL_EXECVE2(x, xstart, xsize) ({   \
    extern unsigned char xstart[], xsize[];     \
    __KERNEL_EXECVE(#x, xstart, (size_t)xsize); \
})

#define KERNEL_EXECVE2(x, xstart, xsize) __KERNEL_EXECVE2(x, xstart, xsize)


//lab5 function2 2413671 kernel_execve and user_main
// kernel_execve - 内核态执行用户程序：加载 ELF 文件、设置 trapframe、切换页表
static int kernel_execve(const char *name, unsigned char *binary, size_t size)
{
    if (current == NULL || current->mm != NULL || name == NULL) return -E_INVAL;
    // 检查 ELF 文件的大小是否超过限制
    size_t len = strnlen(name, EXEC_NAME_MAX + 1);
    int ret = do_execve(name, len, binary, size);   // 调用 do_execve 加载用户程序
    if (ret != 0) return ret;

    // 检查当前进程的内存管理结构和页目录是否正确设置，以及 trapframe 的状态是否符合预期
    assert(current->mm != NULL && mm_count(current->mm) > 0);
    assert(current->pgdir == PADDR(current->mm->pgdir));
    assert((read_csr(satp) & SATP64_MODE) == ((uintptr_t)SATP_MODE_SV39 << 60));
    assert((read_csr(satp) & SATP64_PPN) == (current->pgdir >> RISCV_PGSHIFT));
    assert((current->tf->status & (SSTATUS_SPP | SSTATUS_SIE)) == 0);
    assert(current->tf->status & SSTATUS_SPIE);
    assert((current->tf->gpr.sp & 15) == 0);
    intr_disable();     // 禁用中断，防止在切换到用户态之前被打断
    forkrets(current->tf);  // 调用 forkrets 设置 trapframe，准备返回用户态执行用户程序
    panic("kernel_execve: forkrets returned.\n");
}

// 选择要执行的用户程序，调用 kernel_execve 加载并执行用户程序
static int user_main(void *arg)
{
    (void)arg;
#ifdef TEST
    int ret = KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE);
#else
    int ret = KERNEL_EXECVE(cow_test);
#endif
    panic("user_main: kernel_execve failed: %d.\n", ret);
}
