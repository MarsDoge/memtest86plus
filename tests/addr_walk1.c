// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2020-2022 Martin Whitaker.
//
// Derived from an extract of memtest86+ test.c:
//
// MemTest86+ V5 Specific code (GPL V2.0)
// By Samuel DEMEULEMEESTER, sdemeule@memtest.org
// http://www.canardpc.com - http://www.memtest.org
// ----------------------------------------------------
// test.c - MemTest-86  Version 3.4
//
// Released under version 2 of the Gnu Public License.
// By Chris Brady

#include <stdint.h>

#if defined(__loongarch_lp64)
#include <larchintrin.h>
#include "registers.h"
#define DMW_VSEG_MASK (UINT64_C(0xf) << 60)
#endif

#include "display.h"
#include "error.h"
#include "test.h"

#include "test_funcs.h"
#include "test_helper.h"

// Only the memory accesses use the alias. Keep original addresses for
// the walking pattern, bounds checks and error reports.
static inline testword_t *walk_target(testword_t *addr, uintptr_t vseg)
{
#if defined(__loongarch_lp64)
    return (testword_t *)(((uintptr_t)addr & ~DMW_VSEG_MASK) | vseg);
#else
    (void)vseg;
    return addr;
#endif
}

//------------------------------------------------------------------------------
// Public Functions
//------------------------------------------------------------------------------

int test_addr_walk1(int my_cpu)
{
    int context = test_context_index();
    int ticks = 0;
    uintptr_t vseg = 0;

    // There isn't a meaningful address for this test.
    if (my_cpu >= 0) {
        test_addr[my_cpu] = 0;
#if defined(__loongarch_lp64)
        // startup64.S maps RAM at VSEG 0 (CC) and through DMW0 (SUC).
        vseg = __csrrd_d(LOONGARCH_CSR_DMWIN0) & DMW_VSEG_MASK;
#endif
    }

    testword_t invert = 0;
    for (int i = 0; i < 2; i++) {
        if (test_is_primary_context_master(my_cpu)) {
            display_test_pattern_value(invert);
        }
        ticks++;
        if (my_cpu < 0) {
            continue;
        }

        for (int j = 0; j < vm_map_size[context]; j++) {
            uintptr_t pb = (uintptr_t)vm_map[context][j].start;
            uintptr_t pe = (uintptr_t)vm_map[context][j].end;

            // Walking one on our first address.
            uintptr_t mask1 = sizeof(testword_t);
            do {
                testword_t *p1 = (testword_t *)(pb | mask1);
                mask1 <<= 1;
                if (p1 > (testword_t *)pe) {
                    break;
                }
                testword_t expect = invert ^ (testword_t)p1;
                write_word(walk_target(p1, vseg), expect);

                // Walking one on our second address.
                uintptr_t mask2 = sizeof(testword_t);
                do {
                    testword_t *p2 = (testword_t *)(pb | mask2);
                    mask2 <<= 1;
                    if (p2 == p1) {
                        continue;
                    }
                    if (p2 > (testword_t *)pe) {
                        break;
                    }
                    write_word(walk_target(p2, vseg), ~invert ^ (testword_t)p2);

                    testword_t actual = read_word(walk_target(p1, vseg));
                    if (unlikely(actual != expect)) {
                        // Error reporting takes spinlocks, so it needs the caches.
                        walk_end();
                        addr_error(p1, p2, expect, actual);
                        walk_begin();
                        write_word(walk_target(p1, vseg), expect);  // recover from error
                    }
                } while (mask2);

            } while (mask1);
        }

        invert = ~invert;

        // Atomics can hang when caches are off.
        walk_end();
        do_tick(my_cpu);
        walk_begin();
        BAILOUT;
    }

    return ticks;
}
