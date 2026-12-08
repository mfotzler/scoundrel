/* The host test harness for the rules: check macros, a failure count, and a summary.
 *
 * The rules are ported to a CPU that cannot run our tests for us, so the tests are the
 * specification as much as the rules are. Keep the checks readable: one expression each, and the
 * failure line names the expression that failed, not just the file and line.
 */
#ifndef SCOUNDREL_TEST_H
#define SCOUNDREL_TEST_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

static size_t tests_run;
static size_t tests_failed;

/* A runner that reads named cases names the one it is running, so a failure in a long run says
   which case it came from and not only which expression. */
static const char *tests_case;

static inline void test_case(const char *name) {
    tests_case = name;
}

/* Every check is counted, so a test that quietly stops running its assertions is a failure. */
static inline void test_report(const char *expression, int line, int passed) {
    tests_run++;
    if (passed) {
        return;
    }
    tests_failed++;
    if (tests_case != NULL) {
        fprintf(stderr, "    %s:%d: %s: %s\n", __FILE__, line, tests_case, expression);
        return;
    }
    fprintf(stderr, "    %s:%d: %s\n", __FILE__, line, expression);
}

#define CHECK(expression) test_report(#expression, __LINE__, (expression))

/* Numbers are compared as integers, which is all the rules use. Cards have their own check. */
#define CHECK_EQ(actual, expected) \
    test_report(#actual " == " #expected, __LINE__, (int)((uint64_t)(actual) == (uint64_t)(expected)))
#define CHECK_NE(actual, unexpected) \
    test_report(#actual " != " #unexpected, __LINE__, (int)((uint64_t)(actual) != (uint64_t)(unexpected)))

/* Two cards are the same card when they are the same byte, which is the only identity a card has
 * in the rules. */
#define CHECK_CARD(actual, expected) \
    test_report(#actual " == " #expected, __LINE__, is_same_card((actual), (expected)))

/* An action says whether it was accepted by returning 0, and by -1 when the rules refuse it. The
 * reason is a question the user interface asks the rules back - can_avoid, can_engage_card,
 * can_complete_room - so the predicates are checked against the actions, and not traded for reason
 * ids the cartridge never prints. */
#define CHECK_ACCEPTED(action) test_report(#action " accepted", __LINE__, (action) == 0)
#define CHECK_REFUSED(action) test_report(#action " refused", __LINE__, (action) == -1)

/* A rule that refuses has to say so through its predicate as well as through the action, because
 * the screen asks the predicate which of its messages to show. */
#define CHECK_CAN(predicate) test_report(#predicate " says it may", __LINE__, (predicate))
#define CHECK_CANNOT(predicate) test_report(#predicate " says it may not", __LINE__, !(predicate))

static inline int test_summary(void) {
    if (tests_failed == 0) {
        printf("  %lu checks passed\n", (unsigned long)tests_run);
        return 0;
    }
    printf("  %lu of %lu checks failed\n", (unsigned long)tests_failed, (unsigned long)tests_run);
    return 1;
}

#endif /* SCOUNDREL_TEST_H */
