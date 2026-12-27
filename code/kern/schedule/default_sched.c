#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>

// lab6 function2 2413396 Round Robin Scheduling
// RR 用一个双向循环链表 run_list 组织可运行进程：enqueue 加到队尾，
// pick_next 取队首，实现"时间片轮转"的 FIFO 效果。
static void
RR_init(struct run_queue *rq)
{
    list_init(&(rq->run_list));
    rq->proc_num = 0;
    if (rq->max_time_slice <= 0)
    {
        rq->max_time_slice = MAX_TIME_SLICE;
    }
}

// 当进程被唤醒、创建或者schedule时，enqueue 将它加入调度队列
static void
RR_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == NULL);
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice)
    {
        proc->time_slice = rq->max_time_slice;  // 重置时间片
    }
    // 加到队尾（head 的 prev），保持 FIFO
    list_add_before(&(rq->run_list), &(proc->run_link));
    proc->rq = rq;
    rq->proc_num++;
}

// 当进程被取出、抢占、阻塞或者退出时，dequeue 将它从调度队列中移除
static void
RR_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && rq->proc_num > 0);
    list_del_init(&(proc->run_link));   // 从运行队列中移除
    proc->rq = NULL;
    rq->proc_num--;
}

// pick_next 从调度队列中选择下一个可运行进程，返回 NULL 表示没有可运行进程
static struct proc_struct *
RR_pick_next(struct run_queue *rq)
{
    if (list_empty(&(rq->run_list)))
    {
        return NULL;
    }
    // 取队首，schedule() 会在 pick_next 之后立即 dequeue 它
    return le2proc(list_next(&(rq->run_list)), run_link);
}

// 处理当前进程的时间片，每次调用时间片减1，时间片用完则设置 need_resched
static void
RR_proc_tick(struct run_queue *rq, struct proc_struct *proc)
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

// 调度类结构体，包含调度类的名称和各个操作函数指针
struct sched_class default_sched_class = {
    .name = "RR_scheduler",
    .init = RR_init,
    .enqueue = RR_enqueue,
    .dequeue = RR_dequeue,
    .pick_next = RR_pick_next,
    .proc_tick = RR_proc_tick,
};
