#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "core/arena.h"
#include "core/cplx.h"
#include "engines/calc_steps.h"
#include "engines/ctrl_block.h"
#include "engines/ctrl_circuit.h"
#include "engines/ctrl_diagram.h"
#include "engines/ctrl_sys.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size > 4096u) {
        size = 4096u;
    }
    uint8_t mem[262144];
    RataArena arena;
    if (rata_arena_init(&arena, mem, sizeof(mem)) != RATA_OK) {
        return 0;
    }

    RataCtrlNetlistResult res;
    RataCalcSheet sheet;
    if (ctrl_eval_block_netlist((const char *)data, size, &res, &sheet, &arena) == RATA_OK) {
        RataRouthTable rt;
        (void)ctrl_routh_table(&res.final_tf, &rt, &arena);
    }

    char cstr[256];
    size_t clen = (size < sizeof(cstr) - 1u) ? size : (sizeof(cstr) - 1u);
    memcpy(cstr, data, clen);
    cstr[clen] = '\0';

    double si_val = 0.0;
    (void)ctrl_parse_si_value(cstr, &si_val);

    cplx roots[RATA_CTRL_MAX_ORDER];
    size_t nroots = 0u;
    (void)ctrl_parse_cplx_list(cstr, roots, RATA_CTRL_MAX_ORDER, &nroots);

    RataCtrlTf tf;
    (void)ctrl_tf_parse_descending(cstr, "1, 2, 1", &tf);

    /* Fuzz arbitrary RLC + Op-Amp circuit & G/H diagram topologies from byte stream */
    if (size >= 8u) {
        RataCtrlCircuit circ;
        ctrl_circuit_load_preset(&circ, (RataCircuitPreset)(data[0] % CIRC_PRESET_COUNT));
        size_t ops = (size - 1u) / 4u;
        if (ops > 6u) { ops = 6u; }
        for (size_t k = 0u; k < ops; ++k) {
            const uint8_t *b = data + 1u + k * 4u;
            int32_t na = (int32_t)(b[0] % 4u);
            int32_t nb = (int32_t)(b[1] % 4u);
            RataCircuitCompKind kind = (RataCircuitCompKind)(b[2] % 5u);
            (void)ctrl_circuit_add_comp(&circ, kind, na, nb, 1 + (int32_t)(b[3] % 2u), "10k");
        }
        RataCtrlTf c_tf;
        bool c_ok = (ctrl_circuit_solve_tf(&circ, &c_tf, NULL, NULL, 0u, &arena) == RATA_OK);

        RataCtrlDiagram diag;
        ctrl_diagram_load_preset(&diag, (RataDiagramPreset)(data[1] % DIAG_PRESET_COUNT));
        for (size_t k = 0u; k < ops; ++k) {
            const uint8_t *b = data + 1u + k * 4u;
            if (diag.node_count > 0u) {
                int32_t u = (int32_t)(b[0] % diag.node_count);
                int32_t v = (int32_t)(b[1] % diag.node_count);
                (void)ctrl_diagram_add_edge(&diag, u, v, (b[2] & 1u) ? 1 : -1, (float)b[3] - 128.0f);
            }
        }
        RataDiagramSolveResult dres;
        (void)ctrl_diagram_solve(&diag, c_ok ? &c_tf : NULL, &dres, NULL, NULL, 0u, &arena);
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
        "C = pid(2, 4, 0.5, 0.05); G = tf(10; 1, 2, 0); T = feedback(series(C, G), 1)",
        "# comment; with = and ;\nA = tf(1, 2; 1, 3, 2) // inline;\nB = parallel(A, diff(A, 0.5))",
        "posfeedback(tf(1; 1, 1), 1)",
        "feedback(1, -1)",
        "-1 + 3j, -1 - 3j, -5, +2i, -j",
        "10kOhm",
        "4.7uF",
        "2.2meg",
        "pid(1, 2)",
        "tf(;)",
        "",
        ";;; # comments only"
    };
    size_t nseeds = sizeof(seeds) / sizeof(seeds[0]);
    for (size_t i = 0u; i < nseeds; ++i) {
        LLVMFuzzerTestOneInput((const uint8_t *)seeds[i], strlen(seeds[i]));
    }

    uint64_t rng = 0xD1B54A32D192ED03ULL;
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
    printf("fuzz_ctrl_block: passed %zu seeds + 5000 mutations.\n", nseeds);
    return 0;
}
#endif
