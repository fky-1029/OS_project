/* Isolated test copy only. The formal proc.c has none of these test stubs. */
#include <sbi.h>
static const struct pmm_manager *exec_real_pmm;
static struct pmm_manager exec_test_pmm;
static long exec_page_budget = -1;
static bool exec_init_created, exec_old_freed, exec_snapshot_freed, exec_capture;
static struct Page *exec_old_root, *exec_snapshot;
static int exec_phase;
static struct trapframe exec_unit_tf;
static unsigned char exec_seed[512], exec_target[512];

static struct Page *exec_alloc(size_t n)
{
    if (exec_page_budget == 0) return NULL;
    if (exec_page_budget > 0) exec_page_budget--;
    struct Page *p = exec_real_pmm->alloc_pages(n);
    if (exec_capture) { exec_snapshot = p; exec_capture = 0; }
    return p;
}
static void exec_free(struct Page *p, size_t n)
{
    if (p == exec_old_root) exec_old_freed = 1;
    if (p == exec_snapshot) exec_snapshot_freed = 1;
    exec_real_pmm->free_pages(p, n);
}
static void exec_finish(const char *message)
{
    cprintf("[exec-test] %s PASS\n", message);
    sbi_shutdown();
    panic("test shutdown returned");
}

// Lifecycle stubs are not implementations of modules three/four or do_wait.
int do_wait(int pid, int *store)
{
    assert(current == initproc && pid == 0 && store == NULL);
    struct proc_struct *child = find_proc(2);
    assert(child != NULL && child->parent == initproc);
    assert(child->mm == NULL && child->tf->gpr.s0 == (uintptr_t)user_main);
    exec_init_created = 1;
    cprintf("[exec-test] init_main actually created user_main pid=2 PASS\n");
    current->state = PROC_SLEEPING; current->wait_state = WT_CHILD;
    schedule();
    panic("test wait stub unexpectedly resumed");
}
int do_yield(void) { panic("unused yield test stub"); }
int do_kill(int pid) { (void)pid; panic("unused kill test stub"); }

static int exec_test_exit(int error_code)
{
#if EXEC_TEST_CASE == 6 || EXEC_TEST_CASE == 7
    assert(exec_init_created && exec_phase == 1);
    assert(error_code == (EXEC_TEST_CASE == 6 ? -E_INVAL_ELF : -E_NO_MEM));
    assert(current->mm == NULL && current->pgdir == boot_pgdir_pa);
    assert((read_csr(satp) & SATP64_PPN) == (boot_pgdir_pa >> RISCV_PGSHIFT));
    assert(exec_old_freed && exec_snapshot_freed);
    exec_finish(EXEC_TEST_CASE == 6 ? "truncated ELF after detach calls do_exit" : "load OOM after detach calls do_exit");
#else
    cprintf("unexpected exit %d\n", error_code);
    panic("unexpected test exit");
#endif
    return -E_UNSPECIFIED;
}

