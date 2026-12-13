#ifndef __KERN_SYNC_DEADLOCK_TEST_H__
#define __KERN_SYNC_DEADLOCK_TEST_H__

/*
 * Challenge 1 test entry. It is not called on the default boot path; the
 * scripts in tests/deadlock/ build a separate kernel that calls it from
 * init_main. `name` selects one scenario, "all" runs the non-fatal suite.
 */
void deadlock_test_run(const char *name);

#endif /* !__KERN_SYNC_DEADLOCK_TEST_H__ */
