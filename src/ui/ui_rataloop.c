#include "ui/ui_rataloop.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui/ui_formula.h"
#include "ui/ui_ratacalc.h"
#include "ui/ui_rataloop_canvas.h"
#include "ui/ui_rataloop_circuit.h"
#include "ui/ui_rataloop_freq.h"
#include "ui/ui_widgets.h"

void ui_rataloop_reset_views(RataLoopState *st) {
    if (st == NULL) {
        return;
    }
    ui_plot_view_reset(&st->view_pz);
    ui_plot_view_reset(&st->view_circ_pz);
    ui_plot_view_reset(&st->view_step);
    ui_plot_view_reset(&st->view_impulse);
    ui_plot_view_reset(&st->view_bode_mag);
    ui_plot_view_reset(&st->view_bode_phase);
    ui_plot_view_reset(&st->view_nyquist);
    ui_plot_view_reset(&st->view_rlocus);
}

void ui_rataloop_init(void *state_ptr) {
    RataLoopState *st = (RataLoopState *)state_ptr;
    if (st == NULL) {
        return;
    }
    memset(st, 0, sizeof(*st));
    st->active_tab = RL_TAB_DIAGRAM;
    st->model_source = RL_SRC_DIAGRAM;

    /* Initialize G & H Block Diagram (Classic G & H feedback loop) */
    ctrl_diagram_load_preset(&st->diagram, DIAG_PRESET_GH_LOOP);
    st->diag_sel_node = 2; /* Select G(s) block by default */
    st->diag_sel_edge = -1;
    st->diag_drag_node = -1;
    st->diag_drag_edge = -1;
    st->diag_wire_from = -1;

    /* Initialize Electrical Circuit Builder (Underdamped Series RLC) */
    ctrl_circuit_load_preset(&st->circuit, CIRC_PRESET_RLC_2ND);
    st->circ_tool_kind = CIRC_RES;
    st->circ_sel_comp = 0;
    st->circ_sel_node = -1;
    st->circ_drag_node = -1;
    st->circ_wire_from = -1;
    snprintf(st->circ_motor_la_str, sizeof(st->circ_motor_la_str), "0.05");
    snprintf(st->circ_motor_kt_str, sizeof(st->circ_motor_kt_str), "0.5");
    snprintf(st->circ_motor_j_str, sizeof(st->circ_motor_j_str), "0.02");
    snprintf(st->circ_motor_b_str, sizeof(st->circ_motor_b_str), "0.1");

    /* Direct mathematical fallback defaults */
    st->direct_kind = RL_DIR_TF;
    snprintf(st->tf_num_str, sizeof(st->tf_num_str), "2");
    snprintf(st->tf_den_str, sizeof(st->tf_den_str), "1, 3, 2, 0");
    snprintf(st->zpk_zeros_str, sizeof(st->zpk_zeros_str), "-3");
    snprintf(st->zpk_poles_str, sizeof(st->zpk_poles_str), "0, -1+2j, -1-2j");
    st->zpk_gain = 2.0;
    st->ss_dim = 2;
    snprintf(st->ss_a_str, sizeof(st->ss_a_str), "0, 1; -16, -3.2");
    snprintf(st->ss_b_str, sizeof(st->ss_b_str), "0, 1");
    snprintf(st->ss_c_str, sizeof(st->ss_c_str), "16, 0");
    st->ss_d_val = 0.0;
    st->spec_direct_zeta_wn = false;
    st->spec_os_pct = 16.3;
    st->spec_ts_s = 3.2;
    st->spec_zeta = 0.5;
    st->spec_wn_rad_s = 2.5;

    st->pz_target = 0;
    st->time_target = 0;
    st->time_auto_horizon = true;
    st->time_t_final_s = 12.0;

    st->bode_auto_freq = true;
    st->bode_log_wmin = -1.5;
    st->bode_log_wmax = 2.0;

    st->nyq_clamp_r = 3.0;
    st->nyq_show_mirror = true;
    st->nyq_show_unit_circle = true;

    st->rl_k_active = 2.0;
    st->rl_k_max = 15.0;
    snprintf(st->rl_k_buf, sizeof(st->rl_k_buf), "2");

    st->routh_target = 0;
    ui_rataloop_reset_views(st);
}

