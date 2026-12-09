/* cc -std=c11 -Wall -Wextra -Werror coprocessor/tests/test_ext_forward_plan.c -o /tmp/ext-forward-plan && /tmp/ext-forward-plan */
#include "../ext_forward_plan.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    assert(EXT_FWD_BIT(EXT_FWD_2) == 1 && EXT_FWD_BIT(EXT_FWD_8) == 8);
    assert(EXT_FWD_COUNT == 12);
    for (unsigned b = 0; b < 2; ++b) {
        ext_fwd_mask_t m1 = ext_fwd_mapped(EXT_FWD_M1_HOST, b);
        ext_fwd_mask_t m2 = ext_fwd_mapped(EXT_FWD_M2_HOST, b);
        ext_fwd_mask_t rx = ext_fwd_mapped(EXT_FWD_M2_TEST_SLAVE, b);
        assert(m1 == (b ? 0x4ff : 0x4df));
        assert(m2 == (b ? 0x33f : 0x13f));
        assert(rx == m2);
        assert((ext_fwd_pool(EXT_FWD_M1_HOST, b) ^ m1) == EXT_FWD_BIT(EXT_FWD_23));
        assert(ext_fwd_gpio(EXT_FWD_M1_HOST, b, EXT_FWD_12) == (b ? 19 : -1));
        assert(ext_fwd_gpio(EXT_FWD_M2_TEST_SLAVE, b, EXT_FWD_25) == (b ? 8 : -1));
        assert(ext_fwd_gpio(EXT_FWD_M2_TEST_SLAVE, b, EXT_FWD_10) == 0);
        assert(ext_fwd_gpio(EXT_FWD_M2_TEST_SLAVE, b, EXT_FWD_12) == 1);
        assert(ext_fwd_gpio(EXT_FWD_M2_TEST_SLAVE, b, EXT_FWD_15) == 28);
        assert(ext_fwd_gpio(EXT_FWD_M1_HOST, b, EXT_FWD_23) == -1);
        for (unsigned sb = 0; sb < 2; ++sb) {
            ext_fwd_mask_t common = m1 & ext_fwd_mapped(EXT_FWD_M2_TEST_SLAVE, sb);
            assert(common == (b ? 0x3f : 0x1f));
            assert(ext_fwd_window_fits(EXT_FWD_M2_TEST_SLAVE, sb, common, 20, 16));
        }
        assert(ext_fwd_window_fits(EXT_FWD_M2_TEST_SLAVE, b, rx, 20, 24));
        assert(ext_fwd_window_fits(EXT_FWD_M2_TEST_SLAVE, b, rx, 20, 16) == !b);
        /* No duplicated GPIO or conflict with the unchanged reverse pins. */
        for (unsigned role = EXT_FWD_M1_HOST; role <= EXT_FWD_M2_TEST_SLAVE; ++role) {
            uint32_t used = role == EXT_FWD_M1_HOST ?
                (1u<<22)|(1u<<26)|(1u<<27)|(1u<<28) :
                (1u<<22)|(1u<<10)|(1u<<11)|(1u<<9);
            ext_fwd_mask_t mapped = ext_fwd_mapped(role, b);
            for (unsigned lane = 0; lane < EXT_FWD_COUNT; ++lane) {
                int pin = ext_fwd_gpio(role, b, lane);
                assert((pin >= 0) == !!(mapped & EXT_FWD_BIT(lane)));
                if (pin < 0) continue;
                assert(pin < 32 && !(used & (1u << pin)));
                used |= 1u << pin;
            }
            for (unsigned mask = 0; mask <= EXT_FWD_ALL; ++mask)
                assert(ext_fwd_window_fits(role, b, mask, 0, 32) ==
                       (mask && !(mask & ~mapped)));
            assert(!ext_fwd_window_fits(role, b, 0x1000u, 0, 32));
            assert(!ext_fwd_window_fits(role, b, 1, 32, 32));
            assert(!ext_fwd_window_fits(role, b, 1, 0, 33));
            assert(!ext_fwd_window_fits(role, b, 1, 0, 0));
        }
    }
    puts("EXT forward plan: package masks, GPIO ownership and all 24576 subsets PASS");
    return 0;
}
