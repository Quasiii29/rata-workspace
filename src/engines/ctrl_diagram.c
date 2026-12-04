#include "engines/ctrl_diagram.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "engines/ctrl_block.h"

const char *ctrl_diagram_preset_name(RataDiagramPreset p) {
    switch (p) {
        case DIAG_PRESET_GH_LOOP:      return "G & H Loop";
        case DIAG_PRESET_PID_SERVO:    return "PID + Plant";
        case DIAG_PRESET_INNER_OUTER:  return "Inner+Outer";
        case DIAG_PRESET_FEEDFORWARD:  return "Feedforward";
        case DIAG_PRESET_CIRCUIT_LOOP: return "Circuit Loop";
        default:                       return "Custom";
    }
}

int32_t ctrl_diagram_add_node(RataCtrlDiagram *diag,
                              RataCtrlNodeKind kind,
                              const char *name,
                              float x,
                              float y) {
    if (diag == NULL || diag->node_count >= CTRL_DIAG_MAX_NODES) {
        return -1;
    }
    /* Enforce at most one Input R(s) and one Output Y(s) */
    if (kind == CTRL_NODE_INPUT || kind == CTRL_NODE_OUTPUT) {
        for (size_t i = 0u; i < diag->node_count; ++i) {
            if (diag->nodes[i].kind == kind) {
                return -1;
            }
        }
    }
    size_t idx = diag->node_count++;
    RataDiagramNode *n = &diag->nodes[idx];
    memset(n, 0, sizeof(*n));
    n->kind = kind;
    n->x = x;
    n->y = y;
    if (name != NULL && name[0] != '\0') {
        snprintf(n->name, sizeof(n->name), "%s", name);
    } else {
        const char *pfx = (kind == CTRL_NODE_SUM) ? "S" : "G";
        snprintf(n->name, sizeof(n->name), "%s%zu", pfx, idx + 1u);
    }
    n->def_kind = CTRL_BLK_TF;
    snprintf(n->num_str, sizeof(n->num_str), "1");
    snprintf(n->den_str, sizeof(n->den_str), "1, 1");
    n->zeros_str[0] = '\0';
    snprintf(n->poles_str, sizeof(n->poles_str), "-1");
    n->gain = 1.0;
    n->kp = 2.0;
    n->ki = 1.5;
    n->kd = 0.4;
    n->tau_d = 0.05;
    return (int32_t)idx;
}

int32_t ctrl_diagram_add_edge(RataCtrlDiagram *diag,
                              int32_t from_idx,
                              int32_t to_idx,
                              int32_t sign,
                              float arc_offset) {
    if (diag == NULL || diag->edge_count >= CTRL_DIAG_MAX_EDGES) {
        return -1;
    }
    if (from_idx < 0 || from_idx >= (int32_t)diag->node_count ||
        to_idx < 0 || to_idx >= (int32_t)diag->node_count || from_idx == to_idx) {
        return -1;
    }
    if (diag->nodes[to_idx].kind == CTRL_NODE_INPUT) {
        return -1;
    }
    /* If an edge between from_idx -> to_idx already exists, update its sign/arc */
    for (size_t i = 0u; i < diag->edge_count; ++i) {
        if (diag->edges[i].from_idx == from_idx && diag->edges[i].to_idx == to_idx) {
            diag->edges[i].sign = (sign < 0) ? -1 : 1;
            diag->edges[i].arc_offset = arc_offset;
            return (int32_t)i;
        }
    }
    size_t idx = diag->edge_count++;
    diag->edges[idx].from_idx = from_idx;
    diag->edges[idx].to_idx = to_idx;
    diag->edges[idx].sign = (sign < 0) ? -1 : 1;
    diag->edges[idx].arc_offset = arc_offset;
    return (int32_t)idx;
}

void ctrl_diagram_remove_edge(RataCtrlDiagram *diag, size_t edge_idx) {
    if (diag == NULL || edge_idx >= diag->edge_count) {
        return;
    }
    for (size_t i = edge_idx; i + 1u < diag->edge_count; ++i) {
        diag->edges[i] = diag->edges[i + 1u];
    }
    diag->edge_count--;
}

