/* Test copy only: included after the exact production proc.c. No do_* stubs. */
#include <sbi.h>

static const struct pmm_manager *test_real_manager;
static struct pmm_manager test_manager;
static long test_page_budget = -1, test_heap_budget = -1;
static size_t test_page_calls, test_heap_calls, test_live_heap;
static struct Page *test_hold_page;
static bool test_parent_free_attempt;
static struct trapframe test_tf;

void *__real_kmalloc(size_t size);
void __real_kfree(void *ptr);
void *__wrap_kmalloc(size_t size)
{
    test_heap_calls++;
    if (test_heap_budget == 0) return NULL;
    if (test_heap_budget > 0) test_heap_budget--;
    void *ptr = __real_kmalloc(size);
    if (ptr != NULL) test_live_heap++;
    return ptr;
}
void __wrap_kfree(void *ptr)
{
    if (ptr != NULL) { assert(test_live_heap > 0); test_live_heap--; }
    __real_kfree(ptr);
}
static struct Page *test_alloc_pages(size_t n)
{
    test_page_calls++;
    if (test_page_budget == 0) return NULL;
    if (test_page_budget > 0) test_page_budget--;
    return test_real_manager->alloc_pages(n);
}
static void test_free_pages(struct Page *page, size_t n)
{
    if (page == test_hold_page && n == 1)
    {
        test_parent_free_attempt = 1;
        return; // Hold this one page to safely recover the reproduction.
    }
    test_real_manager->free_pages(page, n);
}

