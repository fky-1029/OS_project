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

//lab4 请补充你在lab4中的代码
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
        int ret = do_wait(0, NULL);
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

        bool intr_flag;
        local_intr_save(intr_flag);
        if (current->cptr == NULL)
        {
            current->state = PROC_SLEEPING;
            current->wait_state = WT_CHILD;
            schedule();
        }
        local_intr_restore(intr_flag);
    }
}

// alloc_proc - 分配 PCB 并置为安全空白状态，不分配内核栈或 PID，也不挂接链表
//lab5 function2 2413671 update alloc_proc
static struct proc_struct *
alloc_proc(void)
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
        proc->exit_code = 0;
        proc->wait_state = 0;
        proc->cptr = proc->yptr = proc->optr = NULL;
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
//   普通 fork           : mm_create + setup_pgdir + dup_mmap 复制整个用户地址空间
static int
copy_mm(uint32_t clone_flags, struct proc_struct *proc)
{
    struct mm_struct *mm, *oldmm = current->mm;
    if (oldmm == NULL)
    {
        proc->mm = NULL;
        proc->pgdir = boot_pgdir_pa;
        return 0;
    }
    if (clone_flags & CLONE_VM)
    {
        mm = oldmm;
        goto good_mm;
    }

    int ret = -E_NO_MEM;
    if ((mm = mm_create()) == NULL)
    {
        goto bad_mm;
    }
    if (setup_pgdir(mm) != 0)
    {
        goto bad_pgdir_cleanup_mm;
    }
    lock_mm(oldmm);
    {
        ret = dup_mmap(mm, oldmm);
    }
    unlock_mm(oldmm);
    if (ret != 0)
    {
        goto bad_dup_cleanup_pgdir;
    }

good_mm:
    mm_count_inc(mm);
    proc->mm = mm;
    proc->pgdir = PADDR(mm->pgdir);
    return 0;

bad_dup_cleanup_pgdir:
    exit_mmap(mm);
    put_pgdir(mm);
bad_pgdir_cleanup_mm:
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
    if ((proc = alloc_proc()) == NULL)
    {
        goto fork_out;
    }
    proc->parent = current;
    assert(current->wait_state == 0);

    if (setup_kstack(proc) != 0)
    {
        goto bad_fork_cleanup_proc;
    }
    if (copy_mm(clone_flags, proc) != 0)
    {
        goto bad_fork_cleanup_kstack;
    }
    copy_thread(proc, stack, tf);

    bool intr_flag;
    local_intr_save(intr_flag);
    {
        proc->pid = get_pid();
        hash_proc(proc);
        set_links(proc);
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
    tf.gpr.s0 = (uintptr_t)fn;
    tf.gpr.s1 = (uintptr_t)arg;
    tf.gpr.ra = (uintptr_t)kernel_thread_entry;
    tf.status = (read_csr(sstatus) | SSTATUS_SPP | SSTATUS_SPIE) & ~SSTATUS_SIE;
    tf.epc = (uintptr_t)kernel_thread_entry;
    return do_fork(clone_flags | CLONE_VM, 0, &tf);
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
char *
set_proc_name(struct proc_struct *proc, const char *name)
{
    memset(proc->name, 0, sizeof(proc->name));
    return memcpy(proc->name, name, PROC_NAME_LEN);
}

// get_proc_name - get the name of proc
char *
get_proc_name(struct proc_struct *proc)
{
    static char name[PROC_NAME_LEN + 1];
    memset(name, 0, sizeof(name));
    return memcpy(name, proc->name, PROC_NAME_LEN);
}

// set_links - set the relation links of process
static void
set_links(struct proc_struct *proc)
{
    list_add(&proc_list, &(proc->list_link));
    proc->yptr = NULL;
    if ((proc->optr = proc->parent->cptr) != NULL)
    {
        proc->optr->yptr = proc;
    }
    proc->parent->cptr = proc;
    nr_process++;
}

// remove_links - clean the relation links of process
static void
remove_links(struct proc_struct *proc)
{
    list_del(&(proc->list_link));
    if (proc->optr != NULL)
    {
        proc->optr->yptr = proc->yptr;
    }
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
static int
get_pid(void)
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
static void
forkret(void)
{
    forkrets(current->tf);
}

// hash_proc - add proc into proc hash_list
static void
hash_proc(struct proc_struct *proc)
{
    list_add(hash_list + pid_hashfn(proc->pid), &(proc->hash_link));
}

// unhash_proc - delete proc from proc hash_list
static void
unhash_proc(struct proc_struct *proc)
{
    list_del(&(proc->hash_link));
}

// find_proc - find proc frome proc hash_list according to pid
struct proc_struct *
find_proc(int pid)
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
static void
put_kstack(struct proc_struct *proc)
{
    free_pages(kva2page((void *)(proc->kstack)), KSTACKPAGE);
}

// setup_pgdir - alloc one page as PDT
static int
setup_pgdir(struct mm_struct *mm)
{
    struct Page *page;
    if ((page = alloc_page()) == NULL)
    {
        return -E_NO_MEM;
    }
    pde_t *pgdir = page2kva(page);
    memcpy(pgdir, boot_pgdir_va, PGSIZE);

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

// Header/table bounds are checked before this helper is used. memcpy also
// permits an embedded ELF whose base or program header table is unaligned.
static void
icode_phdr(const unsigned char *binary, const struct elfhdr *elf,
           size_t index, struct proghdr *ph)
{
    memcpy(ph, binary + elf->e_phoff + index * sizeof(*ph), sizeof(*ph));
}

static uint32_t
icode_vm_flags(uint32_t flags)
{
    uint32_t vm_flags = 0;
    if (flags & ELF_PF_R) vm_flags |= VM_READ;
    // Sv39 cannot encode a writable leaf without read permission.
    if (flags & ELF_PF_W) vm_flags |= VM_READ | VM_WRITE;
    if (flags & ELF_PF_X) vm_flags |= VM_EXEC;
    return vm_flags;
}

static int
icode_map_region(struct mm_struct *mm, uintptr_t start, uintptr_t end,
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

// Only for a private or retired Lab5 mm (mm_count == 0, boot user roots
// originally empty). Own all its user tables, including a partially created
// get_pte chain. Do not use the existing exit_range: its partial-range scan
// can free a parent while another table still exists, or leak an empty parent.
// Used for load failure and the last exec reference; public exit teardown
// still needs its exit_range fix. No shared kernel-root entries are reclaimed.
static void
icode_discard_mm(struct mm_struct *mm)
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

// Contract: current has no mm, is using boot_pgdir, and has a writable kernel
// trapframe. binary[0,size) must stay kernel-readable and immutable throughout
// this call; a future do_execve must stage input from the old user mm first.
// Success publishes one mm reference and a U-mode trapframe, but DOES NOT jump
// to U mode. Failure leaves current, its trapframe and satp unchanged.
static int
load_icode(unsigned char *binary, size_t size)
{
    if (current == NULL || current->mm != NULL || current->tf == NULL ||
        current->pgdir != boot_pgdir_pa ||
        (read_csr(satp) & SATP64_PPN) != (boot_pgdir_pa >> RISCV_PGSHIFT))
    {
        return -E_INVAL;
    }
    if (binary == NULL || size < sizeof(struct elfhdr) ||
        size > ~(uintptr_t)0 - (uintptr_t)binary)
    {
        return -E_INVAL_ELF;
    }
    struct elfhdr elf;
    memcpy(&elf, binary, sizeof(elf));
    // ELF64, little endian, current version, ET_EXEC, EM_RISCV. This lab's
    // user.ld produces static executables; section headers are not needed.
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
    // Validate all segments before allocating anything. Reject overlapping
    // byte ranges (ambiguous data/BSS contents), but allow adjacent segments
    // to share a boundary page, and do not assume phdrs are sorted.
    for (size_t i = 0; i < elf.e_phnum; i++)
    {
        struct proghdr ph;
        icode_phdr(binary, &elf, i, &ph);
        // PT_INTERP/PT_DYNAMIC require a loader/relocator absent from this lab.
        if (ph.p_type == 3 || ph.p_type == 2) return -E_INVAL_ELF;
        if (ph.p_type != ELF_PT_LOAD) continue;
        if (ph.p_filesz > ph.p_memsz || ph.p_offset > size ||
            ph.p_filesz > size - ph.p_offset)
        {
            return -E_INVAL_ELF;
        }
        if (ph.p_memsz == 0) continue;
        if (ph.p_va < USERBASE || ph.p_va >= stack_bottom ||
            ph.p_memsz > stack_bottom - ph.p_va ||
            (ph.p_align > 1 &&
             ((ph.p_align & (ph.p_align - 1)) != 0 ||
              (ph.p_va & (ph.p_align - 1)) != (ph.p_offset & (ph.p_align - 1)))))
        {
            return -E_INVAL_ELF;
        }
        uintptr_t end = ph.p_va + ph.p_memsz;
        if ((ph.p_flags & ELF_PF_X) && ph.p_va <= elf.e_entry && elf.e_entry < end)
        {
            entry_ok = 1;
        }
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
        uintptr_t start = ROUNDDOWN(ph.p_va, PGSIZE);
        if (start < first) first = start;
    }
    if (!entry_ok) return -E_INVAL_ELF;
    // setup_pgdir copies these roots. Reject inherited user tables so that
    // private failure cleanup can never free shared boot/kernel mappings.
    for (size_t i = PDX1(USERBASE); i <= PDX1(USERTOP - 1); i++)
    {
        if (boot_pgdir_va[i] != 0) return -E_INVAL;
    }

    int ret = -E_NO_MEM;
    struct mm_struct *mm = mm_create();
    if (mm == NULL) return ret;
    if ((ret = setup_pgdir(mm)) != 0) goto bad_mm;

    // Sweep rounded segment boundaries. Each page is mapped/zeroed once;
    // shared boundary pages receive the union of their segment permissions.
    for (uintptr_t addr = first; addr < stack_bottom; )
    {
        uintptr_t next = stack_bottom;
        uint32_t flags = 0;
        bool covered = 0;
        for (size_t i = 0; i < elf.e_phnum; i++)
        {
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
        if (covered && (ret = icode_map_region(mm, addr, next, flags, addr)) != 0)
        {
            goto bad_mm;
        }
        addr = next;
    }
    // All pages are initially zero, so BSS and page padding stay zero even
    // when two byte-disjoint segments share one page.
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
            memcpy((char *)page2kva(page) + PGOFF(addr),
                   binary + ph.p_offset + off, count);
            off += count;
        }
    }
    // Keep the lowest page unmapped as the VM_STACK guard expected by
    // user_mem_check. Eagerly back ALL other 255 pages: no demand stack faults.
    ret = icode_map_region(mm, stack_bottom, USTACKTOP,
                          VM_READ | VM_WRITE | VM_STACK, stack_bottom + PGSIZE);
    if (ret != 0) goto bad_mm;

    struct trapframe tf;
    memset(&tf, 0, sizeof(tf));
    tf.epc = elf.e_entry;
    tf.gpr.sp = USTACKTOP & ~(uintptr_t)15;
    tf.status = (read_csr(sstatus) | SSTATUS_SPIE) & ~(SSTATUS_SPP | SSTATUS_SIE);
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        mm_count_inc(mm);
        current->mm = mm;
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

// user_mem_check only checks VMAs, not resident PTEs. Never dereference a user
// VA here: validate readable U leaves and copy via their kernel direct map.
// This works with SUM either set or clear, and rejects unmapped/guard pages
// instead of faulting in the kernel. The caller holds mm_lock while copying.
static bool
exec_copy_user(struct mm_struct *mm, void *dst, const void *src, size_t len)
{
    uintptr_t addr = (uintptr_t)src;
    if (len > ~(uintptr_t)0 - addr || !user_mem_check(mm, addr, len, 0))
    {
        return 0;
    }
    while (len != 0)
    {
        pte_t *pte = get_pte(mm->pgdir, addr, 0);
        if (pte == NULL || (*pte & (PTE_V | PTE_U | PTE_R)) !=
                           (PTE_V | PTE_U | PTE_R))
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

int
do_execve(const char *name, size_t len, unsigned char *binary, size_t size)
{
    if (current == NULL || current->tf == NULL || name == NULL || len == 0 ||
        binary == NULL || size == 0)
    {
        return -E_INVAL;
    }
    if (len > EXEC_NAME_MAX || size > EXEC_IMAGE_MAX) return -E_TOO_BIG;
    if (size < sizeof(struct elfhdr)) return -E_INVAL_ELF;
    if (len > ~(uintptr_t)0 - (uintptr_t)name ||
        size > ~(uintptr_t)0 - (uintptr_t)binary)
    {
        return -E_INVAL;
    }
    struct mm_struct *old_mm = current->mm;
    char local_name[EXEC_NAME_MAX + 1];
    memset(local_name, 0, sizeof(local_name));
    struct Page *snapshot = NULL;
    size_t snapshot_pages = 0;
    int ret = -E_INVAL;
    if (old_mm == NULL)
    {
        // Embedded ELF and kernel name stay mapped across the page-table switch.
        if (!user_mem_check(NULL, (uintptr_t)name, len, 0) ||
            !user_mem_check(NULL, (uintptr_t)binary, size, 0)) return ret;
        memcpy(local_name, name, len);
    }
    else
    {
        if (old_mm->pgdir == NULL || mm_count(old_mm) <= 0) return ret;
        lock_mm(old_mm);
        if (!exec_copy_user(old_mm, local_name, name, len) ||
            !user_mem_check(old_mm, (uintptr_t)binary, size, 0)) goto bad_input;
        // Use exact page allocation, not kmalloc's large-block order rounding.
        snapshot_pages = ROUNDUP(size, PGSIZE) / PGSIZE;
        snapshot = alloc_pages(snapshot_pages);
        if (snapshot == NULL)
        {
            ret = -E_NO_MEM;
            goto bad_input;
        }
        if (!exec_copy_user(old_mm, page2kva(snapshot), binary, size)) goto bad_input;
        binary = page2kva(snapshot);
        unlock_mm(old_mm);

        bool intr_flag, release_mm;
        local_intr_save(intr_flag);
        {
            lsatp(boot_pgdir_pa);
            flush_tlb();
            current->pgdir = boot_pgdir_pa;
            current->mm = NULL;
            release_mm = mm_count_dec(old_mm) == 0;
        }
        local_intr_restore(intr_flag);
        if (release_mm) icode_discard_mm(old_mm);
    }

    ret = load_icode(binary, size);
    if (snapshot != NULL) free_pages(snapshot, snapshot_pages);
    if (ret != 0)
    {
        if (old_mm != NULL)
        {
            // The old mapping is gone: never return to its saved user PC.
            // Module four must make do_exit non-returning; keep a hard stop
            // even if its implementation unexpectedly returns.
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

//lab5 function2 2413671 do_wait
// Called with interrupts disabled on this single-hart kernel. Validate EVERY
// output page before writing any bytes, including an unaligned cross-page int.
// Neither the VMA check alone nor SUM permits trusting an arbitrary user VA.
static bool
wait_store_exit_code(struct mm_struct *mm, int *store, int code)
{
    uintptr_t addr = (uintptr_t)store;
    if (sizeof(code) > ~(uintptr_t)0 - addr ||
        !user_mem_check(mm, addr, sizeof(code), 1)) return 0;
    if (mm == NULL)
    {
        // Trusted kernel caller: user_mem_check enforces KERN_ACCESS. The
        // direct-map kernel region uses the shared boot mapping, not U leaves.
        memcpy(store, &code, sizeof(code));
        return 1;
    }
    void *dest[2];
    size_t lengths[2], parts = 0, left = sizeof(code);
    while (left != 0)
    {
        pte_t *pte = get_pte(mm->pgdir, addr, 0);
        uint32_t required = PTE_V | PTE_U | PTE_R | PTE_W;
        if (pte == NULL || (*pte & required) != required) return 0;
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

int
do_wait(int pid, int *code_store)
{
    if (current == NULL || pid < 0 || pid >= MAX_PID) return -E_BAD_PROC;
    for (;;)
    {
        bool intr_flag;
        local_intr_save(intr_flag);
        if (current->flags & PF_EXITING)
        {
            bool protected = current == idleproc || current == initproc;
            local_intr_restore(intr_flag);
            // Module four must reject killing idle/init. Never send either
            // protected process into do_exit if its flag is nevertheless set.
            if (protected) return -E_KILLED;
            do_exit(-E_KILLED);
            panic("do_wait: do_exit returned for a killed waiter.\n");
        }
        struct proc_struct *child = NULL;
        bool has_child = 0;
        if (pid != 0)
        {
            struct proc_struct *proc = find_proc(pid);
            if (proc != NULL && proc->parent == current)
            {
                has_child = 1;
                if (proc->state == PROC_ZOMBIE) child = proc;
            }
        }
        else
        {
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
        if (child != NULL)
        {
            // do_exit owns mm teardown and adoption of all remaining children.
            assert(child != idleproc && child != initproc);
            assert(child->mm == NULL && child->cptr == NULL);
            if (code_store != NULL &&
                !wait_store_exit_code(current->mm, code_store, child->exit_code))
            {
                local_intr_restore(intr_flag);
                return -E_INVAL; // Keep the zombie linked and retryable.
            }
            unhash_proc(child);
            remove_links(child); // Already removes global link and decrements nr_process.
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
        // Exit publishes ZOMBIE and wakes WT_CHILD parents under the same
        // interrupt exclusion. No exit/wakeup can occur between scan and sleep.
        current->state = PROC_SLEEPING;
        current->wait_state = WT_CHILD;
        schedule();
        local_intr_restore(intr_flag);
        // wakeup_proc makes us RUNNABLE and clears wait_state; recheck both
        // PF_EXITING and child state, including after a spurious wakeup.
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
        if (!(proc->flags & PF_EXITING))
        {
            proc->flags |= PF_EXITING;
            if (proc->wait_state & WT_INTERRUPTED)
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
static int
kernel_execve(const char *name, unsigned char *binary, size_t size)
{
    if (current == NULL || current->mm != NULL || name == NULL) return -E_INVAL;
    // Internal caller supplies a kernel string; do_execve bounds/checks input.
    size_t len = strnlen(name, EXEC_NAME_MAX + 1);
    int ret = do_execve(name, len, binary, size);
    if (ret != 0) return ret;
    assert(current->mm != NULL && mm_count(current->mm) > 0);
    assert(current->pgdir == PADDR(current->mm->pgdir));
    assert((read_csr(satp) & SATP64_MODE) == ((uintptr_t)SATP_MODE_SV39 << 60));
    assert((read_csr(satp) & SATP64_PPN) == (current->pgdir >> RISCV_PGSHIFT));
    assert((current->tf->status & (SSTATUS_SPP | SSTATUS_SIE)) == 0);
    assert(current->tf->status & SSTATUS_SPIE);
    assert((current->tf->gpr.sp & 15) == 0);
    intr_disable();
    forkrets(current->tf);
    panic("kernel_execve: forkrets returned.\n");
}

static int
user_main(void *arg)
{
    (void)arg;
#ifdef TEST
    int ret = KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE);
#else
    int ret = KERNEL_EXECVE(hello);
#endif
    panic("user_main: kernel_execve failed: %d.\n", ret);
}