static void exec_make_elf(unsigned char *b, uintptr_t entry, size_t memsz)
{
    memset(b, 0, 512);
    struct elfhdr *e = (void *)b;
    e->e_magic = ELF_MAGIC; e->e_elf[0] = 2; e->e_elf[1] = 1; e->e_elf[2] = 1;
    e->e_type = 2; e->e_machine = 243; e->e_version = 1;
    e->e_ehsize = sizeof(*e); e->e_phoff = sizeof(*e);
    e->e_phentsize = sizeof(struct proghdr); e->e_phnum = 1; e->e_entry = entry;
    struct proghdr *p = (void *)(b + sizeof(*e));
    p->p_type = ELF_PT_LOAD; p->p_flags = ELF_PF_R | ELF_PF_W | ELF_PF_X;
    p->p_offset = 256; p->p_va = entry; p->p_filesz = 12; p->p_memsz = memsz; p->p_align = 1;
    uint32_t instructions[] = {0x01200513, 0x00000073, 0x0000006f};
    memcpy(b + 256, instructions, sizeof(instructions));
}
static void exec_write(uintptr_t addr, const void *src, size_t len)
{
    while (len)
    {
        struct Page *page = get_page(current->mm->pgdir, addr, NULL);
        assert(page != NULL);
        size_t n = PGSIZE - PGOFF(addr); if (n > len) n = len;
        memcpy((char *)page2kva(page) + PGOFF(addr), src, n);
        addr += n; src = (const char *)src + n; len -= n;
    }
}
static void exec_drop_current(void)
{
    struct mm_struct *mm = current->mm;
    lsatp(boot_pgdir_pa); flush_tlb(); current->pgdir = boot_pgdir_pa; current->mm = NULL;
    assert(mm_count_dec(mm) == 0); icode_discard_mm(mm);
}
static void exec_expect_error(const char *name, size_t len, unsigned char *b, size_t size, int error)
{
    struct proc_struct before = *current;
    struct trapframe tf = *current->tf;
    uintptr_t satp = read_csr(satp);
    size_t pages = nr_free_pages();
    assert(do_execve(name, len, b, size) == error);
    assert(memcmp(&before, current, sizeof(before)) == 0);
    assert(memcmp(&tf, current->tf, sizeof(tf)) == 0);
    assert(satp == read_csr(satp) && pages == nr_free_pages());
}
static void exec_unit_tests(void)
{
    current->tf = &exec_unit_tf;
    memset(&exec_unit_tf, 0xa5, sizeof(exec_unit_tf));
    exec_make_elf(exec_target, 0x900020, 64);
    assert(kernel_execve("bad", exec_target, 63) == -E_INVAL_ELF);
    exec_target[0] = 0;
    assert(kernel_execve("bad", exec_target, sizeof(exec_target)) == -E_INVAL_ELF);
    exec_make_elf(exec_target, 0x900020, 64);
    cprintf("[exec-test] kernel_execve invalid/truncated ELF returns error PASS\n");
    const uintptr_t name_va = UTEXT + PGSIZE - 3, binary_va = UTEXT + 2 * PGSIZE - 9;
    exec_make_elf(exec_seed, UTEXT + 0x20, 5 * PGSIZE);
    for (int shared = 0; shared < 2; shared++)
    {
        assert(load_icode(exec_seed, sizeof(exec_seed)) == 0);
        struct mm_struct *old = current->mm;
        exec_write(name_va, "replace-old", 11);
        exec_write(binary_va, exec_target, sizeof(exec_target));
        clear_csr(sstatus, SSTATUS_SUM);
        assert(!(read_csr(sstatus) & SSTATUS_SUM));
        if (!shared)
        {
            exec_expect_error((char *)0, 1, (void *)binary_va, 512, -E_INVAL);
            exec_expect_error((char *)name_va, 0, (void *)binary_va, 512, -E_INVAL);
            exec_expect_error((char *)name_va, EXEC_NAME_MAX + 1, (void *)binary_va, 512, -E_TOO_BIG);
            exec_expect_error((char *)name_va, 11, (void *)binary_va, EXEC_IMAGE_MAX + 1, -E_TOO_BIG);
            exec_expect_error((char *)name_va, 11, (void *)binary_va, 63, -E_INVAL_ELF);
            exec_expect_error((char *)name_va, 11, (void *)(~(uintptr_t)0 - 15), 512, -E_INVAL);
            exec_expect_error("kernel pointer", 6, (void *)binary_va, 512, -E_INVAL);
            uintptr_t hole = UTEXT + 4 * PGSIZE;
            pte_t *pte = get_pte(old->pgdir, hole, 0); assert(pte != NULL && (*pte & PTE_V));
            pte_t saved = *pte;
            *pte &= ~PTE_U;
            exec_expect_error((char *)name_va, 11, (void *)hole, 512, -E_INVAL);
            *pte = (saved & ~(PTE_R | PTE_W)) | PTE_X;
            exec_expect_error((char *)name_va, 11, (void *)hole, 512, -E_INVAL);
            *pte = saved;
            page_remove(old->pgdir, hole);
            assert(user_mem_check(old, hole, 512, 0)); // VMA passes, PTE is absent.
            exec_expect_error((char *)name_va, 11, (void *)hole, 512, -E_INVAL);
            exec_page_budget = 0;
            exec_expect_error((char *)name_va, 11, (void *)binary_va, 512, -E_NO_MEM);
            exec_page_budget = -1;
            cprintf("[exec-test] invalid inputs/PTE holes/permissions/snapshot OOM preserve old image PASS\n");
        }
        if (shared) mm_count_inc(old); // Simulated second owner, not a fork test.
        exec_old_root = kva2page(old->pgdir); exec_old_freed = exec_snapshot_freed = 0; exec_capture = 1;
        assert(do_execve((char *)name_va, 11, (void *)binary_va, sizeof(exec_target)) == 0);
        assert(current->tf->epc == 0x900020);
        assert(strcmp(current->name, "replace-old") == 0 && exec_snapshot_freed);
        assert(!(read_csr(sstatus) & SSTATUS_SUM));
        if (shared)
        {
            assert(current->mm != old && mm_count(old) == 1 && !exec_old_freed);
            pte_t *p = get_pte(old->pgdir, binary_va, 0); assert(p && (*p & PTE_V));
            assert(mm_count_dec(old) == 0); icode_discard_mm(old);
        }
        else assert(exec_old_freed);
        exec_old_root = exec_snapshot = NULL;
        exec_drop_current();
    }
    exec_finish("cross-page old-mm input with SUM=0; last/shared-reference teardown");
}

