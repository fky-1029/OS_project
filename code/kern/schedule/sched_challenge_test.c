#include <defs.h>
#include <list.h>
#include <proc.h>
#include <sched.h>
#include <default_sched.h>
#include <sched_challenge_test.h>
#include <stdio.h>
#include <string.h>

// Challenge 1: FIFO/SJF/SRTF 共享负载测试
#define TEST_MAX_PROCS 5

struct test_proc
{
    int pid;
    int arrival;
    int burst;
};

struct test_workload
{
    const char *name;
    int count;
    struct test_proc procs[TEST_MAX_PROCS];
    int expected_fifo[TEST_MAX_PROCS];
    int expected_sjf[TEST_MAX_PROCS];
    int expected_srtf[TEST_MAX_PROCS];
};

static const struct test_workload workloads[] = {
    {
        .name = "same_arrival_diff_burst",
        .count = 4,
        .procs = {
            {1, 0, 7},
            {2, 0, 3},
            {3, 0, 5},
            {4, 0, 1},
        },
        .expected_fifo = {1, 2, 3, 4},
        .expected_sjf = {4, 2, 3, 1},
        .expected_srtf = {4, 2, 3, 1},
    },
    {
        .name = "staggered_long_short",
        .count = 3,
        .procs = {
            {1, 0, 8},
            {2, 1, 3},
            {3, 2, 1},
        },
        .expected_fifo = {1, 2, 3},
        .expected_sjf = {1, 3, 2},
        .expected_srtf = {3, 2, 1},
    },
    {
        .name = "long_continuous_short",
        .count = 5,
        .procs = {
            {1, 0, 20},
            {2, 0, 2},
            {3, 1, 2},
            {4, 2, 2},
            {5, 3, 2},
        },
        .expected_fifo = {1, 2, 3, 4, 5},
        .expected_sjf = {2, 3, 4, 5, 1},
        .expected_srtf = {2, 3, 4, 5, 1},
    },
    {
        .name = "equal_burst_tie",
        .count = 3,
        .procs = {
            {1, 2, 3},
            {2, 2, 3},
            {3, 2, 3},
        },
        .expected_fifo = {1, 2, 3},
        .expected_sjf = {1, 2, 3},
        .expected_srtf = {1, 2, 3},
    },
    {
        .name = "single_idle_boundary",
        .count = 1,
        .procs = {
            {1, 2, 1},
        },
        .expected_fifo = {1},
        .expected_sjf = {1},
        .expected_srtf = {1},
    },
};

static int
mock_index(struct proc_struct *procs, int n, struct proc_struct *p)
{
    int i;
    for (i = 0; i < n; i++)
    {
        if (&procs[i] == p)
        {
            return i;
        }
    }
    return -1;
}

