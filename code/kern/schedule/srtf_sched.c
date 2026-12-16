#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>

// Challenge 1: SRTF 抢占式最短剩余时间优先调度
static void
srtf_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
    rq->lab6_run_pool = NULL;
}

static void
srtf_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == NULL);
    list_add_before(&rq->run_list, &proc->run_link);
    proc->rq = rq;
    rq->proc_num++;

    // 新进程剩余时间更短时，请求抢占当前运行进程
    if (proc != current && current != NULL &&
        proc->sched_remaining < current->sched_remaining)
    {
        current->need_resched = 1;
    }
}

static void
srtf_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq);
    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *
srtf_pick_next(struct run_queue *rq)
{
    if (list_empty(&rq->run_list))
    {
        return NULL;
    }

    struct proc_struct *best = NULL;
    list_entry_t *le = list_next(&rq->run_list);
    while (le != &rq->run_list)
    {
        struct proc_struct *p = le2proc(le, run_link);
        if (best == NULL || p->sched_remaining < best->sched_remaining)
        {
            best = p;
        }
        le = list_next(le);
    }
    return best;
}

static void
srtf_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc == NULL)
    {
        return;
    }

    if (proc->sched_remaining > 0)
    {
        proc->sched_remaining--;
    }
    if (proc->sched_remaining == 0)
    {
        proc->need_resched = 1;
        return;
    }

    // 队列中存在剩余时间更短的进程时请求抢占
    list_entry_t *le = list_next(&rq->run_list);
    while (le != &rq->run_list)
    {
        struct proc_struct *p = le2proc(le, run_link);
        if (p->sched_remaining < proc->sched_remaining)
        {
            proc->need_resched = 1;
            break;
        }
        le = list_next(le);
    }
}

struct sched_class srtf_sched_class = {
    .name = "srtf_scheduler",
    .init = srtf_init,
    .enqueue = srtf_enqueue,
    .dequeue = srtf_dequeue,
    .pick_next = srtf_pick_next,
    .proc_tick = srtf_proc_tick,
};