static RataStatus parse_number_list(const char *s, double *out, size_t expected) {
    size_t idx = 0u;
    const char *p = s;
    while (*p != '\0') {
        while (*p != '\0' && (isspace((unsigned char)*p) || *p == ',' || *p == ';' ||
                              *p == '[' || *p == ']')) {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        if (idx >= expected) {
            return RATA_ERR_PARSE;
        }
        char *ep = NULL;
        double v = strtod(p, &ep);
        if (ep == p || !isfinite(v)) {
            return RATA_ERR_PARSE;
        }
        out[idx++] = v;
        p = ep;
    }
    return (idx == expected) ? RATA_OK : RATA_ERR_PARSE;
}

static void append_tf_step(RataCalcSheet *sh,
                           const char *title,
                           const char *sym,
                           const char *sub_desc,
                           const RataCtrlTf *tf) {
    char ns[72], ds[72], fml[CALC_MARKUP_MAX], badge[48];
    ctrl_format_poly_s(tf->num, tf->num_deg, ns, sizeof(ns));
    ctrl_format_poly_s(tf->den, tf->den_deg, ds, sizeof(ds));
    snprintf(fml, sizeof(fml), "%.16s = frac{%.68s}{%.68s}", sym, ns, ds);
    snprintf(badge, sizeof(badge), "deg %zu/%zu", tf->num_deg, tf->den_deg);
    calc_sheet_add_step(sh, title, fml, sub_desc, (double)tf->den_deg, badge, "");
}

RataStatus ui_rataloop_resolve_system(const RataLoopState *st,
                                      RataLoopResolved *out,
                                      RataArena *scratch) {
    if (st == NULL || out == NULL || scratch == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    /* Always solve the Electrical Circuit first so any [CKT] block in the diagram can use it */
    RataStatus c_rc = ctrl_circuit_solve_tf(&st->circuit,
                                            &out->circ_tf,
                                            &out->circ_sheet,
                                            out->circ_err,
                                            sizeof(out->circ_err),
                                            scratch);
    out->circ_valid = (c_rc == RATA_OK);

    if (st->model_source == RL_SRC_DIAGRAM) {
        RataDiagramSolveResult dres;
        RataStatus rc = ctrl_diagram_solve(&st->diagram,
                                           out->circ_valid ? &out->circ_tf : NULL,
                                           &dres,
                                           &out->sheet,
                                           out->err_msg,
                                           sizeof(out->err_msg),
                                           scratch);
        if (rc != RATA_OK) {
            if (out->err_msg[0] == '\0') {
                snprintf(out->err_msg, sizeof(out->err_msg), "Block diagram reduction failed.");
            }
            return rc;
        }
        out->open_loop = dres.open_loop;
        out->closed_loop = dres.closed_loop;
        out->valid = true;
        return RATA_OK;
    }

    if (st->model_source == RL_SRC_CIRCUIT) {
        if (!out->circ_valid) {
            snprintf(out->err_msg, sizeof(out->err_msg), "%.120s", out->circ_err);
            return c_rc;
        }
        out->open_loop = out->circ_tf;
        RataCtrlTf h_one;
        (void)ctrl_tf_parse_descending("1", "1", &h_one);
        RataStatus rc = ctrl_block_feedback(&out->open_loop, &h_one, true, &out->closed_loop, scratch);
        if (rc != RATA_OK) {
            snprintf(out->err_msg, sizeof(out->err_msg), "Circuit unity feedback 1 + G_circ(s) == 0.");
            return rc;
        }
        out->sheet = out->circ_sheet;
        append_tf_step(&out->sheet, "Unity-Feedback Closed-Loop", "T(s)",
                       "G_circ(s) / (1 + G_circ(s))", &out->closed_loop);
        out->valid = true;
        return RATA_OK;
    }

    /* RL_SRC_DIRECT mathematical models */
    RataCtrlTf h_one;
    (void)ctrl_tf_parse_descending("1", "1", &h_one);

    if (st->direct_kind == RL_DIR_TF) {
        calc_sheet_init(&out->sheet, "Direct Rational Transfer Function",
                        "Unity negative feedback T(s) = L(s) / (1 + L(s)).");
        RataStatus rc = ctrl_tf_parse_descending(st->tf_num_str, st->tf_den_str, &out->open_loop);
        if (rc != RATA_OK) {
            snprintf(out->err_msg, sizeof(out->err_msg), "Invalid polynomial coefficients.");
            return rc;
        }
        rc = ctrl_block_feedback(&out->open_loop, &h_one, true, &out->closed_loop, scratch);
        if (rc != RATA_OK) {
            snprintf(out->err_msg, sizeof(out->err_msg), "Unity feedback singular.");
            return rc;
        }
        append_tf_step(&out->sheet, "Open-Loop L(s)", "L(s)", "Descending s powers", &out->open_loop);
        append_tf_step(&out->sheet, "Closed-Loop T(s)", "T(s)", "L(s) / (1 + L(s))", &out->closed_loop);
        out->valid = true;
        return RATA_OK;
    }

    if (st->direct_kind == RL_DIR_ZPK) {
        calc_sheet_init(&out->sheet, "Zero-Pole-Gain (ZPK) Synthesis",
                        "L(s) = K * prod(s - z_i) / prod(s - p_k).");
        cplx zs[RATA_CTRL_MAX_ORDER], ps[RATA_CTRL_MAX_ORDER];
        size_t nz = 0u, np = 0u;
        if (ctrl_parse_cplx_list(st->zpk_zeros_str, zs, RATA_CTRL_MAX_ORDER, &nz) != RATA_OK ||
            ctrl_parse_cplx_list(st->zpk_poles_str, ps, RATA_CTRL_MAX_ORDER, &np) != RATA_OK) {
            snprintf(out->err_msg, sizeof(out->err_msg), "Invalid ZPK root list.");
            return RATA_ERR_PARSE;
        }
        RataStatus rc = ctrl_tf_from_zpk(zs, nz, ps, np, st->zpk_gain, &out->open_loop, scratch);
        if (rc == RATA_OK) {
            rc = ctrl_block_feedback(&out->open_loop, &h_one, true, &out->closed_loop, scratch);
        }
        if (rc != RATA_OK) {
            snprintf(out->err_msg, sizeof(out->err_msg), "ZPK expansion failed.");
            return rc;
        }
        append_tf_step(&out->sheet, "Expanded Open-Loop", "L(s)", "ZPK expansion", &out->open_loop);
        append_tf_step(&out->sheet, "Closed-Loop T(s)", "T(s)", "L(s) / (1 + L(s))", &out->closed_loop);
        out->valid = true;
        return RATA_OK;
    }

    if (st->direct_kind == RL_DIR_SS) {
        calc_sheet_init(&out->sheet, "State-Space -> Transfer Function (Faddeev-LeVerrier)",
                        "L(s) = C*(sI - A)^-1*B + D.");
        size_t n = (st->ss_dim >= 1 && st->ss_dim <= 4) ? (size_t)st->ss_dim : 2u;
        RataCtrlStateSpace ss;
        memset(&ss, 0, sizeof(ss));
        ss.n = n;
        ss.D = st->ss_d_val;
        if (parse_number_list(st->ss_a_str, ss.A, n * n) != RATA_OK ||
            parse_number_list(st->ss_b_str, ss.B, n) != RATA_OK ||
            parse_number_list(st->ss_c_str, ss.C, n) != RATA_OK) {
            snprintf(out->err_msg, sizeof(out->err_msg), "State-space matrix dimensions mismatch.");
            return RATA_ERR_PARSE;
        }
        RataStatus rc = ctrl_tf_from_ss(&ss, &out->open_loop);
        if (rc == RATA_OK) {
            rc = ctrl_block_feedback(&out->open_loop, &h_one, true, &out->closed_loop, scratch);
        }
        if (rc != RATA_OK) {
            snprintf(out->err_msg, sizeof(out->err_msg), "State-space conversion failed.");
            return rc;
        }
        append_tf_step(&out->sheet, "Resolvent L(s)", "L(s)", "C*(sI - A)^-1*B + D", &out->open_loop);
        append_tf_step(&out->sheet, "Closed-Loop T(s)", "T(s)", "L(s) / (1 + L(s))", &out->closed_loop);
        out->valid = true;
        return RATA_OK;
    }

    calc_sheet_init(&out->sheet, "2nd-Order Prototype Spec Synthesis",
                    "T(s) = wn^2 / (s^2 + 2*zeta*wn*s + wn^2).");
    double zeta = 0.0, wn = 0.0;
    RataStatus rc = ctrl_tf_from_specs(st->spec_os_pct, st->spec_ts_s,
                                       st->spec_direct_zeta_wn, st->spec_zeta, st->spec_wn_rad_s,
                                       &zeta, &wn, &out->open_loop, &out->closed_loop);
    if (rc != RATA_OK) {
        snprintf(out->err_msg, sizeof(out->err_msg), "Specs out of range (%%OS in (0,100), Ts > 0).");
        return rc;
    }
    char zbuf[32], sub_z[96];
    snprintf(zbuf, sizeof(zbuf), "%.4g", zeta);
    calc_sheet_add_given(&out->sheet, "zeta", zbuf);
    calc_sheet_add_given_si(&out->sheet, "wn", wn, "rad/s");
    snprintf(sub_z, sizeof(sub_z), "zeta = %.4f, wn = %.4g rad/s", zeta, wn);
    calc_sheet_add_step_si(&out->sheet, "Damping & Natural Frequency",
                           "\\zeta = frac{-ln(OS)}{sqrt{\\pi^2 + ln^2(OS)}} ,  \\omega_n = frac{4}{\\zeta T_s}",
                           sub_z, wn, "rad/s");
    append_tf_step(&out->sheet, "Prototype Closed-Loop", "T(s)", "wn^2 / (s^2 + 2*zeta*wn*s + wn^2)",
                   &out->closed_loop);
    out->valid = true;
    return RATA_OK;
}

static void draw_tab_time(RataLoopState *st,
                          const RataLoopResolved *sys,
                          Rectangle body,
                          RataWorkspaceCtx *ctx) {
    const RataTheme *t = ctx->theme;
    float left_w = 328.0f;
    Rectangle left = {body.x, body.y, left_w, body.height};
    Rectangle right = {body.x + left_w + 8.0f, body.y, body.width - left_w - 8.0f, body.height};

    ui_draw_panel(left, t);
    ui_draw_section_title((Rectangle){left.x, left.y, left.width, 28.0f},
                          "Time-Domain Transient", t);

    float x = left.x + 8.0f;
    float w = left.width - 16.0f;
    float y = left.y + 36.0f;

    static const char *const tgts[3] = {"Closed T(s)", "Open L(s)", "Circuit G(s)"};
    if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, tgts, 3, &st->time_target, t)) {
        ui_plot_view_reset(&st->view_step);
        ui_plot_view_reset(&st->view_impulse);
    }
    y += 32.0f;

    if (ui_toggle_chip((Rectangle){x, y, w, 24.0f},
                       "Auto Horizon (Dominant Poles)", &st->time_auto_horizon, t)) {
        ui_plot_view_reset(&st->view_step);
        ui_plot_view_reset(&st->view_impulse);
    }
    y += 30.0f;

    if (!st->time_auto_horizon) {
        if (ui_slider_row((Rectangle){x, y, w, 34.0f},
                          "Horizon Tf", "s", &st->time_t_final_s, 0.2, 60.0, t)) {
            ui_plot_view_reset(&st->view_step);
            ui_plot_view_reset(&st->view_impulse);
        }
        y += 40.0f;
    }

    const RataCtrlTf *tf = NULL;
    if (st->time_target == 2) {
        if (!sys->circ_valid) {
            ui_draw_banner((Rectangle){x, y, w, 34.0f}, sys->circ_err, BANNER_ERROR, t);
            return;
        }
        tf = &sys->circ_tf;
    } else {
        if (!sys->valid) {
            ui_draw_banner((Rectangle){x, y, w, 34.0f}, sys->err_msg, BANNER_ERROR, t);
            return;
        }
        tf = (st->time_target == 0) ? &sys->closed_loop : &sys->open_loop;
    }

    double tf_req = st->time_auto_horizon ? 0.0 : st->time_t_final_s;
    RataCtrlTimeResp step_r, imp_r;
    RataStatus st_s = ctrl_step_response(tf, tf_req, 500u, &step_r, ctx->frame_arena);
    RataStatus st_i = ctrl_impulse_response(tf, tf_req, 500u, &imp_r, ctx->frame_arena);
    if (st_s != RATA_OK || st_i != RATA_OK) {
        ui_draw_banner((Rectangle){x, y, w, 34.0f},
                       "Improper TF (deg N > deg D): unbounded impulse.", BANNER_ERROR, t);
        return;
    }

    DrawLine((int)x, (int)y, (int)(x + w), (int)y, t->border);
    y += 8.0f;
    ui_draw_text(t, "Unit Step Transient Metrics:", x, y, 12.5f, t->accent);
    y += 20.0f;

    if (step_r.diverged) {
        ui_draw_banner((Rectangle){x, y, w, 32.0f},
                       "DIVERGED: Unstable response exceeded +/-1e15!", BANNER_ERROR, t);
        y += 38.0f;
    } else if (step_r.specs.specs_valid) {
        char buf[96];
        snprintf(buf, sizeof(buf), "Final Value y_ss : %.4g", step_r.specs.y_final);
        ui_draw_text(t, buf, x, y, 12.0f, t->text_primary); y += 18.0f;
        snprintf(buf, sizeof(buf), "Rise Time tr (10-90%%) : %.4g s", step_r.specs.rise_time_s);
        ui_draw_text(t, buf, x, y, 12.0f, t->text_primary); y += 18.0f;
        snprintf(buf, sizeof(buf), "Peak Value / Time : %.4g @ %.4g s",
                 step_r.specs.peak_val, step_r.specs.peak_time_s);
        ui_draw_text(t, buf, x, y, 12.0f, t->text_primary); y += 18.0f;
        snprintf(buf, sizeof(buf), "Overshoot %%OS : %.2f %%", step_r.specs.overshoot_pct);
        ui_draw_text(t, buf, x, y, 12.0f, t->text_primary); y += 18.0f;
        snprintf(buf, sizeof(buf), "Settling Ts (+/-2%%) : %.4g s", step_r.specs.settling_time_2pct_s);
        ui_draw_text(t, buf, x, y, 12.0f, t->text_primary); y += 22.0f;
    } else {
        ui_ratacalc_draw_elided(t, "Transient specs N/A (unstable, marginal, or y_ss = 0).",
                                x, y, w, 11.8f, t->warning);
        y += 22.0f;
    }

    if (fabs(imp_r.direct_impulse_weight) > 1.0e-12) {
        char dbuf[96];
        snprintf(dbuf, sizeof(dbuf), "Note: Biproper feedthrough %.3g * delta(t) at t = 0+.",
                 imp_r.direct_impulse_weight);
        ui_ratacalc_draw_elided(t, dbuf, x, y, w, 11.5f, t->warning);
        y += 18.0f;
    }

    if (y + 38.0f < left.y + left.height) {
        DrawLine((int)x, (int)y, (int)(x + w), (int)y, t->border);
        y += 6.0f;
        ui_ratacalc_draw_elided(t, "Assumptions: Zero initial state x(0-) = 0; exact ZOH",
                                x, y, w, 11.2f, t->text_muted);
        ui_ratacalc_draw_elided(t, "matrix exponential exp(A*dt); +/-2% settling band.",
                                x, y + 14.5f, w, 11.2f, t->text_muted);
    }

    float half_h = (right.height - 8.0f) * 0.5f;
    Rectangle top_box = {right.x, right.y, right.width, half_h};
    Rectangle bot_box = {right.x, right.y + half_h + 8.0f, right.width, half_h};

    PlotTrace tr_step = {step_r.t_s, step_r.y, step_r.len, "Step y(t)", t->traces[0], PLOT_LINE, 2.0f};
    PlotMarker smk[3];
    size_t smc = 0u;
    if (step_r.specs.specs_valid) {
        double yf = step_r.specs.y_final;
        smk[smc++] = (PlotMarker){PLOT_MARKER_HLINE, 0.0, yf, "y_ss", t->accent};
        smk[smc++] = (PlotMarker){PLOT_MARKER_HLINE, 0.0, yf * 1.02, NULL, t->text_muted};
        smk[smc++] = (PlotMarker){PLOT_MARKER_HLINE, 0.0, yf * 0.98, NULL, t->text_muted};
    }
    PlotConfig cfg_s = {"Unit Step Response", "Time t (s)", "y(t)", true, true, true, false};
    ui_plot_draw(top_box, &cfg_s, &st->view_step, &tr_step, 1u, smk, smc, t);

    PlotTrace tr_imp = {imp_r.t_s, imp_r.y, imp_r.len, "Impulse h(t)", t->traces[2], PLOT_LINE, 2.0f};
    PlotConfig cfg_i = {"Unit Impulse Response", "Time t (s)", "h(t)", true, true, true, false};
    ui_plot_draw(bot_box, &cfg_i, &st->view_impulse, &tr_imp, 1u, NULL, 0u, t);
}