static unsigned char test_elf[1024] __attribute__((aligned(16)));
static void test_make_elf(void)
{
    memset(test_elf, 0, sizeof(test_elf));
    struct elfhdr *e = (void *)test_elf;
    e->e_magic = ELF_MAGIC;
    e->e_elf[0] = 2; e->e_elf[1] = 1; e->e_elf[2] = 1;
    e->e_type = 2; e->e_machine = 243; e->e_version = 1;
    e->e_ehsize = sizeof(*e); e->e_phoff = sizeof(*e);
    e->e_phentsize = sizeof(struct proghdr); e->e_phnum = 1;
    e->e_entry = UTEXT + 0x20;
    struct proghdr *p = (void *)(test_elf + e->e_phoff);
    p->p_type = ELF_PT_LOAD; p->p_flags = ELF_PF_R | ELF_PF_X;
    p->p_offset = 256; p->p_va = e->e_entry;
    p->p_filesz = 12; p->p_memsz = 64; p->p_align = 1;
    uint32_t instructions[] = {0x01200513, 0x00000073, 0x0000006f};
    memcpy(test_elf + 256, instructions, sizeof(instructions));
}
static void test_reset_tf(void) { memset(&test_tf, 0xa5, sizeof(test_tf)); }
static void test_drop_image(void)
{
    struct mm_struct *mm = current->mm;
    assert(mm != NULL && mm_count(mm) == 1);
    lsatp(boot_pgdir_pa); flush_tlb();
    current->mm = NULL; current->pgdir = boot_pgdir_pa;
    assert(mm_count_dec(mm) == 0);
    icode_discard_mm(mm); // Test owns this image; public exit is not under test.
    test_reset_tf();
}
static void test_expect_failure(unsigned char *binary, size_t size, int expected)
{
    size_t pages_before = nr_free_pages(), heap_before = test_live_heap;
    uintptr_t satp_before = read_csr(satp);
    struct trapframe before = *current->tf;
    struct proc_struct proc_before = *current;
    int ret = load_icode(binary, size);
    assert(ret == expected);
    assert(memcmp(current, &proc_before, sizeof(proc_before)) == 0);
    assert(memcmp(current->tf, &before, sizeof(before)) == 0);
    assert(read_csr(satp) == satp_before);
    assert(nr_free_pages() == pages_before && test_live_heap == heap_before);
}
static void test_bytes(struct mm_struct *mm, uintptr_t addr,
                       const unsigned char *data, size_t length)
{
    while (length != 0)
    {
        struct Page *page = get_page(mm->pgdir, addr, NULL);
        assert(page != NULL);
        size_t n = PGSIZE - PGOFF(addr);
        if (n > length) n = length;
        const unsigned char *mem = (unsigned char *)page2kva(page) + PGOFF(addr);
        if (data != NULL) { assert(memcmp(mem, data, n) == 0); data += n; }
        else for (size_t j = 0; j < n; j++) assert(mem[j] == 0);
        addr += n; length -= n;
    }
}
static void test_check_image(unsigned char *binary, size_t size)
{
    struct elfhdr e;
    memcpy(&e, binary, sizeof(e));
    struct mm_struct *mm = current->mm;
    assert(mm != NULL && mm_count(mm) == 1);
    assert(current->pgdir == PADDR(mm->pgdir));
    assert((read_csr(satp) & SATP64_PPN) == current->pgdir / PGSIZE);
    assert(current->tf->epc == e.e_entry && current->tf->gpr.sp == USTACKTOP);
    assert((current->tf->status & (SSTATUS_SPP | SSTATUS_SIE)) == 0);
    assert(current->tf->status & SSTATUS_SPIE);
    assert((current->tf->gpr.sp & 15) == 0);
    for (size_t i = PDX1(USERTOP - 1) + 1; i < NPDEENTRY; i++)
        assert(mm->pgdir[i] == boot_pgdir_va[i]);
    for (size_t i = 0; i < e.e_phnum; i++)
    {
        struct proghdr p;
        memcpy(&p, binary + e.e_phoff + i * e.e_phentsize, sizeof(p));
        if (p.p_type != ELF_PT_LOAD || p.p_memsz == 0) continue;
        test_bytes(mm, p.p_va, binary + p.p_offset, p.p_filesz);
        test_bytes(mm, p.p_va + p.p_filesz, NULL, p.p_memsz - p.p_filesz);
        for (uintptr_t a = ROUNDDOWN(p.p_va, PGSIZE); a < p.p_va + p.p_memsz; a += PGSIZE)
        {
            pte_t *pte = get_pte(mm->pgdir, a, 0);
            assert(pte != NULL && (*pte & PTE_V));
            if (p.p_flags & ELF_PF_R) assert(*pte & PTE_R);
            if (p.p_flags & ELF_PF_W) assert((*pte & (PTE_R | PTE_W)) == (PTE_R | PTE_W));
            if (p.p_flags & ELF_PF_X) assert(*pte & PTE_X);
            if (p.p_flags & 7) assert(*pte & PTE_U);
        }
    }
    uintptr_t bottom = USTACKTOP - USTACKSIZE;
    assert(get_page(mm->pgdir, bottom, NULL) == NULL);
    assert(!user_mem_check(mm, bottom, 1, 1));
    assert(user_mem_check(mm, bottom + PGSIZE, USTACKSIZE - PGSIZE, 1));
    for (uintptr_t a = bottom + PGSIZE; a < USTACKTOP; a += PGSIZE)
    {
        pte_t *pte = get_pte(mm->pgdir, a, 0);
        assert(pte != NULL && (*pte & (PTE_U | PTE_R | PTE_W | PTE_X)) == (PTE_U | PTE_R | PTE_W));
        test_bytes(mm, a, NULL, PGSIZE);
    }
}
#define TEST_REAL_ELF(name) do { \
    extern unsigned char _binary_obj___user_##name##_out_start[]; \
    extern unsigned char _binary_obj___user_##name##_out_size[]; \
    unsigned char *b = _binary_obj___user_##name##_out_start; \
    size_t s = (size_t)_binary_obj___user_##name##_out_size; \
    assert(load_icode(b, s) == 0); test_check_image(b, s); test_drop_image(); \
    cprintf("[module2] real ELF " #name " content/BSS/stack PASS\n"); \
} while (0)

