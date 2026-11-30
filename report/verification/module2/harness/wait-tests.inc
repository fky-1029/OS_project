/* TEST COPY ONLY. do_fork registration uses set_links; exit/kill/yield are
 * lifecycle models, not completed member implementations. Real do_wait,
 * schedule, wakeup_proc, trapentry and module-one syscall dispatch are used. */
#include <sbi.h>
struct wait_record {
    struct proc_struct *proc;
    struct Page *stack;
    int pid, expected_code, pcb_frees, stack_frees;
};
static struct wait_record wait_records[128];
static int wait_record_count, wait_reaps, wait_exits, wait_sleeps, wait_wakes;
static int wait_inject_pid, wait_spurious;
static bool wait_first_ecall;
static const struct pmm_manager *wait_real_pmm;
static struct pmm_manager wait_test_pmm;
static volatile int foreign_child, release_foreign_parent, release_foreign_child;
static volatile int waiter_child, release_waiter_child;

static bool wait_on_global(struct proc_struct *proc)
{
    list_entry_t *le = &proc_list;
    while ((le = list_next(le)) != &proc_list)
        if (le2proc(le, list_link) == proc) return 1;
    return 0;
}
static void wait_check_tree(struct proc_struct *parent)
{
    struct proc_struct *younger = NULL;
    int count = 0;
    for (struct proc_struct *p = parent->cptr; p != NULL; p = p->optr)
    {
        assert(++count <= nr_process && p->parent == parent);
        assert(p->yptr == younger && wait_on_global(p));
        younger = p;
    }
}
static void wait_check_all(void)
{
    int count = 0, hashed = 0;
    list_entry_t *le = &proc_list;
    wait_check_tree(idleproc);
    while ((le = list_next(le)) != &proc_list)
    {
        struct proc_struct *p = le2proc(le, list_link);
        assert(++count < MAX_PROCESS && find_proc(p->pid) == p);
        assert(p->parent != NULL);
        int occurrences = 0;
        for (struct proc_struct *c = p->parent->cptr; c != NULL; c = c->optr)
            if (c == p) occurrences++;
        assert(occurrences == 1);
        wait_check_tree(p);
    }
    assert(nr_process == count + 1); // idle is deliberately not in proc_list.
    for (int i = 0; i < HASH_LIST_SIZE; i++)
    {
        le = &hash_list[i];
        while ((le = list_next(le)) != &hash_list[i])
        {
            struct proc_struct *p = le2proc(le, hash_link);
            assert(wait_on_global(p) && find_proc(p->pid) == p);
            hashed++;
        }
    }
    assert(hashed == count);
}
static void wait_register(int pid, int expected)
{
    struct proc_struct *p = find_proc(pid);
    assert(p != NULL && wait_record_count < 128);
    wait_records[wait_record_count++] = (struct wait_record){
        .proc = p, .stack = kva2page((void *)p->kstack),
        .pid = pid, .expected_code = expected,
    };
    wait_check_all();
}
static struct wait_record *wait_record_for(int pid)
{
    for (int i = 0; i < wait_record_count; i++)
        if (wait_records[i].pid == pid) return &wait_records[i];
    panic("missing wait record");
}
static void wait_free_pages(struct Page *p, size_t n)
{
    for (int i = 0; i < wait_record_count; i++)
    {
        struct wait_record *r = &wait_records[i];
        if (!r->pcb_frees && r->stack == p && n == KSTACKPAGE)
        {
            assert(++r->stack_frees == 1);
            break;
        }
    }
    wait_real_pmm->free_pages(p, n);
}
void __real_kfree(void *ptr);
void __wrap_kfree(void *ptr)
{
    for (int i = 0; i < wait_record_count; i++)
    {
        struct wait_record *r = &wait_records[i];
        if (!r->pcb_frees && r->proc == ptr)
        {
            struct proc_struct *p = ptr;
            assert(p->state == PROC_ZOMBIE && p->exit_code == r->expected_code);
            assert(p->mm == NULL && p->cptr == NULL);
            assert(find_proc(r->pid) == NULL && !wait_on_global(p));
            for (struct proc_struct *c = p->parent->cptr; c != NULL; c = c->optr) assert(c != p);
            assert(r->stack_frees == 1 && ++r->pcb_frees == 1);
            wait_reaps++;
            wait_check_all();
            break;
        }
    }
    __real_kfree(ptr);
}
static void wait_publish_exit(struct proc_struct *p, int code)
{
    assert(!(read_csr(sstatus) & SSTATUS_SIE));
    assert(p != idleproc && p != initproc && p->mm == NULL);
    assert(p->state != PROC_ZOMBIE);
    p->exit_code = code; p->state = PROC_ZOMBIE; wait_exits++;
    while (p->cptr != NULL)
    {
        struct proc_struct *c = p->cptr;
        p->cptr = c->optr;
        if (p->cptr != NULL) p->cptr->yptr = NULL;
        c->parent = initproc; c->yptr = NULL; c->optr = initproc->cptr;
        if (c->optr != NULL) c->optr->yptr = c;
        initproc->cptr = c;
        if (c->state == PROC_ZOMBIE && initproc->state == PROC_SLEEPING && initproc->wait_state == WT_CHILD)
        { wakeup_proc(initproc); wait_wakes++; }
    }
    if (p->parent->state == PROC_SLEEPING && p->parent->wait_state == WT_CHILD)
    { wakeup_proc(p->parent); wait_wakes++; }
    wait_check_all();
}
static int wait_test_exit(int code)
{
    if (current->mm != NULL)
    {
        struct mm_struct *mm = current->mm;
        lsatp(boot_pgdir_pa); flush_tlb(); current->pgdir = boot_pgdir_pa; current->mm = NULL;
        if (mm_count_dec(mm) == 0) icode_discard_mm(mm);
    }
    bool intr_flag;
    local_intr_save(intr_flag);
    wait_publish_exit(current, code);
    schedule();
    panic("zombie resumed in test exit");
}
int do_yield(void) { current->need_resched = 1; return 0; }
int do_kill(int pid)
{
    struct proc_struct *p = find_proc(pid);
    if (p == NULL || p == idleproc || p == initproc) return -E_INVAL;
    bool intr_flag;
    local_intr_save(intr_flag);
    p->flags |= PF_EXITING;
    if (p->state == PROC_SLEEPING && (p->wait_state & WT_INTERRUPTED))
    { wakeup_proc(p); wait_wakes++; }
    local_intr_restore(intr_flag);
    return 0;
}
static void wait_done(const char *label)
{
    wait_check_all();
    assert(nr_process == 2 && initproc->cptr == NULL);
    assert(wait_reaps == wait_record_count && wait_exits == wait_record_count);
    for (int i = 0; i < wait_record_count; i++)
        assert(wait_records[i].pcb_frees == 1 && wait_records[i].stack_frees == 1);
    cprintf("[wait-test] %s PASS: exits=%d reaps=%d stacks=%d sleeps=%d wakes=%d nr_process=%d\n",
            label, wait_exits, wait_reaps, wait_record_count, wait_sleeps, wait_wakes, nr_process);
    sbi_shutdown();
    panic("test shutdown returned");
}
void __real_schedule(void);
void __wrap_schedule(void)
{
    if (current->state == PROC_SLEEPING && current->wait_state == WT_CHILD)
    {
        assert(!(read_csr(sstatus) & SSTATUS_SIE));
        wait_sleeps++;
#if WAIT_TEST_CASE == 2
        if (!wait_record_count)
        {
            struct proc_struct *p = find_proc(2);
            assert(current == initproc && p != NULL && p->parent == initproc);
            assert(p->tf->gpr.s0 == (uintptr_t)user_main);
            wait_register(2, 0);
            cprintf("[wait-test] real init_main created user_main and slept in real do_wait PASS\n");
        }
        else if (current == initproc && current->cptr == NULL && wait_reaps == 1 && wait_first_ecall)
            wait_done("real init_main/hello/sys_exit/wait/reap (stub exit)");
#endif
        if (wait_inject_pid)
        {
            struct proc_struct *p = find_proc(wait_inject_pid);
            wait_inject_pid = 0;
            assert(p != NULL && p->parent == current);
            wait_publish_exit(p, 61); // Exit after sleep state, before actual switch.
        }
        if (wait_spurious)
        {
            wait_spurious = 0;
            wakeup_proc(current); wait_wakes++;
        }
    }
    __real_schedule();
}
static int wait_return(void *arg) { return (int)(intptr_t)arg; }
static int wait_yield_return(void *arg) { schedule(); return (int)(intptr_t)arg; }
static int wait_spawn(int (*fn)(void *), int code)
{
    int pid = kernel_thread(fn, (void *)(intptr_t)code, 0);
    assert(pid > 1); wait_register(pid, code); return pid;
}
static void wait_expect_kept(int pid, int *store)
{
    struct proc_struct *p = find_proc(pid);
    int before = nr_process, reaped = wait_reaps;
    assert(p && p->state == PROC_ZOMBIE);
    assert(do_wait(pid, store) == -E_INVAL);
    assert(nr_process == before && wait_reaps == reaped && find_proc(pid) == p);
    assert(p->state == PROC_ZOMBIE && !wait_record_for(pid)->pcb_frees);
    wait_check_all();
}
static void wait_pointer_tests(void)
{
    struct mm_struct *mm = mm_create(); assert(mm && setup_pgdir(mm) == 0);
    assert(mm_map(mm, UTEXT, 2 * PGSIZE, VM_READ | VM_WRITE, NULL) == 0);
    assert(mm_map(mm, UTEXT + 4 * PGSIZE, PGSIZE, VM_READ, NULL) == 0);
    struct Page *first = pgdir_alloc_page(mm->pgdir, UTEXT, PTE_U | PTE_R | PTE_W);
    struct Page *ro = pgdir_alloc_page(mm->pgdir, UTEXT + 4 * PGSIZE, PTE_U | PTE_R | PTE_W);
    assert(first && ro); memset(page2kva(first), 0x7b, PGSIZE); memset(page2kva(ro), 0x5c, PGSIZE);
    mm_count_inc(mm); current->mm = mm; current->pgdir = PADDR(mm->pgdir);
    lsatp(current->pgdir); flush_tlb(); clear_csr(sstatus, SSTATUS_SUM);
    int pid = wait_spawn(wait_return, 0x11223344); schedule();
    assert(find_proc(pid)->state == PROC_ZOMBIE);
    wait_expect_kept(pid, (int *)1);
    wait_expect_kept(pid, (int *)(~(uintptr_t)0 - 1));
    int kernel_store = 0;
    wait_expect_kept(pid, &kernel_store); assert(kernel_store == 0);
    wait_expect_kept(pid, (int *)(UTEXT + 4 * PGSIZE));
    pte_t *pte = get_pte(mm->pgdir, UTEXT, 0); pte_t saved = *pte;
    *pte = saved & ~PTE_U; wait_expect_kept(pid, (int *)UTEXT);
    *pte = saved & ~PTE_W; wait_expect_kept(pid, (int *)UTEXT);
    *pte = saved & ~PTE_V; wait_expect_kept(pid, (int *)UTEXT);
    *pte = saved;
    wait_expect_kept(pid, (int *)(UTEXT + PGSIZE));
    int *cross = (int *)(UTEXT + PGSIZE - 2);
    wait_expect_kept(pid, cross);
    unsigned char *a = page2kva(first);
    assert(a[PGSIZE - 2] == 0x7b && a[PGSIZE - 1] == 0x7b);
    struct Page *second = pgdir_alloc_page(mm->pgdir, UTEXT + PGSIZE, PTE_U | PTE_R | PTE_W);
    assert(second); memset(page2kva(second), 0x6d, PGSIZE);
    assert(do_wait(pid, cross) == 0);
    int value = 0; memcpy(&value, a + PGSIZE - 2, 2); memcpy((char *)&value + 2, page2kva(second), 2);
    assert(value == 0x11223344 && !(read_csr(sstatus) & SSTATUS_SUM));
    assert(do_wait(pid, NULL) == -E_BAD_PROC);
    lsatp(boot_pgdir_pa); flush_tlb(); current->mm = NULL; current->pgdir = boot_pgdir_pa;
    assert(mm_count_dec(mm) == 0); icode_discard_mm(mm);
    cprintf("[wait-test] invalid/missing/readonly/non-U PTE and cross-page atomic output with SUM=0 PASS\n");
}
static int wait_foreign_child(void *arg)
{ (void)arg; while (!release_foreign_child) schedule(); return 17; }
static int wait_foreign_parent(void *arg)
{
    (void)arg; foreign_child = wait_spawn(wait_foreign_child, 17);
    while (!release_foreign_parent) schedule(); return 33;
}
static int wait_orphan_zombie_parent(void *arg)
{
    (void)arg; foreign_child = wait_spawn(wait_return, 17);
    while (find_proc(foreign_child)->state != PROC_ZOMBIE) schedule();
    return 33;
}
static int wait_killed_child(void *arg)
{ (void)arg; while (!release_waiter_child) schedule(); return 91; }
static int wait_killed_parent(void *arg)
{
    (void)arg; waiter_child = wait_spawn(wait_killed_child, 91);
    do_wait(waiter_child, NULL);
    panic("killed waiter returned to its caller");
}
static int wait_runner(void *arg)
{
    (void)arg; assert(current == initproc);
    int code, pid;
    assert(do_wait(0, NULL) == -E_BAD_PROC && do_wait(-1, NULL) == -E_BAD_PROC);
    assert(do_wait(MAX_PID, NULL) == -E_BAD_PROC && do_wait(initproc->pid, NULL) == -E_BAD_PROC);
    pid = wait_spawn(wait_return, 123); schedule();
    assert(find_proc(pid)->state == PROC_ZOMBIE && do_wait(pid, &code) == 0 && code == 123);
    assert(do_wait(pid, &code) == -E_BAD_PROC);
    cprintf("[wait-test] exit-before-wait/no-child/invalid-pid/repeated-wait PASS\n");
    int slept = wait_sleeps;
    pid = wait_spawn(wait_return, -321);
    assert(do_wait(pid, &code) == 0 && code == -321 && wait_sleeps > slept);
    cprintf("[wait-test] wait-before-exit/wakeup-state PASS\n");
    pid = wait_spawn(wait_return, 61); wait_inject_pid = pid;
    assert(do_wait(pid, &code) == 0 && code == 61);
    slept = wait_sleeps; pid = wait_spawn(wait_yield_return, 62); wait_spurious = 1;
    assert(do_wait(pid, &code) == 0 && code == 62 && wait_sleeps >= slept + 2);
    cprintf("[wait-test] wake-before-switch and spurious-wakeup retry PASS\n");
    int p1 = wait_spawn(wait_return, 10), p2 = wait_spawn(wait_return, 20), p3 = wait_spawn(wait_return, 30);
    assert(do_wait(p2, &code) == 0 && code == 20);
    int total = 0;
    assert(do_wait(0, &code) == 0); total += code;
    assert(do_wait(0, &code) == 0); total += code;
    assert(total == 40 && do_wait(p1, NULL) == -E_BAD_PROC && do_wait(p3, NULL) == -E_BAD_PROC);
    cprintf("[wait-test] specified/any/multiple-child selection PASS\n");
    wait_pointer_tests();
    foreign_child = release_foreign_parent = release_foreign_child = 0;
    pid = wait_spawn(wait_foreign_parent, 33);
    while (!foreign_child) schedule();
    int count = nr_process;
    assert(do_wait(foreign_child, &code) == -E_BAD_PROC && nr_process == count);
    release_foreign_parent = 1;
    assert(do_wait(pid, &code) == 0 && code == 33);
    assert(find_proc(foreign_child)->parent == initproc);
    release_foreign_child = 1;
    assert(do_wait(foreign_child, &code) == 0 && code == 17);
    foreign_child = 0; pid = wait_spawn(wait_orphan_zombie_parent, 33);
    assert(do_wait(pid, &code) == 0 && code == 33);
    assert(find_proc(foreign_child)->parent == initproc && find_proc(foreign_child)->state == PROC_ZOMBIE);
    assert(do_wait(0, &code) == 0 && code == 17);
    cprintf("[wait-test] foreign-child rejection; live/zombie orphan adoption PASS\n");
    waiter_child = release_waiter_child = 0;
    pid = wait_spawn(wait_killed_parent, -E_KILLED);
    while (!waiter_child || find_proc(pid)->state != PROC_SLEEPING) schedule();
    assert(find_proc(pid)->wait_state == WT_CHILD && do_kill(pid) == 0);
    assert(do_wait(pid, &code) == 0 && code == -E_KILLED);
    assert(find_proc(waiter_child)->parent == initproc);
    release_waiter_child = 1;
    assert(do_wait(waiter_child, &code) == 0 && code == 91);
    assert(do_kill(initproc->pid) == -E_INVAL);
    current->flags |= PF_EXITING;
    assert(do_wait(0, NULL) == -E_KILLED); current->flags &= ~PF_EXITING;
    cprintf("[wait-test] kill during interruptible wait; protected init rejection PASS\n");
    wait_done("wait specialist cases (modeled fork/exit/kill)");
    return 0;
}
void __real_syscall(void);
void __wrap_syscall(void)
{
    struct trapframe *tf = current->tf;
    assert(tf->cause == CAUSE_USER_ECALL && !(tf->status & SSTATUS_SPP));
    if (!wait_first_ecall)
    {
        wait_first_ecall = 1;
        cprintf("[wait-test] hello entered U mode cause=8 SPP=0 PASS\n");
    }
    __real_syscall();
}
void wait_test_boot(void)
{
    wait_real_pmm = pmm_manager; wait_test_pmm = *pmm_manager;
    wait_test_pmm.free_pages = wait_free_pages; pmm_manager = &wait_test_pmm;
#if WAIT_TEST_CASE == 1
    initproc->tf->gpr.s0 = (uintptr_t)wait_runner;
#endif
    wait_check_all();
}