void ctrl_diagram_remove_node(RataCtrlDiagram *diag, size_t node_idx) {
    if (diag == NULL || node_idx >= diag->node_count) {
        return;
    }
    /* Keep R(s) and Y(s) anchored so diagram always has a defined input/output */
    if (diag->nodes[node_idx].kind == CTRL_NODE_INPUT ||
        diag->nodes[node_idx].kind == CTRL_NODE_OUTPUT) {
        return;
    }
    size_t w = 0u;
    for (size_t i = 0u; i < diag->edge_count; ++i) {
        RataDiagramEdge e = diag->edges[i];
        if (e.from_idx == (int32_t)node_idx || e.to_idx == (int32_t)node_idx) {
            continue;
        }
        if (e.from_idx > (int32_t)node_idx) { e.from_idx--; }
        if (e.to_idx > (int32_t)node_idx)   { e.to_idx--; }
        diag->edges[w++] = e;
    }
    diag->edge_count = w;

    for (size_t i = node_idx; i + 1u < diag->node_count; ++i) {
        diag->nodes[i] = diag->nodes[i + 1u];
    }
    diag->node_count--;
}

void ctrl_diagram_load_preset(RataCtrlDiagram *diag, RataDiagramPreset preset) {
    if (diag == NULL) {
        return;
    }
    memset(diag, 0, sizeof(*diag));

    if (preset == DIAG_PRESET_GH_LOOP) {
        /* Classic R(s) -> Sigma -> G(s) -> Y(s) with feedback block H(s) */
        int32_t r = ctrl_diagram_add_node(diag, CTRL_NODE_INPUT, "R", 65.0f, 105.0f);
        int32_t s = ctrl_diagram_add_node(diag, CTRL_NODE_SUM, "E", 180.0f, 105.0f);
        int32_t g = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "G", 365.0f, 105.0f);
        int32_t y = ctrl_diagram_add_node(diag, CTRL_NODE_OUTPUT, "Y", 565.0f, 105.0f);
        int32_t h = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "H", 365.0f, 225.0f);

        snprintf(diag->nodes[g].num_str, sizeof(diag->nodes[g].num_str), "2");
        snprintf(diag->nodes[g].den_str, sizeof(diag->nodes[g].den_str), "1, 3, 2, 0");
        snprintf(diag->nodes[h].num_str, sizeof(diag->nodes[h].num_str), "1");
        snprintf(diag->nodes[h].den_str, sizeof(diag->nodes[h].den_str), "1");

        (void)ctrl_diagram_add_edge(diag, r, s, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, s, g, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, g, y, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, g, h, +1, 38.0f);
        (void)ctrl_diagram_add_edge(diag, h, s, -1, 38.0f);
    } else if (preset == DIAG_PRESET_PID_SERVO) {
        int32_t r = ctrl_diagram_add_node(diag, CTRL_NODE_INPUT, "R", 55.0f, 105.0f);
        int32_t s = ctrl_diagram_add_node(diag, CTRL_NODE_SUM, "E", 160.0f, 105.0f);
        int32_t c = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "C", 295.0f, 105.0f);
        int32_t g = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "G", 455.0f, 105.0f);
        int32_t y = ctrl_diagram_add_node(diag, CTRL_NODE_OUTPUT, "Y", 600.0f, 105.0f);

        diag->nodes[c].def_kind = CTRL_BLK_PID;
        diag->nodes[c].kp = 2.4;
        diag->nodes[c].ki = 2.0;
        diag->nodes[c].kd = 0.6;
        diag->nodes[c].tau_d = 0.05;
        snprintf(diag->nodes[g].num_str, sizeof(diag->nodes[g].num_str), "4");
        snprintf(diag->nodes[g].den_str, sizeof(diag->nodes[g].den_str), "1, 3, 2");

        (void)ctrl_diagram_add_edge(diag, r, s, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, s, c, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, c, g, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, g, y, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, g, s, -1, 95.0f);
    } else if (preset == DIAG_PRESET_INNER_OUTER) {
        /* Multi-loop: outer controller C, inner tachometer feedback H1 around G1, integrator G2 */
        int32_t r  = ctrl_diagram_add_node(diag, CTRL_NODE_INPUT, "R", 45.0f, 95.0f);
        int32_t s1 = ctrl_diagram_add_node(diag, CTRL_NODE_SUM, "E1", 130.0f, 95.0f);
        int32_t c  = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "C", 225.0f, 95.0f);
        int32_t s2 = ctrl_diagram_add_node(diag, CTRL_NODE_SUM, "E2", 320.0f, 95.0f);
        int32_t g1 = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "G1", 415.0f, 95.0f);
        int32_t g2 = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "G2", 525.0f, 95.0f);
        int32_t y  = ctrl_diagram_add_node(diag, CTRL_NODE_OUTPUT, "Y", 615.0f, 95.0f);
        int32_t h1 = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "H1", 370.0f, 185.0f);
        int32_t h2 = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "H2", 330.0f, 255.0f);

        snprintf(diag->nodes[c].num_str, sizeof(diag->nodes[c].num_str), "3");
        snprintf(diag->nodes[c].den_str, sizeof(diag->nodes[c].den_str), "1");
        snprintf(diag->nodes[g1].num_str, sizeof(diag->nodes[g1].num_str), "10");
        snprintf(diag->nodes[g1].den_str, sizeof(diag->nodes[g1].den_str), "1, 2");
        snprintf(diag->nodes[g2].num_str, sizeof(diag->nodes[g2].num_str), "1");
        snprintf(diag->nodes[g2].den_str, sizeof(diag->nodes[g2].den_str), "1, 0");
        snprintf(diag->nodes[h1].num_str, sizeof(diag->nodes[h1].num_str), "0.4");
        snprintf(diag->nodes[h1].den_str, sizeof(diag->nodes[h1].den_str), "1");
        snprintf(diag->nodes[h2].num_str, sizeof(diag->nodes[h2].num_str), "1");
        snprintf(diag->nodes[h2].den_str, sizeof(diag->nodes[h2].den_str), "1");

        (void)ctrl_diagram_add_edge(diag, r, s1, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, s1, c, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, c, s2, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, s2, g1, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, g1, g2, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, g2, y, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, g1, h1, +1, 20.0f);
        (void)ctrl_diagram_add_edge(diag, h1, s2, -1, 20.0f);
        (void)ctrl_diagram_add_edge(diag, g2, h2, +1, 45.0f);
        (void)ctrl_diagram_add_edge(diag, h2, s1, -1, 45.0f);
    } else if (preset == DIAG_PRESET_FEEDFORWARD) {
        /* Parallel feedforward Gff + feedback loop C * G */
        int32_t r   = ctrl_diagram_add_node(diag, CTRL_NODE_INPUT, "R", 55.0f, 145.0f);
        int32_t s1  = ctrl_diagram_add_node(diag, CTRL_NODE_SUM, "E", 165.0f, 145.0f);
        int32_t c   = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "C", 290.0f, 145.0f);
        int32_t s2  = ctrl_diagram_add_node(diag, CTRL_NODE_SUM, "U", 405.0f, 145.0f);
        int32_t g   = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "G", 510.0f, 145.0f);
        int32_t y   = ctrl_diagram_add_node(diag, CTRL_NODE_OUTPUT, "Y", 610.0f, 145.0f);
        int32_t gff = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "Gff", 290.0f, 58.0f);

        snprintf(diag->nodes[c].num_str, sizeof(diag->nodes[c].num_str), "6");
        snprintf(diag->nodes[c].den_str, sizeof(diag->nodes[c].den_str), "1, 4");
        snprintf(diag->nodes[g].num_str, sizeof(diag->nodes[g].num_str), "4");
        snprintf(diag->nodes[g].den_str, sizeof(diag->nodes[g].den_str), "1, 2, 0");
        snprintf(diag->nodes[gff].num_str, sizeof(diag->nodes[gff].num_str), "0.5, 0");
        snprintf(diag->nodes[gff].den_str, sizeof(diag->nodes[gff].den_str), "1, 5");

        (void)ctrl_diagram_add_edge(diag, r, s1, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, s1, c, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, c, s2, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, r, gff, +1, -22.0f);
        (void)ctrl_diagram_add_edge(diag, gff, s2, +1, -22.0f);
        (void)ctrl_diagram_add_edge(diag, s2, g, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, g, y, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, g, s1, -1, 95.0f);
    } else {
        /* Circuit-linked compensator C_circ(s) driving plant G(s) in closed loop */
        int32_t r = ctrl_diagram_add_node(diag, CTRL_NODE_INPUT, "R", 55.0f, 105.0f);
        int32_t s = ctrl_diagram_add_node(diag, CTRL_NODE_SUM, "E", 160.0f, 105.0f);
        int32_t c = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "C_ckt", 300.0f, 105.0f);
        int32_t g = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "G", 460.0f, 105.0f);
        int32_t y = ctrl_diagram_add_node(diag, CTRL_NODE_OUTPUT, "Y", 600.0f, 105.0f);
        int32_t h = ctrl_diagram_add_node(diag, CTRL_NODE_BLOCK, "H", 380.0f, 225.0f);

        diag->nodes[c].def_kind = CTRL_BLK_CIRCUIT;
        diag->nodes[c].gain = 1.0;
        snprintf(diag->nodes[g].num_str, sizeof(diag->nodes[g].num_str), "10");
        snprintf(diag->nodes[g].den_str, sizeof(diag->nodes[g].den_str), "1, 2, 0");
        snprintf(diag->nodes[h].num_str, sizeof(diag->nodes[h].num_str), "1");
        snprintf(diag->nodes[h].den_str, sizeof(diag->nodes[h].den_str), "1");

        (void)ctrl_diagram_add_edge(diag, r, s, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, s, c, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, c, g, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, g, y, +1, 0.0f);
        (void)ctrl_diagram_add_edge(diag, g, h, +1, 35.0f);
        (void)ctrl_diagram_add_edge(diag, h, s, -1, 35.0f);
    }
}