static void test_bad_elfs(void)
{
    test_make_elf();
    test_expect_failure(NULL, sizeof(test_elf), -E_INVAL_ELF);
    test_expect_failure(test_elf, sizeof(struct elfhdr) - 1, -E_INVAL_ELF);
    struct elfhdr *e = (void *)test_elf;
    struct proghdr *p = (void *)(test_elf + sizeof(*e));
#define BAD_E(field, value) do { test_make_elf(); e->field = (value); test_expect_failure(test_elf, sizeof(test_elf), -E_INVAL_ELF); } while (0)
#define BAD_P(field, value) do { test_make_elf(); p->field = (value); test_expect_failure(test_elf, sizeof(test_elf), -E_INVAL_ELF); } while (0)
    BAD_E(e_magic, 0); BAD_E(e_elf[0], 1); BAD_E(e_elf[1], 2);
    BAD_E(e_type, 3); BAD_E(e_machine, 62); BAD_E(e_version, 0);
    BAD_E(e_ehsize, 0); BAD_E(e_phentsize, 1); BAD_E(e_phnum, 0);
    BAD_E(e_phnum, 65535); BAD_E(e_phoff, ~(uint64_t)0);
    BAD_E(e_entry, UTEXT); BAD_E(e_entry, USERTOP);
    BAD_P(p_filesz, 65); BAD_P(p_offset, ~(uint64_t)0);
    BAD_P(p_offset, sizeof(test_elf) - 4); BAD_P(p_memsz, ~(uint64_t)0);
    BAD_P(p_va, USERBASE - 1); BAD_P(p_va, USTACKTOP - USTACKSIZE);
    BAD_P(p_va, ~(uint64_t)0 - 31); BAD_P(p_align, 3);
    BAD_P(p_align, PGSIZE); BAD_P(p_flags, ELF_PF_R);
    BAD_P(p_type, 2); BAD_P(p_type, 3);
    test_make_elf(); e->e_phnum = 2; p[1] = p[0];
    test_expect_failure(test_elf, sizeof(test_elf), -E_INVAL_ELF);
    test_make_elf(); e->e_phnum = 2; p[1] = p[0];
    p[1].p_va = p[0].p_va - 1;
    test_expect_failure(test_elf, sizeof(test_elf), -E_INVAL_ELF);
    test_make_elf(); e->e_phnum = 2; p[1] = p[0];
    p[1].p_va = USTACKTOP - USTACKSIZE - 32;
    test_expect_failure(test_elf, sizeof(test_elf), -E_INVAL_ELF);
#undef BAD_E
#undef BAD_P
    cprintf("[module2] 30 malformed/boundary rejection cases PASS\n");
}

static void test_layouts(void)
{
    test_make_elf();
    struct elfhdr *e = (void *)test_elf;
    struct proghdr *p = (void *)(test_elf + sizeof(*e));
    e->e_phnum = 3;
    p[1] = p[0]; p[1].p_va = p[0].p_va + p[0].p_memsz;
    p[1].p_offset = 300; p[1].p_filesz = 7; p[1].p_memsz = 100;
    p[1].p_flags = ELF_PF_W;
    memset(test_elf + 300, 0x3c, 7);
    p[2] = p[1]; p[2].p_va = UTEXT + 2 * PTSIZE + 37;
    p[2].p_filesz = 0; p[2].p_memsz = PGSIZE + 11;
    struct proghdr temp = p[0]; p[0] = p[2]; p[2] = temp;
    assert(load_icode(test_elf, sizeof(test_elf)) == 0);
    test_check_image(test_elf, sizeof(test_elf));
    pte_t *pte = get_pte(current->mm->pgdir, e->e_entry, 0);
    assert((*pte & PTE_USER) == PTE_USER); // shared RX/RW boundary page
    test_drop_image();

    test_make_elf(); p[0].p_va = UTEXT + PGSIZE - 3;
    p[0].p_filesz = 12; p[0].p_memsz = PGSIZE + 19;
    e->e_entry = p[0].p_va;
    assert(load_icode(test_elf, sizeof(test_elf)) == 0);
    test_check_image(test_elf, sizeof(test_elf)); test_drop_image();

    test_make_elf(); e->e_phnum = 2;
    memset(&p[1], 0, sizeof(p[1])); p[1].p_type = ELF_PT_LOAD;
    p[1].p_va = ~(uint64_t)0; // Empty PT_LOAD has no virtual interval.
    unsigned char unaligned[sizeof(test_elf) + 1];
    memcpy(unaligned + 1, test_elf, sizeof(test_elf));
    assert(load_icode(unaligned + 1, sizeof(test_elf)) == 0);
    test_check_image(unaligned + 1, sizeof(test_elf));
    pte = get_pte(current->mm->pgdir, e->e_entry, 0);
    assert((*pte & PTE_USER) == (PTE_U | PTE_R | PTE_X | PTE_V));
    test_drop_image();

    test_make_elf(); e->e_phnum = 2; p[1] = p[0];
    p[1].p_va = UTEXT + 2 * PGSIZE; p[1].p_flags = 0;
    assert(load_icode(test_elf, sizeof(test_elf)) == 0);
    test_check_image(test_elf, sizeof(test_elf));
    pte = get_pte(current->mm->pgdir, p[1].p_va, 0);
    assert((*pte & PTE_U) == 0);
    test_drop_image();
    cprintf("[module2] shared-page/unsorted/pure-BSS/cross-page/no-access/unaligned/empty layouts PASS\n");
}