// 在同一个共享负载上模拟当前调度类
static void
run_workload(struct sched_class *cls, const struct test_workload *w)
{
    static struct proc_struct procs[TEST_MAX_PROCS];
    struct run_queue rq;
    int start[TEST_MAX_PROCS];
    int finish[TEST_MAX_PROCS];
    int arrived[TEST_MAX_PROCS];
    int finish_order[TEST_MAX_PROCS];
    int i, n, t, finished, finished_count, context_switches;
    int sum_wait, sum_turnaround, sum_response;
    int order_ok, queue_ok, total_ticks;
    const int *expected = NULL;
    struct proc_struct *old_current = current;

    n = w->count;
    t = 0;
    finished = 0;
    finished_count = 0;
    context_switches = 0;
    memset(procs, 0, sizeof(procs));
    for (i = 0; i < n; i++)
    {
        procs[i].state = PROC_RUNNABLE;
        procs[i].pid = w->procs[i].pid;
        procs[i].runs = 0;
        procs[i].need_resched = 0;
        procs[i].rq = NULL;
        list_init(&procs[i].run_link);
        procs[i].sched_burst = w->procs[i].burst;
        procs[i].sched_remaining = w->procs[i].burst;
        start[i] = -1;
        finish[i] = -1;
        arrived[i] = 0;
    }

    cls->init(&rq);
    current = NULL;

    while (finished < n && t < 10000)
    {
        // 到达时刻入队
        for (i = 0; i < n; i++)
        {
            if (!arrived[i] && w->procs[i].arrival == t)
            {
                arrived[i] = 1;
                cls->enqueue(&rq, &procs[i]);
            }
        }

        // 当前没有运行进程时进行调度
        if (current == NULL)
        {
            struct proc_struct *next = cls->pick_next(&rq);
            if (next != NULL)
            {
                cls->dequeue(&rq, next);
                current = next;
                context_switches++;
                i = mock_index(procs, n, next);
                if (i >= 0 && start[i] < 0)
                {
                    start[i] = t;
                }
            }
        }

        // 当前进程请求重新调度时模拟一次 schedule
        if (current != NULL && current->need_resched)
        {
            struct proc_struct *prev = current;
            current->need_resched = 0;
            if (current->state == PROC_RUNNABLE)
            {
                cls->enqueue(&rq, current);
            }
            struct proc_struct *next = cls->pick_next(&rq);
            if (next != NULL)
            {
                cls->dequeue(&rq, next);
                current = next;
                if (next != prev)
                {
                    context_switches++;
                }
                i = mock_index(procs, n, next);
                if (i >= 0 && start[i] < 0)
                {
                    start[i] = t;
                }
            }
            else
            {
                current = NULL;
            }
        }

        // 当前进程运行一个时钟节拍
        if (current != NULL)
        {
            i = mock_index(procs, n, current);
            if (i >= 0 && start[i] < 0)
            {
                start[i] = t;
            }

            cls->proc_tick(&rq, current);
            if (cls != &srtf_sched_class)
            {
                if (current->sched_remaining > 0)
                {
                    current->sched_remaining--;
                }
            }

            if (current->sched_remaining == 0)
            {
                finish[i] = t + 1;
                finish_order[finished_count++] = procs[i].pid;
                finished++;
                current->state = PROC_ZOMBIE;
                current = NULL;
            }
        }
        t++;
    }

    total_ticks = t;
    queue_ok = (finished == n && rq.proc_num == 0 && current == NULL);

    if (cls == &fifo_sched_class)
    {
        expected = w->expected_fifo;
    }
    else if (cls == &sjf_sched_class)
    {
        expected = w->expected_sjf;
    }
    else if (cls == &srtf_sched_class)
    {
        expected = w->expected_srtf;
    }

    order_ok = (expected != NULL && finished == n);
    if (order_ok)
    {
        for (i = 0; i < n; i++)
        {
            if (finish_order[i] != expected[i])
            {
                order_ok = 0;
                break;
            }
        }
    }

    sum_wait = 0;
    sum_turnaround = 0;
    sum_response = 0;
    for (i = 0; i < n; i++)
    {
        if (finish[i] >= 0)
        {
            sum_wait += finish[i] - w->procs[i].arrival - w->procs[i].burst;
            sum_turnaround += finish[i] - w->procs[i].arrival;
            sum_response += start[i] - w->procs[i].arrival;
        }
    }

    cprintf("[SchedTest] workload=%s algorithm=%s finished=%d/%d ticks=%d\n",
            w->name, cls->name, finished, n, total_ticks);
    for (i = 0; i < n; i++)
    {
        if (finish[i] < 0)
        {
            cprintf("  pid=%d arrival=%d burst=%d NOT_FINISHED\n",
                    w->procs[i].pid, w->procs[i].arrival, w->procs[i].burst);
            continue;
        }
        cprintf("  pid=%d arrival=%d burst=%d start=%d finish=%d wait=%d turnaround=%d response=%d\n",
                w->procs[i].pid, w->procs[i].arrival, w->procs[i].burst,
                start[i], finish[i],
                finish[i] - w->procs[i].arrival - w->procs[i].burst,
                finish[i] - w->procs[i].arrival,
                start[i] - w->procs[i].arrival);
    }
    cprintf("  avg_wait=%d avg_turnaround=%d avg_response=%d\n",
            finished ? sum_wait / finished : 0,
            finished ? sum_turnaround / finished : 0,
            finished ? sum_response / finished : 0);
    cprintf("  throughput=%d/%d context_switches=%d queue_check=%s order_check=%s\n",
            finished, total_ticks, context_switches,
            queue_ok ? "PASS" : "FAIL",
            expected == NULL ? "SKIP" : (order_ok ? "PASS" : "FAIL"));

    current = old_current;
}

// Challenge 1: 测试当前 sched_init() 选中的算法，一次只运行一个调度类
void
sched_challenge_test(struct sched_class *cls)
{
    unsigned int i;
    if (cls == NULL)
    {
        cprintf("[SchedTest] error: sched_class is NULL\n");
        return;
    }
    if (cls != &fifo_sched_class && cls != &sjf_sched_class &&
        cls != &srtf_sched_class)
    {
        cprintf("[SchedTest] skip algorithm=%s (not challenge 1 sched class)\n",
                cls->name);
        return;
    }

    cprintf("[SchedTest] begin algorithm=%s\n", cls->name);
    for (i = 0; i < sizeof(workloads) / sizeof(workloads[0]); i++)
    {
        run_workload(cls, &workloads[i]);
    }
    cprintf("[SchedTest] end algorithm=%s\n", cls->name);
}