void ui_rataloop_draw(void *state_ptr, Rectangle viewport, RataWorkspaceCtx *ctx) {
    RataLoopState *st = (RataLoopState *)state_ptr;
    if (st == NULL || ctx == NULL || ctx->theme == NULL || ctx->frame_arena == NULL) {
        return;
    }

    static const char *const tab_labels[RL_TAB_COUNT] = {
        "Block Diagram",
        "Circuit -> G(s)",
        "Step & Impulse",
        "Bode",
        "Nyquist",
        "Root Locus",
        "Routh & SSE"
    };
    Rectangle tab_bar = {viewport.x + 8.0f, viewport.y + 4.0f, viewport.width - 16.0f, 30.0f};
    (void)ui_tab_bar(tab_bar, tab_labels, RL_TAB_COUNT, &st->active_tab, ctx->theme);

    Rectangle body = {
        viewport.x + 8.0f,
        viewport.y + 40.0f,
        viewport.width - 16.0f,
        viewport.height - 48.0f
    };

    RataLoopResolved sys;
    (void)ui_rataloop_resolve_system(st, &sys, ctx->frame_arena);

    switch (st->active_tab) {
        case RL_TAB_DIAGRAM:
            ui_rataloop_draw_diagram_tab(st, &sys, body, ctx);
            break;
        case RL_TAB_CIRCUIT:
            ui_rataloop_draw_circuit_tab(st, &sys, body, ctx);
            break;
        case RL_TAB_TIME:
            draw_tab_time(st, &sys, body, ctx);
            break;
        case RL_TAB_BODE:
            ui_rataloop_draw_bode(st, &sys, body, ctx);
            break;
        case RL_TAB_NYQUIST:
            ui_rataloop_draw_nyquist(st, &sys, body, ctx);
            break;
        case RL_TAB_RLOCUS:
            ui_rataloop_draw_rlocus(st, &sys, body, ctx);
            break;
        case RL_TAB_ROUTH_SSE:
        default:
            ui_rataloop_draw_routh_sse(st, &sys, body, ctx);
            break;
    }
}

