#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "core/arena.h"
#include "engines/calc_steps.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size > 4096u) {
        size = 4096u;
    }
    uint8_t mem[131072];
    RataArena arena;
    if (rata_arena_init(&arena, mem, sizeof(mem)) != RATA_OK) {
        return 0;
    }

    RataCalcNotebook nb;
    RataStatus st = calc_eval_notebook((const char *)data, size, &nb, &arena);
    if (st == RATA_OK && nb.has_value) {
        char sibuf[64];
        calc_format_si(nb.last_value, "Hz", sibuf, sizeof(sibuf));
    }
    return 0;
}

#ifdef FUZZ_STANDALONE
static uint64_t xs64(uint64_t *state) {
    uint64_t x = *state;
    x ^= x << 13u;
    x ^= x >> 7u;
    x ^= x << 17u;
    *state = x;
    return x;
}

int main(void) {
    static const char *seeds[] = {
        "R = 50; L = 100e-9; c = 25e-12; f0 = 1/(2*pi*sqrt(L*c))",
        "# comment; with = and ; inside\nVt = k_B * T0 / q_e // trailing; comment\nans * 1000",
        "pi = 3",
        "e = 2.71",
        "a == 1; b != 2; x = 3; x <= 5; x >= 1",
        "v1 = 1; v2 = v1 + 2; v3 = v2 * 3; v4 = sqrt(v3)",
        "= 5",
        "foo = ",
        "123 = 456",
        "x = 1e308 * 1e308",
        "",
        ";;; \n // only comments \n # more ; comments"
    };
    size_t nseeds = sizeof(seeds) / sizeof(seeds[0]);
    for (size_t i = 0u; i < nseeds; ++i) {
        LLVMFuzzerTestOneInput((const uint8_t *)seeds[i], strlen(seeds[i]));
    }

    uint64_t rng = 0x9E3779B97F4A7C15ULL;
    uint8_t buf[256];
    for (size_t iter = 0u; iter < 5000u; ++iter) {
        size_t len = (size_t)(xs64(&rng) % sizeof(buf));
        if ((iter & 1u) == 0u) {
            const char *s = seeds[iter % nseeds];
            size_t slen = strlen(s);
            if (slen > sizeof(buf)) {
                slen = sizeof(buf);
            }
            memcpy(buf, s, slen);
            len = slen;
            if (len > 0u) {
                size_t flips = 1u + (size_t)(xs64(&rng) % 4u);
                for (size_t f = 0u; f < flips; ++f) {
                    buf[xs64(&rng) % len] = (uint8_t)(xs64(&rng) & 0xFFu);
                }
            }
        } else {
            for (size_t j = 0u; j < len; ++j) {
                buf[j] = (uint8_t)(xs64(&rng) & 0xFFu);
            }
        }
        LLVMFuzzerTestOneInput(buf, len);
    }
    printf("fuzz_calc_notebook: passed %zu seeds + 5000 mutations.\n", nseeds);
    return 0;
}
#endif
