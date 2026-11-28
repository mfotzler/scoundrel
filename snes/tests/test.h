/* The host test harness for the rules module: check macros, a failure count, and a summary.
 *
 * The rules module is ported to a CPU that cannot run our tests for us, so the tests are the
 * specification as much as the rules are. Keep the checks readable: one expression each, and the
 * failure line names the expression that failed, not just the file and line.
 */
#ifndef SCOUNDREL_TESTS_TEST_H
#define SCOUNDREL_TESTS_TEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

static size_t tests_run;
static size_t tests_failed;

/* Every check is counted, so a test that quietly stops running its assertions is a failure. */
static inline void test_report(const char *expression, int line, bool passed) {
  tests_run++;
  if (passed) {
    return;
  }
  tests_failed++;
  fprintf(stderr, "    %s:%d: %s\n", __FILE__, line, expression);
}

#define CHECK(expression) test_report(#expression, __LINE__, (expression))

/* Numbers are compared as integers, which is all the rules use. Cards have their own check. */
#define CHECK_EQ(actual, expected)                                                               \
  test_report(#actual " == " #expected, __LINE__, (bool)((uint64_t)(actual) == (uint64_t)(expected)))
#define CHECK_NE(actual, unexpected)                                                             \
  test_report(#actual " != " #unexpected, __LINE__,                                              \
              (bool)((uint64_t)(actual) != (uint64_t)(unexpected)))

/* Two cards are the same card when their suit and rank match, which is the only identity a card
 * has in the rules. */
#define CHECK_CARD(actual, expected)                                                             \
  test_report(#actual " == " #expected, __LINE__, is_same_card((actual), (expected)))

/* A rule that refuses an action says why with a reason id, and a rule that fails without one is a
 * bug even when it refuses for the right reason. */
#define CHECK_REFUSED(action, reason) test_report(#action " refused with " #reason, __LINE__, \
                                                  (action) == (reason))
#define CHECK_ACCEPTED(action) test_report(#action " accepted", __LINE__, (action) == REASON_OK)

static inline int test_summary(void) {
  if (tests_failed == 0) {
    printf("  %zu checks passed\n", tests_run);
    return 0;
  }
  printf("  %zu of %zu checks failed\n", tests_failed, tests_run);
  return 1;
}

#endif /* SCOUNDREL_TESTS_TEST_H */
