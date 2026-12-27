#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>
#include <stdio.h>

// lab6 function3 2413671 Stride Scheduling
#define BIG_STRIDE 0x7FFFFFFFU

// 比较两个进程的步长，返回值 <0 表示 a 的步长小于 b 的步长
static int
proc_stride_comp_f(void *a, void *b)
{
    struct proc_struct *pa = le2proc(a, lab6_run_pool); // 通过 lab6_run_pool 成员获取 proc_struct 指针
    struct proc_struct *pb = le2proc(b, lab6_run_pool);
    // 计算步长差值
    uint32_t diff = pa->lab6_stride - pb->lab6_stride;
    if (diff == 0)  
    {
        return 0;
    }
    // 如果 diff > BIG_STRIDE，说明 diff < 0 溢出，即 pa->lab6_stride < pb->lab6_stride
    return diff > BIG_STRIDE ? -1 : 1;  
}

static void
stride_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->lab6_run_pool = NULL;
    rq->proc_num = 0;
    if (rq->max_time_slice <= 0)
    {
        rq->max_time_slice = MAX_TIME_SLICE;
    }
}

static void
stride_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == NULL);
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice)
    {
        proc->time_slice = rq->max_time_slice;
    }
    // 将进程加入调度池（skew heap），保持步长最小的进程在根节点
    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool, &proc->lab6_run_pool, proc_stride_comp_f);
    proc->rq = rq;
    rq->proc_num++;
}

static void
stride_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && rq->proc_num > 0 && rq->lab6_run_pool != NULL);
    // 将进程从调度池中移除，重新调整堆结构，保持步长最小的进程在根节点
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool, &proc->lab6_run_pool, proc_stride_comp_f);
    skew_heap_init(&proc->lab6_run_pool);   // 重置进程的调度池节点
    proc->rq = NULL;
    rq->proc_num--;
}

// 选择步长最小的进程作为下一个运行的进程
static struct proc_struct *
stride_pick_next(struct run_queue *rq)
{
    if (rq->lab6_run_pool == NULL)
    {
        return NULL;
    }
    // 获取调度池根节点对应的进程，该进程的步长最小
    struct proc_struct *proc = le2proc(rq->lab6_run_pool, lab6_run_pool);
    uint32_t priority = proc->lab6_priority;
    // 计算步长增量pass，优先级越高增量越小
    // 如果优先级为0，则使用最大步长BIG_STRIDE，保证步长不会溢出，否则使用BIG_STRIDE / priority计算步长增量
    uint32_t pass = priority == 0 ? BIG_STRIDE : BIG_STRIDE / priority; 
    proc->lab6_stride += pass == 0 ? 1U : pass; // stride += pass，保证步长不会为0（至少增加unsigned int 1）
    return proc;
}

static void
stride_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    (void)rq;
    if (proc->time_slice > 0)
    {
        proc->time_slice--;
    }
    if (proc->time_slice <= 0)
    {
        proc->need_resched = 1;
    }
}

struct sched_class stride_sched_class = {
    .name = "stride_scheduler",
    .init = stride_init,
    .enqueue = stride_enqueue,
    .dequeue = stride_dequeue,
    .pick_next = stride_pick_next,
    .proc_tick = stride_proc_tick,
};