static void set_doc_num(RataProjectDoc *doc, const char *key, double val) {
    char buf[48];
    snprintf(buf, sizeof(buf), "%.9g", val);
    (void)project_doc_set(doc, "rataloop", key, buf);
}

static void set_doc_int(RataProjectDoc *doc, const char *key, int val) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", val);
    (void)project_doc_set(doc, "rataloop", key, buf);
}

RataStatus ui_rataloop_save(const void *state_ptr, RataProjectDoc *doc) {
    const RataLoopState *st = (const RataLoopState *)state_ptr;
    if (st == NULL || doc == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    set_doc_int(doc, "active_tab", st->active_tab);
    set_doc_int(doc, "model_source", st->model_source);
    set_doc_int(doc, "direct_kind", st->direct_kind);
    (void)project_doc_set(doc, "rataloop", "tf_num", st->tf_num_str);
    (void)project_doc_set(doc, "rataloop", "tf_den", st->tf_den_str);
    set_doc_num(doc, "rl_k_active", st->rl_k_active);
    set_doc_num(doc, "rl_k_max", st->rl_k_max);

    /* Save Block Diagram nodes & edges compactly */
    set_doc_int(doc, "diag_nodes", (int)st->diagram.node_count);
    set_doc_int(doc, "diag_edges", (int)st->diagram.edge_count);
    for (size_t i = 0u; i < st->diagram.node_count; ++i) {
        const RataDiagramNode *nd = &st->diagram.nodes[i];
        char key[32], val[240];
        snprintf(key, sizeof(key), "dn_%zu", i);
        snprintf(val, sizeof(val), "%d|%.16s|%.1f|%.1f|%d|%.40s|%.40s|%.6g|%.6g|%.6g|%.6g|%.6g",
                 (int)nd->kind, nd->name, (double)nd->x, (double)nd->y, (int)nd->def_kind,
                 nd->num_str, nd->den_str, nd->gain, nd->kp, nd->ki, nd->kd, nd->tau_d);
        (void)project_doc_set(doc, "rataloop", key, val);
    }
    for (size_t e = 0u; e < st->diagram.edge_count; ++e) {
        const RataDiagramEdge *ed = &st->diagram.edges[e];
        char key[32], val[96];
        snprintf(key, sizeof(key), "de_%zu", e);
        snprintf(val, sizeof(val), "%d,%d,%d,%.1f",
                 (int)ed->from_idx, (int)ed->to_idx, (int)ed->sign, (double)ed->arc_offset);
        (void)project_doc_set(doc, "rataloop", key, val);
    }

    /* Save Circuit nodes & components compactly */
    set_doc_int(doc, "circ_in", (int)st->circuit.in_node);
    set_doc_int(doc, "circ_out", (int)st->circuit.out_node);
    set_doc_int(doc, "circ_comps", (int)st->circuit.comp_count);
    for (size_t i = 0u; i < CTRL_CIRC_MAX_NODES; ++i) {
        if (st->circuit.nodes[i].used) {
            char key[32], val[96];
            snprintf(key, sizeof(key), "cn_%zu", i);
            snprintf(val, sizeof(val), "%.16s|%.1f|%.1f",
                     st->circuit.nodes[i].label,
                     (double)st->circuit.nodes[i].x,
                     (double)st->circuit.nodes[i].y);
            (void)project_doc_set(doc, "rataloop", key, val);
        }
    }
    for (size_t i = 0u; i < st->circuit.comp_count; ++i) {
        const RataCircuitComp *c = &st->circuit.comps[i];
        char key[32], val[160];
        snprintf(key, sizeof(key), "cc_%zu", i);
        snprintf(val, sizeof(val), "%d|%.16s|%d|%d|%d|%.24s|%.6g|%.6g|%.6g|%.6g|%d",
                 (int)c->kind, c->name, (int)c->node_a, (int)c->node_b, (int)c->node_c,
                 c->value_str, c->la_h, c->kt_nm_a, c->j_kgm2, c->b_nms, c->motor_pos_out ? 1 : 0);
        (void)project_doc_set(doc, "rataloop", key, val);
    }
    return RATA_OK;
}

static bool next_pipe_field(const char **cursor, char *dst, size_t cap) {
    if (*cursor == NULL || **cursor == '\0') {
        return false;
    }
    const char *p = *cursor;
    const char *bar = strchr(p, '|');
    size_t len = (bar != NULL) ? (size_t)(bar - p) : strlen(p);
    if (len >= cap) { len = cap - 1u; }
    memcpy(dst, p, len);
    dst[len] = '\0';
    *cursor = (bar != NULL) ? (bar + 1) : (p + strlen(p));
    return true;
}

RataStatus ui_rataloop_load(void *state_ptr, const RataProjectDoc *doc) {
    RataLoopState *st = (RataLoopState *)state_ptr;
    if (st == NULL || doc == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    int32_t iv = 0;
    double dv = 0.0;
    const char *s = NULL;

    if (project_doc_get_i32(doc, "rataloop", "active_tab", &iv) && iv >= 0 && iv < RL_TAB_COUNT) {
        st->active_tab = iv;
    }
    if (project_doc_get_i32(doc, "rataloop", "model_source", &iv) && iv >= 0 && iv <= 2) {
        st->model_source = iv;
    }
    if (project_doc_get_i32(doc, "rataloop", "direct_kind", &iv) && iv >= 0 && iv <= 3) {
        st->direct_kind = iv;
    }
    s = project_doc_get(doc, "rataloop", "tf_num");
    if (s != NULL && s[0] != '\0') { snprintf(st->tf_num_str, sizeof(st->tf_num_str), "%s", s); }
    s = project_doc_get(doc, "rataloop", "tf_den");
    if (s != NULL && s[0] != '\0') { snprintf(st->tf_den_str, sizeof(st->tf_den_str), "%s", s); }
    if (project_doc_get_double(doc, "rataloop", "rl_k_active", &dv) && dv >= 0.0) {
        st->rl_k_active = dv;
        snprintf(st->rl_k_buf, sizeof(st->rl_k_buf), "%.4g", dv);
    }
    if (project_doc_get_double(doc, "rataloop", "rl_k_max", &dv) && dv > 0.0) {
        st->rl_k_max = dv;
    }

    int32_t d_nodes = 0, d_edges = 0;
    if (project_doc_get_i32(doc, "rataloop", "diag_nodes", &d_nodes) &&
        d_nodes >= 2 && d_nodes <= (int32_t)CTRL_DIAG_MAX_NODES &&
        project_doc_get_i32(doc, "rataloop", "diag_edges", &d_edges) &&
        d_edges >= 0 && d_edges <= (int32_t)CTRL_DIAG_MAX_EDGES) {
        memset(&st->diagram, 0, sizeof(st->diagram));
        for (int32_t i = 0; i < d_nodes; ++i) {
            char key[32], f[96];
            snprintf(key, sizeof(key), "dn_%d", (int)i);
            const char *cur = project_doc_get(doc, "rataloop", key);
            if (cur == NULL) { break; }
            RataDiagramNode *nd = &st->diagram.nodes[st->diagram.node_count++];
            if (next_pipe_field(&cur, f, sizeof(f))) { nd->kind = (RataCtrlNodeKind)atoi(f); }
            (void)next_pipe_field(&cur, nd->name, sizeof(nd->name));
            if (next_pipe_field(&cur, f, sizeof(f))) { nd->x = (float)atof(f); }
            if (next_pipe_field(&cur, f, sizeof(f))) { nd->y = (float)atof(f); }
            if (next_pipe_field(&cur, f, sizeof(f))) { nd->def_kind = (RataCtrlBlockDefKind)atoi(f); }
            (void)next_pipe_field(&cur, nd->num_str, sizeof(nd->num_str));
            (void)next_pipe_field(&cur, nd->den_str, sizeof(nd->den_str));
            if (next_pipe_field(&cur, f, sizeof(f))) { nd->gain = atof(f); }
            if (next_pipe_field(&cur, f, sizeof(f))) { nd->kp = atof(f); }
            if (next_pipe_field(&cur, f, sizeof(f))) { nd->ki = atof(f); }
            if (next_pipe_field(&cur, f, sizeof(f))) { nd->kd = atof(f); }
            if (next_pipe_field(&cur, f, sizeof(f))) { nd->tau_d = atof(f); }
        }
        for (int32_t e = 0; e < d_edges; ++e) {
            char key[32];
            snprintf(key, sizeof(key), "de_%d", (int)e);
            const char *es = project_doc_get(doc, "rataloop", key);
            int fr = 0, to = 0, sg = 1;
            double ao = 0.0;
            if (es != NULL && sscanf(es, "%d,%d,%d,%lf", &fr, &to, &sg, &ao) == 4) {
                (void)ctrl_diagram_add_edge(&st->diagram, fr, to, sg, (float)ao);
            }
        }
        st->diag_zoom = 0.0f;
    }

    int32_t c_comps = -1;
    if (project_doc_get_i32(doc, "rataloop", "circ_comps", &c_comps) &&
        c_comps >= 0 && c_comps <= (int32_t)CTRL_CIRC_MAX_COMPS) {
        memset(&st->circuit, 0, sizeof(st->circuit));
        for (size_t i = 0u; i < CTRL_CIRC_MAX_NODES; ++i) {
            char key[32], f[64];
            snprintf(key, sizeof(key), "cn_%zu", i);
            const char *cur = project_doc_get(doc, "rataloop", key);
            if (cur != NULL) {
                st->circuit.nodes[i].used = true;
                (void)next_pipe_field(&cur, st->circuit.nodes[i].label, sizeof(st->circuit.nodes[i].label));
                if (next_pipe_field(&cur, f, sizeof(f))) { st->circuit.nodes[i].x = (float)atof(f); }
                if (next_pipe_field(&cur, f, sizeof(f))) { st->circuit.nodes[i].y = (float)atof(f); }
            }
        }
        if (project_doc_get_i32(doc, "rataloop", "circ_in", &iv))  { st->circuit.in_node = iv; }
        if (project_doc_get_i32(doc, "rataloop", "circ_out", &iv)) { st->circuit.out_node = iv; }
        for (int32_t i = 0; i < c_comps; ++i) {
            char key[32], f[64];
            snprintf(key, sizeof(key), "cc_%d", (int)i);
            const char *cur = project_doc_get(doc, "rataloop", key);
            if (cur == NULL) { break; }
            RataCircuitComp *c = &st->circuit.comps[st->circuit.comp_count++];
            if (next_pipe_field(&cur, f, sizeof(f))) { c->kind = (RataCircuitCompKind)atoi(f); }
            (void)next_pipe_field(&cur, c->name, sizeof(c->name));
            if (next_pipe_field(&cur, f, sizeof(f))) { c->node_a = atoi(f); }
            if (next_pipe_field(&cur, f, sizeof(f))) { c->node_b = atoi(f); }
            if (next_pipe_field(&cur, f, sizeof(f))) { c->node_c = atoi(f); }
            (void)next_pipe_field(&cur, c->value_str, sizeof(c->value_str));
            if (ctrl_parse_si_value(c->value_str, &c->value) != RATA_OK) { c->value = 1.0; }
            if (next_pipe_field(&cur, f, sizeof(f))) { c->la_h = atof(f); }
            if (next_pipe_field(&cur, f, sizeof(f))) { c->kt_nm_a = atof(f); }
            if (next_pipe_field(&cur, f, sizeof(f))) { c->j_kgm2 = atof(f); }
            if (next_pipe_field(&cur, f, sizeof(f))) { c->b_nms = atof(f); }
            if (next_pipe_field(&cur, f, sizeof(f))) { c->motor_pos_out = (atoi(f) != 0); }
        }
        st->circ_zoom = 0.0f;
    }

    ui_rataloop_reset_views(st);
    return RATA_OK;
}