RataStatus ctrl_diagram_eval_block(const RataDiagramNode *node,
                                   const RataCtrlTf *circuit_tf,
                                   RataCtrlTf *tf_out,
                                   RataArena *scratch) {
    if (node == NULL || tf_out == NULL || scratch == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    if (node->def_kind == CTRL_BLK_TF) {
        return ctrl_tf_parse_descending(node->num_str, node->den_str, tf_out);
    }
    if (node->def_kind == CTRL_BLK_ZPK) {
        cplx zs[RATA_CTRL_MAX_ORDER], ps[RATA_CTRL_MAX_ORDER];
        size_t nz = 0u, np = 0u;
        RataStatus st = ctrl_parse_cplx_list(node->zeros_str, zs, RATA_CTRL_MAX_ORDER, &nz);
        if (st != RATA_OK) { return st; }
        st = ctrl_parse_cplx_list(node->poles_str, ps, RATA_CTRL_MAX_ORDER, &np);
        if (st != RATA_OK) { return st; }
        return ctrl_tf_from_zpk(zs, nz, ps, np, node->gain, tf_out, scratch);
    }
    if (node->def_kind == CTRL_BLK_PID) {
        return ctrl_pid_tf(node->kp, node->ki, node->kd, node->tau_d, tf_out);
    }
    if (node->def_kind == CTRL_BLK_CIRCUIT) {
        if (circuit_tf == NULL) {
            return RATA_ERR_INVALID_ARG;
        }
        double gn[1] = {isfinite(node->gain) ? node->gain : 1.0};
        double gd[1] = {1.0};
        RataCtrlTf g_tf;
        RataStatus st = ctrl_tf_from_descending(gn, 1u, gd, 1u, &g_tf);
        if (st != RATA_OK) { return st; }
        return ctrl_block_series(&g_tf, circuit_tf, tf_out, scratch);
    }
    return RATA_ERR_INVALID_ARG;
}

/* Builds `(I - W(s))*X(s) = B(s)` into `aug`, clamping `source_idx` to 1 and `zero_idx` to 0. */
static void build_signal_system(const RataCtrlDiagram *diag,
                                const RataCtrlTf *blk_tfs,
                                size_t source_idx,
                                int32_t zero_idx,
                                RataCtrlTf *aug,
                                RataArena *scratch) {
    size_t n = diag->node_count;
    size_t stride = n + 1u;
    double z_c[1] = {0.0}, o_c[1] = {1.0};
    RataCtrlTf tf_zero, tf_one;
    (void)ctrl_tf_from_descending(z_c, 1u, o_c, 1u, &tf_zero);
    (void)ctrl_tf_from_descending(o_c, 1u, o_c, 1u, &tf_one);

    for (size_t i = 0u; i < n * stride; ++i) {
        aug[i] = tf_zero;
    }
    for (size_t i = 0u; i < n; ++i) {
        aug[i * stride + i] = tf_one;
    }

    for (size_t i = 0u; i < n; ++i) {
        if (i == source_idx) {
            aug[i * stride + n] = tf_one;
            continue;
        }
        if ((int32_t)i == zero_idx) {
            continue;
        }
        for (size_t e = 0u; e < diag->edge_count; ++e) {
            if (diag->edges[e].to_idx != (int32_t)i) {
                continue;
            }
            size_t u = (size_t)diag->edges[e].from_idx;
            double sgn = (diag->edges[e].sign < 0) ? -1.0 : 1.0;

            /* Edge contribution to X_i is +sgn * H_node(s) * X_u -> subtract from row i, col u */
            RataCtrlTf weight = tf_one;
            if (diag->nodes[i].kind == CTRL_NODE_BLOCK) {
                weight = blk_tfs[i];
            }
            RataCtrlTf updated;
            (void)ctrl_block_parallel(&aug[i * stride + u], &weight, -sgn, &updated, scratch);
            aug[i * stride + u] = updated;
        }
    }
}

RataStatus ctrl_diagram_solve(const RataCtrlDiagram *diag,
                              const RataCtrlTf *circuit_tf,
                              RataDiagramSolveResult *out,
                              RataCalcSheet *sheet_out,
                              char *err_buf,
                              size_t err_cap,
                              RataArena *scratch) {
    if (err_buf != NULL && err_cap > 0u) {
        err_buf[0] = '\0';
    }
    if (diag == NULL || out == NULL || scratch == NULL ||
        diag->node_count < 2u || diag->node_count > CTRL_DIAG_MAX_NODES) {
        return RATA_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    int32_t in_idx = -1;
    int32_t out_idx = -1;
    for (size_t i = 0u; i < diag->node_count; ++i) {
        if (diag->nodes[i].kind == CTRL_NODE_INPUT)  { in_idx = (int32_t)i; }
        if (diag->nodes[i].kind == CTRL_NODE_OUTPUT) { out_idx = (int32_t)i; }
        if (diag->nodes[i].kind == CTRL_NODE_BLOCK) {
            RataStatus st = ctrl_diagram_eval_block(&diag->nodes[i], circuit_tf,
                                                    &out->block_tfs[i], scratch);
            if (st != RATA_OK) {
                if (err_buf != NULL && err_cap > 0u) {
                    snprintf(err_buf, err_cap, "Invalid parameters in block '%s'.",
                             diag->nodes[i].name);
                }
                return st;
            }
        }
    }
    if (in_idx < 0 || out_idx < 0) {
        if (err_buf != NULL && err_cap > 0u) {
            snprintf(err_buf, err_cap, "Diagram needs both Input R(s) and Output Y(s).");
        }
        return RATA_ERR_PARSE;
    }

    size_t n = diag->node_count;
    size_t stride = n + 1u;
    size_t mark = rata_arena_mark(scratch);
    RataCtrlTf *aug = (RataCtrlTf *)rata_arena_alloc(scratch, n * stride * sizeof(RataCtrlTf), 8u);
    RataCtrlTf *sol = (RataCtrlTf *)rata_arena_alloc(scratch, n * sizeof(RataCtrlTf), 8u);
    if (aug == NULL || sol == NULL) {
        rata_arena_restore(scratch, mark);
        return RATA_ERR_OUT_OF_MEMORY;
    }

    /* 1. Solve closed-loop system for R(s) = 1 -> T(s) = Y(s) / R(s) */
    build_signal_system(diag, out->block_tfs, (size_t)in_idx, -1, aug, scratch);
    RataStatus st = ctrl_tf_solve_linear(aug, n, sol, scratch);
    if (st != RATA_OK) {
        rata_arena_restore(scratch, mark);
        if (err_buf != NULL && err_cap > 0u) {
            snprintf(err_buf, err_cap, "Algebraic loop singularity (1 + G*H == 0).");
        }
        return st;
    }
    out->closed_loop = sol[(size_t)out_idx];

    /* 2. Detect primary summing junction fed by R(s) that also receives feedback edges */
    int32_t sum0 = -1;
    for (size_t e = 0u; e < diag->edge_count; ++e) {
        if (diag->edges[e].from_idx == in_idx) {
            int32_t dst = diag->edges[e].to_idx;
            if (diag->nodes[dst].kind == CTRL_NODE_SUM) {
                for (size_t f = 0u; f < diag->edge_count; ++f) {
                    if (diag->edges[f].to_idx == dst && diag->edges[f].from_idx != in_idx) {
                        sum0 = dst;
                        break;
                    }
                }
            }
            if (sum0 >= 0) {
                break;
            }
        }
    }

    out->open_loop = out->closed_loop;
    if (sum0 >= 0) {
        /* Break outer loop at sum0: set R(s) = 0, inject E_test(s) = 1 at sum0, sum -sign*X_u */
        build_signal_system(diag, out->block_tfs, (size_t)sum0, in_idx, aug, scratch);
        if (ctrl_tf_solve_linear(aug, n, sol, scratch) == RATA_OK) {
            double z_c[1] = {0.0}, o_c[1] = {1.0};
            RataCtrlTf l_acc;
            (void)ctrl_tf_from_descending(z_c, 1u, o_c, 1u, &l_acc);
            for (size_t f = 0u; f < diag->edge_count; ++f) {
                if (diag->edges[f].to_idx == sum0 && diag->edges[f].from_idx != in_idx) {
                    size_t u = (size_t)diag->edges[f].from_idx;
                    double neg_sgn = (diag->edges[f].sign < 0) ? 1.0 : -1.0;
                    RataCtrlTf next_l;
                    if (ctrl_block_parallel(&l_acc, &sol[u], neg_sgn, &next_l, scratch) == RATA_OK) {
                        l_acc = next_l;
                    }
                }
            }
            (void)ctrl_tf_minreal(&l_acc, 1.0e-5, scratch);
            out->open_loop = l_acc;
            out->has_feedback_loop = true;
        }
    }
    rata_arena_restore(scratch, mark);

    if (sheet_out != NULL) {
        calc_sheet_init(sheet_out,
                        "G & H Block Reduction",
                        out->has_feedback_loop
                            ? "Exact rational elimination: closed-loop T(s) = Y(s)/R(s) & return ratio L(s)."
                            : "Open-loop block network (no feedback return into input summing junction).");
        char ns[68], ds[68], fml[CALC_MARKUP_MAX], badge[40];
        if (out->has_feedback_loop) {
            ctrl_format_poly_s(out->open_loop.num, out->open_loop.num_deg, ns, sizeof(ns));
            ctrl_format_poly_s(out->open_loop.den, out->open_loop.den_deg, ds, sizeof(ds));
            snprintf(fml, sizeof(fml), "L(s) = frac{%.64s}{%.64s}", ns, ds);
            snprintf(badge, sizeof(badge), "deg %zu/%zu",
                     out->open_loop.num_deg, out->open_loop.den_deg);
            calc_sheet_add_step(sheet_out, "Open-Loop Return Ratio L(s)",
                                fml, "Loop broken at summing junction", 0.0, badge, "");
        }
        ctrl_format_poly_s(out->closed_loop.num, out->closed_loop.num_deg, ns, sizeof(ns));
        ctrl_format_poly_s(out->closed_loop.den, out->closed_loop.den_deg, ds, sizeof(ds));
        snprintf(fml, sizeof(fml), "T(s) = frac{Y(s)}{R(s)} = frac{%.56s}{%.56s}", ns, ds);
        snprintf(badge, sizeof(badge), "deg %zu/%zu",
                 out->closed_loop.num_deg, out->closed_loop.den_deg);
        calc_sheet_add_step(sheet_out, "Overall Transfer Function T(s)",
                            fml, "Solved from (I - W(s)) X(s) = B(s)", 0.0, badge, "");
    }
    return RATA_OK;
}
