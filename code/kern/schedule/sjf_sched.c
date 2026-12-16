#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>

// Challenge 1: SJF 非抢占式最短作业优先调度
static void
sjf_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
    rq->lab6_run_pool = NULL;
}

static void
sjf_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == NULL);
    list_add_before(&rq->run_list, &proc->run_link);
    proc->rq = rq;
    rq->proc_num++;
}

static void
sjf_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq);
    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *
sjf_pick_next(struct run_queue *rq)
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
        if (best == NULL || p->sched_burst < best->sched_burst)
        {
            best = p;
        }
        le = list_next(le);
    }
    return best;
}

static void
sjf_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    (void)rq;
    (void)proc;
    // Challenge 1: SJF 非抢占，不在时钟节拍中设置 need_resched
}

struct sched_class sjf_sched_class = {
    .name = "sjf_scheduler",
    .init = sjf_init,
    .enqueue = sjf_enqueue,
    .dequeue = sjf_dequeue,
    .pick_next = sjf_pick_next,
    .proc_tick = sjf_proc_tick,
};
