#ifndef __KERN_SCHEDULE_SCHED_CHALLENGE_TEST_H__
#define __KERN_SCHEDULE_SCHED_CHALLENGE_TEST_H__

struct sched_class;

// Challenge 1: 对当前调度类运行共享测试用例并输出指标
void sched_challenge_test(struct sched_class *cls);

#endif /* !__KERN_SCHEDULE_SCHED_CHALLENGE_TEST_H__ */
