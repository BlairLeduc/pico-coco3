/* test_skeleton.c — M0 (design.md §6). Compiles the core's headers with
 * the system compiler and no Pico SDK, so an SDK #include in one of them
 * fails the host build (EL §2.1), and checks config.h's sizes against each
 * other. */

#include "coco3.h"
#include "config.h"
#include "hot.h"
#include "test_util.h"

/* A host build is tier 0: the macros must leave an ordinary function and
 * an ordinary table. */
static int COCO3_HOT2(hot_identity)(int x) { return x; }
static const int COCO3_HOT2_DATA(hot_table)[2] = { 7, 9 };

int main(void) {
    CHECK(hot_identity(42) == 42, "COCO3_HOT2 changed the function");
    CHECK(hot_table[0] == 7 && hot_table[1] == 9, "COCO3_HOT2_DATA changed the table");

    CHECK(COCO3_PAGE_COUNT * COCO3_PAGE_SIZE == COCO3_ADDR_SPACE,
          "%u pages of %u bytes", COCO3_PAGE_COUNT, COCO3_PAGE_SIZE);
    CHECK(COCO3_IO_PAGE == COCO3_PAGE_COUNT - 1u,
          "the I/O page is not the last, where the vectors are");
    CHECK(sizeof(((coco3_t *)0)->page) / sizeof(page_t) == COCO3_PAGE_COUNT,
          "the page table is not one entry a page");

    TEST_DONE();
}
