#include "engines/ctrl_circuit.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engines/ctrl_block.h"

RataStatus ctrl_parse_si_value(const char *text, double *out) {
    if (text == NULL || out == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    const char *p = text;
    while (*p != '\0' && isspace((unsigned char)*p)) {
        p++;
    }
    if (*p == '\0') {
        return RATA_ERR_PARSE;
    }
    char *ep = NULL;
    double val = strtod(p, &ep);
    if (ep == p || !isfinite(val)) {
        return RATA_ERR_PARSE;
    }
    while (*ep != '\0' && isspace((unsigned char)*ep)) {
        ep++;
    }
    double mult = 1.0;
    if (*ep != '\0') {
        if (strncmp(ep, "meg", 3u) == 0 || strncmp(ep, "Meg", 3u) == 0 || strncmp(ep, "MEG", 3u) == 0) {
            mult = 1.0e6;
            ep += 3;
        } else {
            switch (*ep) {
                case 'T': mult = 1.0e12; ep++; break;
                case 'G': mult = 1.0e9;  ep++; break;
                case 'M': mult = 1.0e6;  ep++; break;
                case 'k': case 'K': mult = 1.0e3;  ep++; break;
                case 'm': mult = 1.0e-3; ep++; break;
                case 'u': mult = 1.0e-6; ep++; break;
                case 'n': mult = 1.0e-9; ep++; break;
                case 'p': mult = 1.0e-12; ep++; break;
                case 'f': mult = 1.0e-15; ep++; break;
                default: break;
            }
        }
        /* Allow optional trailing unit characters like "Ohm", "F", "H", "s" */
        while (*ep != '\0' && (isalpha((unsigned char)*ep) || isspace((unsigned char)*ep))) {
            ep++;
        }
        if (*ep != '\0') {
            return RATA_ERR_PARSE;
        }
    }
    double res = val * mult;
    if (!isfinite(res)) {
        return RATA_ERR_RANGE;
    }
    *out = res;
    return RATA_OK;
}

const char *ctrl_circuit_preset_name(RataCircuitPreset p) {
    switch (p) {
        case CIRC_PRESET_RC_LPF:       return "RC Low-Pass";
        case CIRC_PRESET_RLC_2ND:      return "Series RLC";
        case CIRC_PRESET_PASSIVE_LEAD: return "Passive Lead";
        case CIRC_PRESET_OPAMP_LEAD:   return "Op-Amp Lead";
        case CIRC_PRESET_OPAMP_PID:    return "Op-Amp PID";
        case CIRC_PRESET_DC_MOTOR:     return "DC Motor";
        default:                       return "Custom";
    }
}

const char *ctrl_circuit_comp_kind_str(RataCircuitCompKind k) {
    switch (k) {
        case CIRC_RES:     return "Resistor R";
        case CIRC_CAP:     return "Capacitor C";
        case CIRC_IND:     return "Inductor L";
        case CIRC_WIRE:    return "Wire";
        case CIRC_OPAMP:   return "Ideal Op-Amp";
        case CIRC_DCMOTOR: return "DC Motor";
        default:           return "Component";
    }
}

int32_t ctrl_circuit_add_node(RataCtrlCircuit *circ, const char *label, float x, float y) {
    if (circ == NULL) {
        return -1;
    }
    for (size_t i = 0u; i < CTRL_CIRC_MAX_NODES; ++i) {
        if (!circ->nodes[i].used) {
            circ->nodes[i].used = true;
            circ->nodes[i].x = x;
            circ->nodes[i].y = y;
            if (label != NULL && label[0] != '\0') {
                snprintf(circ->nodes[i].label, sizeof(circ->nodes[i].label), "%s", label);
            } else {
                snprintf(circ->nodes[i].label, sizeof(circ->nodes[i].label), "N%zu", i);
            }
            return (int32_t)i;
        }
    }
    return -1;
}

int32_t ctrl_circuit_add_comp(RataCtrlCircuit *circ,
                              RataCircuitCompKind kind,
                              int32_t na,
                              int32_t nb,
                              int32_t nc,
                              const char *val_str) {
    if (circ == NULL || circ->comp_count >= CTRL_CIRC_MAX_COMPS) {
        return -1;
    }
    if (na < 0 || na >= (int32_t)CTRL_CIRC_MAX_NODES || !circ->nodes[na].used ||
        nb < 0 || nb >= (int32_t)CTRL_CIRC_MAX_NODES || !circ->nodes[nb].used) {
        return -1;
    }
    if ((kind == CIRC_OPAMP || kind == CIRC_DCMOTOR) &&
        (nc <= 0 || nc >= (int32_t)CTRL_CIRC_MAX_NODES || !circ->nodes[nc].used)) {
        return -1;
    }
    if (kind != CIRC_OPAMP && kind != CIRC_DCMOTOR && na == nb) {
        return -1;
    }

    size_t idx = circ->comp_count++;
    RataCircuitComp *c = &circ->comps[idx];
    memset(c, 0, sizeof(*c));
    c->kind = kind;
    c->node_a = na;
    c->node_b = nb;
    c->node_c = nc;

    const char *pfx = "X";
    switch (kind) {
        case CIRC_RES:     pfx = "R"; break;
        case CIRC_CAP:     pfx = "C"; break;
        case CIRC_IND:     pfx = "L"; break;
        case CIRC_WIRE:    pfx = "W"; break;
        case CIRC_OPAMP:   pfx = "OA"; break;
        case CIRC_DCMOTOR: pfx = "M"; break;
    }
    size_t same_cnt = 1u;
    for (size_t i = 0u; i < idx; ++i) {
        if (circ->comps[i].kind == kind) {
            same_cnt++;
        }
    }
    snprintf(c->name, sizeof(c->name), "%s%zu", pfx, same_cnt);

    const char *def_v = "1k";
    if (kind == CIRC_CAP) { def_v = "1u"; }
    else if (kind == CIRC_IND) { def_v = "10m"; }
    else if (kind == CIRC_WIRE || kind == CIRC_OPAMP) { def_v = "1"; }
    else if (kind == CIRC_DCMOTOR) { def_v = "2"; }

    snprintf(c->value_str, sizeof(c->value_str), "%s",
             (val_str != NULL && val_str[0] != '\0') ? val_str : def_v);
    if (ctrl_parse_si_value(c->value_str, &c->value) != RATA_OK || c->value <= 0.0) {
        c->value = 1.0;
    }

    if (kind == CIRC_DCMOTOR) {
        c->la_h = 0.05;
        c->kt_nm_a = 0.5;
        c->j_kgm2 = 0.02;
        c->b_nms = 0.1;
        c->motor_pos_out = true;
    }
    return (int32_t)idx;
}

void ctrl_circuit_remove_comp(RataCtrlCircuit *circ, size_t comp_idx) {
    if (circ == NULL || comp_idx >= circ->comp_count) {
        return;
    }
    for (size_t i = comp_idx; i + 1u < circ->comp_count; ++i) {
        circ->comps[i] = circ->comps[i + 1u];
    }
    circ->comp_count--;
}

void ctrl_circuit_remove_node(RataCtrlCircuit *circ, int32_t node_idx) {
    if (circ == NULL || node_idx <= 0 || node_idx >= (int32_t)CTRL_CIRC_MAX_NODES) {
        return; /* Node 0 (GND) cannot be removed */
    }
    if (node_idx == circ->in_node || node_idx == circ->out_node) {
        return;
    }
    size_t w = 0u;
    for (size_t i = 0u; i < circ->comp_count; ++i) {
        const RataCircuitComp *c = &circ->comps[i];
        bool uses = (c->node_a == node_idx || c->node_b == node_idx) ||
                    ((c->kind == CIRC_OPAMP || c->kind == CIRC_DCMOTOR) && c->node_c == node_idx);
        if (!uses) {
            circ->comps[w++] = *c;
        }
    }
    circ->comp_count = w;
    memset(&circ->nodes[node_idx], 0, sizeof(circ->nodes[node_idx]));
}

void ctrl_circuit_load_preset(RataCtrlCircuit *circ, RataCircuitPreset preset) {
    if (circ == NULL) {
        return;
    }
    memset(circ, 0, sizeof(*circ));
    /* Node 0 is always GND */
    (void)ctrl_circuit_add_node(circ, "GND", 330.0f, 255.0f);

    if (preset == CIRC_PRESET_RC_LPF) {
        int32_t n1 = ctrl_circuit_add_node(circ, "Vin", 130.0f, 110.0f);
        int32_t n2 = ctrl_circuit_add_node(circ, "Vout", 420.0f, 110.0f);
        circ->nodes[0].x = 420.0f;
        circ->in_node = n1;
        circ->out_node = n2;
        (void)ctrl_circuit_add_comp(circ, CIRC_RES, n1, n2, 0, "1k");
        (void)ctrl_circuit_add_comp(circ, CIRC_CAP, n2, 0, 0, "100u");
    } else if (preset == CIRC_PRESET_RLC_2ND) {
        int32_t n1 = ctrl_circuit_add_node(circ, "Vin", 100.0f, 110.0f);
        int32_t n2 = ctrl_circuit_add_node(circ, "N2", 285.0f, 110.0f);
        int32_t n3 = ctrl_circuit_add_node(circ, "Vout", 480.0f, 110.0f);
        circ->nodes[0].x = 480.0f;
        circ->in_node = n1;
        circ->out_node = n3;
        (void)ctrl_circuit_add_comp(circ, CIRC_RES, n1, n2, 0, "4");
        (void)ctrl_circuit_add_comp(circ, CIRC_IND, n2, n3, 0, "1");
        (void)ctrl_circuit_add_comp(circ, CIRC_CAP, n3, 0, 0, "40m");
    } else if (preset == CIRC_PRESET_PASSIVE_LEAD) {
        int32_t n1 = ctrl_circuit_add_node(circ, "Vin", 120.0f, 120.0f);
        int32_t n2 = ctrl_circuit_add_node(circ, "Vout", 430.0f, 120.0f);
        circ->nodes[0].x = 430.0f;
        circ->in_node = n1;
        circ->out_node = n2;
        (void)ctrl_circuit_add_comp(circ, CIRC_RES, n1, n2, 0, "20k");
        (void)ctrl_circuit_add_comp(circ, CIRC_CAP, n1, n2, 0, "10u");
        (void)ctrl_circuit_add_comp(circ, CIRC_RES, n2, 0, 0, "5k");
    } else if (preset == CIRC_PRESET_OPAMP_LEAD) {
        /* Ogata electronic active Op-Amp Lead: Inverting Lead + Inverting Gain */
        int32_t n1 = ctrl_circuit_add_node(circ, "Vin", 70.0f, 130.0f);
        int32_t n2 = ctrl_circuit_add_node(circ, "Vm1", 210.0f, 130.0f);
        int32_t n3 = ctrl_circuit_add_node(circ, "Vo1", 350.0f, 130.0f);
        int32_t n4 = ctrl_circuit_add_node(circ, "Vm2", 470.0f, 130.0f);
        int32_t n5 = ctrl_circuit_add_node(circ, "Vout", 600.0f, 130.0f);
        circ->nodes[0].x = 350.0f;
        circ->nodes[0].y = 265.0f;
        circ->in_node = n1;
        circ->out_node = n5;
        (void)ctrl_circuit_add_comp(circ, CIRC_RES, n1, n2, 0, "10k");
        (void)ctrl_circuit_add_comp(circ, CIRC_CAP, n1, n2, 0, "50u");
        (void)ctrl_circuit_add_comp(circ, CIRC_RES, n2, n3, 0, "10k");
        (void)ctrl_circuit_add_comp(circ, CIRC_CAP, n2, n3, 0, "10u");
        (void)ctrl_circuit_add_comp(circ, CIRC_OPAMP, 0, n2, n3, "1");
        (void)ctrl_circuit_add_comp(circ, CIRC_RES, n3, n4, 0, "10k");
        (void)ctrl_circuit_add_comp(circ, CIRC_RES, n4, n5, 0, "20k");
        (void)ctrl_circuit_add_comp(circ, CIRC_OPAMP, 0, n4, n5, "1");
    } else if (preset == CIRC_PRESET_OPAMP_PID) {
        /* Ogata electronic active Op-Amp PID: (1 + s*R1*C1)(1 + s*R2*C2)/(s*R1*C2) * (R4/R3) */
        int32_t n1 = ctrl_circuit_add_node(circ, "Vin", 65.0f, 130.0f);
        int32_t n2 = ctrl_circuit_add_node(circ, "Vm1", 195.0f, 130.0f);
        int32_t n3 = ctrl_circuit_add_node(circ, "Nf", 280.0f, 62.0f);
        int32_t n4 = ctrl_circuit_add_node(circ, "Vo1", 365.0f, 130.0f);
        int32_t n5 = ctrl_circuit_add_node(circ, "Vm2", 480.0f, 130.0f);
        int32_t n6 = ctrl_circuit_add_node(circ, "Vout", 605.0f, 130.0f);
        circ->nodes[0].x = 365.0f;
        circ->nodes[0].y = 265.0f;
        circ->in_node = n1;
        circ->out_node = n6;
        (void)ctrl_circuit_add_comp(circ, CIRC_RES, n1, n2, 0, "20k");
        (void)ctrl_circuit_add_comp(circ, CIRC_CAP, n1, n2, 0, "10u");
        (void)ctrl_circuit_add_comp(circ, CIRC_RES, n2, n3, 0, "10k");
        (void)ctrl_circuit_add_comp(circ, CIRC_CAP, n3, n4, 0, "50u");
        (void)ctrl_circuit_add_comp(circ, CIRC_OPAMP, 0, n2, n4, "1");
        (void)ctrl_circuit_add_comp(circ, CIRC_RES, n4, n5, 0, "10k");
        (void)ctrl_circuit_add_comp(circ, CIRC_RES, n5, n6, 0, "10k");
        (void)ctrl_circuit_add_comp(circ, CIRC_OPAMP, 0, n5, n6, "1");
    } else {
        /* Armature-Controlled DC Servo Motor */
        int32_t n1 = ctrl_circuit_add_node(circ, "Va", 140.0f, 125.0f);
        int32_t n2 = ctrl_circuit_add_node(circ, "Theta", 450.0f, 125.0f);
        circ->nodes[0].x = 295.0f;
        circ->nodes[0].y = 250.0f;
        circ->in_node = n1;
        circ->out_node = n2;
        (void)ctrl_circuit_add_comp(circ, CIRC_DCMOTOR, n1, 0, n2, "2");
    }
}

#define MNA_MAX_DIM 28u

RataStatus ctrl_circuit_solve_tf(const RataCtrlCircuit *circ,
                                 RataCtrlTf *tf_out,
                                 RataCalcSheet *sheet_out,
                                 char *err_buf,
                                 size_t err_cap,
                                 RataArena *scratch) {
    if (err_buf != NULL && err_cap > 0u) {
        err_buf[0] = '\0';
    }
    if (circ == NULL || tf_out == NULL || scratch == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    if (circ->in_node <= 0 || circ->in_node >= (int32_t)CTRL_CIRC_MAX_NODES ||
        !circ->nodes[circ->in_node].used ||
        circ->out_node < 0 || circ->out_node >= (int32_t)CTRL_CIRC_MAX_NODES ||
        !circ->nodes[circ->out_node].used) {
        if (err_buf != NULL && err_cap > 0u) {
            snprintf(err_buf, err_cap, "Invalid Vin or Vout node selection.");
        }
        return RATA_ERR_INVALID_ARG;
    }

    if (circ->out_node == 0) {
        double z[1] = {0.0}, o[1] = {1.0};
        return ctrl_tf_from_descending(z, 1u, o, 1u, tf_out);
    }
    if (circ->out_node == circ->in_node) {
        double o[1] = {1.0};
        return ctrl_tf_from_descending(o, 1u, o, 1u, tf_out);
    }

    /* Map active non-ground nodes (nodes touched by components, plus in_node and out_node) */
    bool touched[CTRL_CIRC_MAX_NODES];
    memset(touched, 0, sizeof(touched));
    touched[circ->in_node] = true;
    touched[circ->out_node] = true;

    size_t aux_count = 1u; /* Aux 0: input voltage source Vin = 1 current */
    for (size_t i = 0u; i < circ->comp_count; ++i) {
        const RataCircuitComp *c = &circ->comps[i];
        if (c->node_a < 0 || c->node_a >= (int32_t)CTRL_CIRC_MAX_NODES ||
            c->node_b < 0 || c->node_b >= (int32_t)CTRL_CIRC_MAX_NODES) {
            return RATA_ERR_INVALID_ARG;
        }
        touched[c->node_a] = true;
        touched[c->node_b] = true;
        if (c->kind == CIRC_OPAMP || c->kind == CIRC_DCMOTOR) {
            if (c->node_c <= 0 || c->node_c >= (int32_t)CTRL_CIRC_MAX_NODES) {
                if (err_buf != NULL && err_cap > 0u) {
                    snprintf(err_buf, err_cap, "%s output cannot be grounded.", c->name);
                }
                return RATA_ERR_SINGULAR;
            }
            touched[c->node_c] = true;
        }
        if (c->kind == CIRC_IND || c->kind == CIRC_WIRE || c->kind == CIRC_OPAMP) {
            aux_count += 1u;
        } else if (c->kind == CIRC_DCMOTOR) {
            aux_count += 3u; /* Ia, Omega, and buffered output transducer current */
        }
    }

    int32_t node_map[CTRL_CIRC_MAX_NODES];
    size_t num_v = 0u;
    for (size_t i = 0u; i < CTRL_CIRC_MAX_NODES; ++i) {
        node_map[i] = -1;
        if (i > 0u && circ->nodes[i].used && touched[i]) {
            node_map[i] = (int32_t)num_v++;
        }
    }

    size_t dim = num_v + aux_count;
    if (dim == 0u || dim > MNA_MAX_DIM) {
        if (err_buf != NULL && err_cap > 0u) {
            snprintf(err_buf, err_cap, "Circuit MNA dimension (%zu) exceeds limit.", dim);
        }
        return RATA_ERR_RANGE;
    }

    double G[MNA_MAX_DIM * MNA_MAX_DIM];
    double E[MNA_MAX_DIM * MNA_MAX_DIM];
    double rhs[MNA_MAX_DIM];
    memset(G, 0, sizeof(G));
    memset(E, 0, sizeof(E));
    memset(rhs, 0, sizeof(rhs));

    /* Stamp ideal input voltage source Vin(s) = 1 at node `in_node` */
    size_t next_aux = num_v;
    {
        size_t iv = (size_t)node_map[circ->in_node];
        size_t a_src = next_aux++;
        G[iv * dim + a_src] += 1.0;
        G[a_src * dim + iv] += 1.0;
        rhs[a_src] = 1.0;
    }

    for (size_t i = 0u; i < circ->comp_count; ++i) {
        const RataCircuitComp *c = &circ->comps[i];
        int32_t ia = node_map[c->node_a];
        int32_t ib = node_map[c->node_b];

        if (c->kind == CIRC_RES) {
            if (!isfinite(c->value) || c->value <= 0.0) {
                if (err_buf != NULL && err_cap > 0u) {
                    snprintf(err_buf, err_cap, "%s must have R > 0 Ohm.", c->name);
                }
                return RATA_ERR_RANGE;
            }
            double g = 1.0 / c->value;
            if (ia >= 0) { G[(size_t)ia * dim + (size_t)ia] += g; }
            if (ib >= 0) { G[(size_t)ib * dim + (size_t)ib] += g; }
            if (ia >= 0 && ib >= 0) {
                G[(size_t)ia * dim + (size_t)ib] -= g;
                G[(size_t)ib * dim + (size_t)ia] -= g;
            }
        } else if (c->kind == CIRC_CAP) {
            if (!isfinite(c->value) || c->value <= 0.0) {
                if (err_buf != NULL && err_cap > 0u) {
                    snprintf(err_buf, err_cap, "%s must have C > 0 F.", c->name);
                }
                return RATA_ERR_RANGE;
            }
            double cap = c->value;
            if (ia >= 0) { E[(size_t)ia * dim + (size_t)ia] += cap; }
            if (ib >= 0) { E[(size_t)ib * dim + (size_t)ib] += cap; }
            if (ia >= 0 && ib >= 0) {
                E[(size_t)ia * dim + (size_t)ib] -= cap;
                E[(size_t)ib * dim + (size_t)ia] -= cap;
            }
        } else if (c->kind == CIRC_IND) {
            if (!isfinite(c->value) || c->value <= 0.0) {
                if (err_buf != NULL && err_cap > 0u) {
                    snprintf(err_buf, err_cap, "%s must have L > 0 H.", c->name);
                }
                return RATA_ERR_RANGE;
            }
            size_t al = next_aux++;
            if (ia >= 0) {
                G[(size_t)ia * dim + al] += 1.0;
                G[al * dim + (size_t)ia] += 1.0;
            }
            if (ib >= 0) {
                G[(size_t)ib * dim + al] -= 1.0;
                G[al * dim + (size_t)ib] -= 1.0;
            }
            E[al * dim + al] -= c->value;
        } else if (c->kind == CIRC_WIRE) {
            size_t aw = next_aux++;
            if (ia >= 0) {
                G[(size_t)ia * dim + aw] += 1.0;
                G[aw * dim + (size_t)ia] += 1.0;
            }
            if (ib >= 0) {
                G[(size_t)ib * dim + aw] -= 1.0;
                G[aw * dim + (size_t)ib] -= 1.0;
            }
        } else if (c->kind == CIRC_OPAMP) {
            int32_t ic = node_map[c->node_c];
            size_t ao = next_aux++;
            if (ic >= 0) {
                G[(size_t)ic * dim + ao] += 1.0;
            }
            if (ia >= 0) {
                G[ao * dim + (size_t)ia] += 1.0;
            }
            if (ib >= 0) {
                G[ao * dim + (size_t)ib] -= 1.0;
            }
        } else if (c->kind == CIRC_DCMOTOR) {
            if (c->value <= 0.0 || c->la_h < 0.0 || c->kt_nm_a <= 0.0 ||
                c->j_kgm2 <= 0.0 || c->b_nms < 0.0) {
                if (err_buf != NULL && err_cap > 0u) {
                    snprintf(err_buf, err_cap, "%s has invalid motor constants.", c->name);
                }
                return RATA_ERR_RANGE;
            }
            int32_t ic = node_map[c->node_c];
            size_t a_ia = next_aux++;
            size_t a_om = next_aux++;
            size_t a_mc = next_aux++;

            /* Armature KCL & KVL: Va - Vb - (Ra + s*La)*Ia - Ke*Omega = 0 */
            if (ia >= 0) {
                G[(size_t)ia * dim + a_ia] += 1.0;
                G[a_ia * dim + (size_t)ia] += 1.0;
            }
            if (ib >= 0) {
                G[(size_t)ib * dim + a_ia] -= 1.0;
                G[a_ia * dim + (size_t)ib] -= 1.0;
            }
            G[a_ia * dim + a_ia] -= c->value;
            E[a_ia * dim + a_ia] -= c->la_h;
            G[a_ia * dim + a_om] -= c->kt_nm_a;

            /* Rotor torque balance: -Kt*Ia + (B + s*J)*Omega = 0 */
            G[a_om * dim + a_ia] -= c->kt_nm_a;
            G[a_om * dim + a_om] += c->b_nms;
            E[a_om * dim + a_om] += c->j_kgm2;

            /* Buffered shaft output at node_c: Vc = Omega (speed) or s*Vc = Omega (angle) */
            if (ic >= 0) {
                G[(size_t)ic * dim + a_mc] += 1.0;
                if (c->motor_pos_out) {
                    E[a_mc * dim + (size_t)ic] += 1.0;
                } else {
                    G[a_mc * dim + (size_t)ic] += 1.0;
                }
            }
            G[a_mc * dim + a_om] -= 1.0;
        }
    }

    /* Compute characteristic frequency scale w_sc so s_hat = s / w_sc is O(1) */
    double g_sum = 0.0, e_sum = 0.0;
    size_t g_cnt = 0u, e_cnt = 0u;
    for (size_t i = 0u; i < dim * dim; ++i) {
        if (fabs(G[i]) > 1.0e-18) { g_sum += log(fabs(G[i])); g_cnt++; }
        if (fabs(E[i]) > 1.0e-18) { e_sum += log(fabs(E[i])); e_cnt++; }
    }
    double w_sc = 1.0;
    if (g_cnt > 0u && e_cnt > 0u) {
        double ratio = exp((g_sum / (double)g_cnt) - (e_sum / (double)e_cnt));
        if (isfinite(ratio) && ratio > 1.0e-4 && ratio < 1.0e9) {
            w_sc = pow(10.0, floor(log10(ratio) + 0.5));
        }
    }

    size_t mark = rata_arena_mark(scratch);
    size_t stride = dim + 1u;
    RataCtrlTf *aug = (RataCtrlTf *)rata_arena_alloc(scratch, dim * stride * sizeof(RataCtrlTf), 8u);
    RataCtrlTf *sol = (RataCtrlTf *)rata_arena_alloc(scratch, dim * sizeof(RataCtrlTf), 8u);
    if (aug == NULL || sol == NULL) {
        rata_arena_restore(scratch, mark);
        return RATA_ERR_OUT_OF_MEMORY;
    }

    double one_d[1] = {1.0};
    for (size_t r = 0u; r < dim; ++r) {
        for (size_t c = 0u; c < dim; ++c) {
            double gij = G[r * dim + c];
            double eij = E[r * dim + c] * w_sc;
            if (fabs(eij) > 1.0e-16) {
                double n2[2] = {eij, gij};
                (void)ctrl_tf_from_descending(n2, 2u, one_d, 1u, &aug[r * stride + c]);
            } else {
                double n1[1] = {gij};
                (void)ctrl_tf_from_descending(n1, 1u, one_d, 1u, &aug[r * stride + c]);
            }
        }
        double b1[1] = {rhs[r]};
        (void)ctrl_tf_from_descending(b1, 1u, one_d, 1u, &aug[r * stride + dim]);
    }

    RataStatus st = ctrl_tf_solve_linear(aug, dim, sol, scratch);
    if (st != RATA_OK) {
        rata_arena_restore(scratch, mark);
        if (err_buf != NULL && err_cap > 0u) {
            snprintf(err_buf, err_cap,
                     "Singular circuit (floating node, shorted V-source, or open capacitor cutset).");
        }
        return st;
    }

    RataCtrlTf norm_tf = sol[(size_t)node_map[circ->out_node]];
    rata_arena_restore(scratch, mark);

    /* Unscale s_hat = s / w_sc: multiply k-th ascending power by w_sc^(max_deg - k) */
    size_t max_d = (norm_tf.den_deg > norm_tf.num_deg) ? norm_tf.den_deg : norm_tf.num_deg;
    double n_un[RATA_CTRL_MAX_COEFFS];
    double d_un[RATA_CTRL_MAX_COEFFS];
    memset(n_un, 0, sizeof(n_un));
    memset(d_un, 0, sizeof(d_un));
    for (size_t k = 0u; k <= norm_tf.num_deg; ++k) {
        n_un[k] = norm_tf.num[k] * pow(w_sc, (double)(max_d - k));
    }
    for (size_t k = 0u; k <= norm_tf.den_deg; ++k) {
        d_un[k] = norm_tf.den[k] * pow(w_sc, (double)(max_d - k));
    }
    RataPoly np, dp;
    double nb[RATA_CTRL_MAX_COEFFS], db[RATA_CTRL_MAX_COEFFS];
    poly_init(&np, nb, RATA_CTRL_MAX_COEFFS, n_un, norm_tf.num_deg + 1u);
    poly_init(&dp, db, RATA_CTRL_MAX_COEFFS, d_un, norm_tf.den_deg + 1u);
    st = ctrl_tf_from_polys(&np, &dp, tf_out);
    if (st == RATA_OK) {
        (void)ctrl_tf_minreal(tf_out, 1.0e-5, scratch);
    }

    if (st == RATA_OK && sheet_out != NULL) {
        calc_sheet_init(sheet_out,
                        "s-Domain Modified Nodal Analysis (G + sE)X(s) = B",
                        "Z_R = R, Z_C = 1/(sC), Z_L = sL, ideal Op-Amp V+ = V-.");
        for (size_t i = 0u; i < circ->comp_count && sheet_out->given_count < CALC_SHEET_MAX_GIVENS; ++i) {
            const RataCircuitComp *c = &circ->comps[i];
            if (c->kind == CIRC_RES) {
                calc_sheet_add_given_si(sheet_out, c->name, c->value, "Ohm");
            } else if (c->kind == CIRC_CAP) {
                calc_sheet_add_given_si(sheet_out, c->name, c->value, "F");
            } else if (c->kind == CIRC_IND) {
                calc_sheet_add_given_si(sheet_out, c->name, c->value, "H");
            } else if (c->kind == CIRC_DCMOTOR) {
                calc_sheet_add_given_si(sheet_out, "Ra", c->value, "Ohm");
                calc_sheet_add_given_si(sheet_out, "Kt", c->kt_nm_a, "N*m/A");
            }
        }
        char ns[72], ds[72], fml[CALC_MARKUP_MAX], sub[CALC_TEXT_MAX], badge[48];
        ctrl_format_poly_s(tf_out->num, tf_out->num_deg, ns, sizeof(ns));
        ctrl_format_poly_s(tf_out->den, tf_out->den_deg, ds, sizeof(ds));
        snprintf(fml, sizeof(fml), "G_{circ}(s) = frac{V_{out}(s)}{V_{in}(s)} = frac{%.60s}{%.60s}", ns, ds);
        snprintf(sub, sizeof(sub), "MNA %zu unknowns: %s -> %s",
                 dim, circ->nodes[circ->in_node].label, circ->nodes[circ->out_node].label);
        snprintf(badge, sizeof(badge), "deg %zu/%zu", tf_out->num_deg, tf_out->den_deg);
        calc_sheet_add_step(sheet_out, "Exact Circuit Transfer Function", fml, sub,
                            (double)tf_out->den_deg, badge, "");
    }
    return st;
}
