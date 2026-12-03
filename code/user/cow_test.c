#include <stdio.h>
#include <ulib.h>

static volatile int shared = 0x1111;
static int array[1024];

static void
check(const char *name, int ok)
{
    cprintf("cow_test: %s %s\n", name, ok ? "PASS" : "FAIL");
    if (!ok)
    {
        exit(1);
    }
}

static int
wait_child(int pid)
{
    int code = -1;
    if (waitpid(pid, &code) != 0)
    {
        exit(1);
    }
    return code;
}

int
main(void)
{
    int pid, code;

    cprintf("cow_test start\n");

    shared = 0x1111;
    if ((pid = fork()) < 0) exit(1);
    if (pid == 0)
    {
        shared = 0x2222;
        exit(shared == 0x2222 ? 0 : 2);
    }
    code = wait_child(pid);
    check("child-write-isolation", code == 0 && shared == 0x1111);

    shared = 0x3333;
    if ((pid = fork()) < 0) exit(1);
    if (pid == 0)
    {
        if (shared != 0x3333) exit(3);
        shared = 0x4444;
        exit(0);
    }
    code = wait_child(pid);
    check("parent-write-isolation", code == 0 && shared == 0x3333);

    for (int i = 0; i < 1024; i++)
    {
        array[i] = i;
    }
    if ((pid = fork()) < 0) exit(1);
    if (pid == 0)
    {
        array[0] = -1;
        array[1023] = -2;
        exit(0);
    }
    code = wait_child(pid);
    check("array-isolation", code == 0 && array[0] == 0 && array[1023] == 1023);

    shared = 0x55;
    int children_ok = 1;
    for (int i = 0; i < 3; i++)
    {
        if ((pid = fork()) < 0) exit(1);
        if (pid == 0)
        {
            shared = 0x100 + i;
            exit(0);
        }
        if (wait_child(pid) != 0) children_ok = 0;
    }
    check("multi-child-exit", children_ok);
    check("multi-child-isolation", shared == 0x55);

    shared = 0x10;
    if ((pid = fork()) < 0) exit(1);
    if (pid == 0)
    {
        if (shared != 0x10) exit(4);
        int child = fork();
        if (child < 0) exit(5);
        if (child == 0)
        {
            shared = 0x30;
            exit(0);
        }
        if (wait_child(child) != 0) exit(6);
        exit(shared == 0x10 ? 0 : 7);
    }
    code = wait_child(pid);
    check("nested-fork", code == 0 && shared == 0x10);

    shared = 0x77;
    if ((pid = fork()) < 0) exit(1);
    if (pid == 0) exit(0);
    if (wait_child(pid) != 0) exit(1);
    shared = 0x88;
    check("last-cow-write", shared == 0x88);

    cprintf("cow_test pass\n");
    return 0;
}