static void test_allocation_failures(void)
{
    test_make_elf();
    struct elfhdr *e = (void *)test_elf;
    struct proghdr *p = (void *)(test_elf + sizeof(*e));
    e->e_phnum = 2; p[1] = p[0];
    p[1].p_va = UTEXT + 2 * PTSIZE; p[1].p_memsz = 2 * PGSIZE;
    p[1].p_filesz = 0; p[1].p_flags = ELF_PF_R | ELF_PF_W;
    test_page_calls = test_heap_calls = 0;
    pmm_manager = &test_manager;
    assert(load_icode(test_elf, sizeof(test_elf)) == 0);
    size_t page_count = test_page_calls, heap_count = test_heap_calls;
    pmm_manager = test_real_manager;
    test_drop_image();
    for (size_t n = 0; n < page_count; n++)
    {
        test_page_budget = n; pmm_manager = &test_manager;
        test_expect_failure(test_elf, sizeof(test_elf), -E_NO_MEM);
        pmm_manager = test_real_manager; test_page_budget = -1;
    }
    for (size_t n = 0; n < heap_count; n++)
    {
        test_heap_budget = n;
        test_expect_failure(test_elf, sizeof(test_elf), -E_NO_MEM);
        test_heap_budget = -1;
    }
    cprintf("[module2] allocation rollback PASS: %lu page sites, %lu heap sites\n", page_count, heap_count);
}

static void test_exit_range_defects(void)
{
    struct mm_struct *mm = mm_create(); assert(mm != NULL);
    assert(setup_pgdir(mm) == 0);
    uintptr_t a = UTEXT, b = UTEXT + 2 * PTSIZE;
    assert(icode_map_region(mm, a, a + PGSIZE, VM_READ, a) == 0);
    assert(icode_map_region(mm, b, b + PGSIZE, VM_READ, b) == 0);
    unmap_range(mm->pgdir, a, a + PGSIZE);
    unmap_range(mm->pgdir, b, b + PGSIZE);
    pde_t root = mm->pgdir[PDX1(a)];
    pde_t *pd = page2kva(pde2page(root));
    test_hold_page = pde2page(root); test_parent_free_attempt = 0;
    pmm_manager = &test_manager;
    exit_range(mm->pgdir, a, a + PGSIZE);
    pmm_manager = test_real_manager; test_hold_page = NULL;
    assert(test_parent_free_attempt && mm->pgdir[PDX1(a)] == 0);
    assert(pd[PDX0(b)] & PTE_V); // public code attempted to free a nonempty parent
    mm->pgdir[PDX1(a)] = root; // held page was never freed; safe recovery
    icode_discard_mm(mm);

    mm = mm_create(); assert(mm != NULL); assert(setup_pgdir(mm) == 0);
    assert(icode_map_region(mm, a, a + PGSIZE, VM_READ, a) == 0);
    unmap_range(mm->pgdir, a, a + PGSIZE);
    exit_range(mm->pgdir, USERBASE, a + PGSIZE);
    assert(mm->pgdir[PDX1(a)] & PTE_V);
    pd = page2kva(pde2page(mm->pgdir[PDX1(a)]));
    for (size_t i = 0; i < NPDEENTRY; i++) assert(pd[i] == 0);
    icode_discard_mm(mm);
    cprintf("[module2] public exit_range premature-free and empty-parent-leak REPRODUCED\n");
}