void __real_syscall(void);
void __wrap_syscall(void)
{
    struct trapframe *tf = current->tf;
    assert(exec_init_created && current->pid == 2 && current->parent == initproc);
    assert(tf->cause == CAUSE_USER_ECALL && !(tf->status & SSTATUS_SPP));
    assert(current->mm != NULL && current->pgdir == PADDR(current->mm->pgdir));
    assert((read_csr(satp) & SATP64_PPN) == (current->pgdir >> RISCV_PGSHIFT));
#if EXEC_TEST_CASE == 1 || EXEC_TEST_CASE == 2
    assert(strcmp(current->name, EXEC_TEST_CASE == 1 ? "hello" : "pgdir") == 0);
    cprintf("[exec-test] selected %s, first user ecall cause=8 SPP=0 PASS\n", current->name);
    __real_syscall(); // Original module-one dispatcher remains in use.
    exec_finish("kernel_execve -> forkrets/sret startup");
#else
    if (exec_phase == 0)
    {
        assert(strcmp(current->name, "execinput") == 0 && tf->gpr.a0 == SYS_exec);
        exec_old_root = kva2page(current->mm->pgdir);
        exec_old_freed = exec_snapshot_freed = 0; exec_capture = 1;
        clear_csr(sstatus, SSTATUS_SUM);
        exec_phase = 1;
#if EXEC_TEST_CASE == 7
        exec_page_budget = 1; // Snapshot succeeds; new page-directory allocation fails.
#endif
        __real_syscall();
#if EXEC_TEST_CASE == 4
        assert(tf->gpr.a0 == 0 && current->tf->epc == 0x900020);
        assert(strcmp(current->name, "replace-old") == 0);
        assert(exec_old_freed && exec_snapshot_freed);
        cprintf("[exec-test] original SYS_exec installed staged old-user inputs with SUM=0 PASS\n");
#elif EXEC_TEST_CASE == 5
        assert((int)tf->gpr.a0 == -E_INVAL && !exec_old_freed);
#else
        panic("fatal exec unexpectedly returned");
#endif
        return;
    }
    assert(tf->gpr.a0 == SYS_getpid);
#if EXEC_TEST_CASE == 4
    assert(tf->epc == 0x900028 && strcmp(current->name, "replace-old") == 0);
    __real_syscall(); assert(tf->gpr.a0 == 2);
    exec_finish("ordinary SYS_exec trap return reached replacement U program");
#elif EXEC_TEST_CASE == 5
    assert((int)tf->gpr.a1 == -E_INVAL && strcmp(current->name, "execinput") == 0);
    exec_finish("invalid SYS_exec pointer returned to original U program");
#else
    panic("unexpected user continuation");
#endif
#endif
}

void exec_test_boot(void)
{
    exec_real_pmm = pmm_manager; exec_test_pmm = *pmm_manager;
    exec_test_pmm.alloc_pages = exec_alloc; exec_test_pmm.free_pages = exec_free;
    pmm_manager = &exec_test_pmm;
#if EXEC_TEST_CASE == 3
    exec_unit_tests();
#endif
}