void __wrap_syscall(void)
{
    assert(current == initproc && current->mm != NULL);
    struct trapframe *tf = current->tf;
    assert(tf->cause == CAUSE_USER_ECALL && !(tf->status & SSTATUS_SPP));
    assert(tf->epc == UTEXT + 0x28 && tf->gpr.sp == USTACKTOP);
    assert(tf->gpr.a0 == SYS_getpid);
    cprintf("[module2] U-mode ecall via unchanged trapentry PASS\n");
    cprintf("[module2] ALL SPECIALIST CHECKS PASS (not full Lab5)\n");
    sbi_shutdown();
    panic("test shutdown returned");
}

void module2_tests(void)
{
    test_real_manager = pmm_manager; test_manager = *pmm_manager;
    test_manager.alloc_pages = test_alloc_pages; test_manager.free_pages = test_free_pages;
    struct proc_struct *fresh = alloc_proc(); assert(fresh != NULL);
    assert(fresh->state == PROC_UNINIT && fresh->pid == -1 && fresh->pgdir == 0);
    assert(fresh->mm == NULL && fresh->parent == NULL && fresh->tf == NULL);
    assert(fresh->exit_code == 0 && fresh->wait_state == 0);
    assert(fresh->cptr == NULL && fresh->yptr == NULL && fresh->optr == NULL);
    assert(list_empty(&fresh->list_link) && list_empty(&fresh->hash_link));
    kfree(fresh);
    assert(initproc->tf->gpr.s0 == (uintptr_t)init_main);
    assert(initproc->tf->epc == (uintptr_t)kernel_thread_entry);
    assert((initproc->tf->status & (SSTATUS_SPP | SSTATUS_SPIE | SSTATUS_SIE)) == (SSTATUS_SPP | SSTATUS_SPIE));
    cprintf("[module2] PCB fields and kernel-thread context PASS\n");
    idleproc->tf = &test_tf; test_reset_tf();
    test_make_elf();
    struct mm_struct invalid_mm;
    current->mm = &invalid_mm;
    test_expect_failure(test_elf, sizeof(test_elf), -E_INVAL);
    current->mm = NULL;
    current->pgdir = 0;
    test_expect_failure(test_elf, sizeof(test_elf), -E_INVAL);
    current->pgdir = boot_pgdir_pa;
    current->tf = NULL;
    assert(load_icode(test_elf, sizeof(test_elf)) == -E_INVAL);
    current->tf = &test_tf;
    cprintf("[module2] caller precondition rejection PASS\n");
    // Warm SLOB before strict page accounting; all later frees must balance.
    for (int i = 0; i < 2; i++)
    { test_make_elf(); assert(load_icode(test_elf, sizeof(test_elf)) == 0); test_drop_image(); }
    size_t pages_before = nr_free_pages(), heap_before = test_live_heap;
    test_bad_elfs(); test_layouts(); test_allocation_failures(); test_exit_range_defects();
    TEST_REAL_ELF(badarg); TEST_REAL_ELF(badsegment); TEST_REAL_ELF(divzero);
    TEST_REAL_ELF(exit); TEST_REAL_ELF(faultread); TEST_REAL_ELF(faultreadkernel);
    TEST_REAL_ELF(forktest); TEST_REAL_ELF(forktree); TEST_REAL_ELF(hello);
    TEST_REAL_ELF(pgdir); TEST_REAL_ELF(softint); TEST_REAL_ELF(spin);
    TEST_REAL_ELF(testbss); TEST_REAL_ELF(waitkill); TEST_REAL_ELF(yield);
    assert(nr_free_pages() == pages_before && test_live_heap == heap_before);
    cprintf("[module2] aggregate page/heap balance PASS\n");
    idleproc->tf = NULL;
    current = initproc;
    test_make_elf(); assert(load_icode(test_elf, sizeof(test_elf)) == 0);
    forkrets(current->tf); // Harness only: production kernel_execve is not implemented.
    panic("test U-mode entry returned");
}
