#include "ui/ui_rataloop_freq.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui/ui_formula.h"
#include "ui/ui_ratacalc.h"
#include "ui/ui_widgets.h"

void ui_rataloop_draw_bode(RataLoopState *st,
                           const RataLoopResolved *sys,
                           Rectangle body,
                           RataWorkspaceCtx *ctx) {
    const RataTheme *t = ctx->theme;
    float left_w = 328.0f;
    Rectangle left = {body.x, body.y, left_w, body.height};
    Rectangle right = {body.x + left_w + 8.0f, body.y, body.width - left_w - 8.0f, body.height};

    ui_draw_panel(left, t);
    ui_draw_section_title((Rectangle){left.x, left.y, left.width, 28.0f},
                          "Bode & Stability Margins", t);

    float x = left.x + 8.0f;
    float w = left.width - 16.0f;
    float y = left.y + 36.0f;

    if (ui_toggle_chip((Rectangle){x, y, w, 24.0f},
                       "Auto Frequency Decades", &st->bode_auto_freq, t)) {
        ui_plot_view_reset(&st->view_bode_mag);
        ui_plot_view_reset(&st->view_bode_phase);
    }
    y += 30.0f;

    if (!st->bode_auto_freq) {
        if (ui_slider_row((Rectangle){x, y, w, 32.0f},
                          "log10 w_min", "dec", &st->bode_log_wmin, -4.0, 2.0, t)) {
            ui_plot_view_reset(&st->view_bode_mag);
            ui_plot_view_reset(&st->view_bode_phase);
        }
        y += 36.0f;
        if (ui_slider_row((Rectangle){x, y, w, 32.0f},
                          "log10 w_max", "dec", &st->bode_log_wmax, -1.0, 6.0, t)) {
            ui_plot_view_reset(&st->view_bode_mag);
            ui_plot_view_reset(&st->view_bode_phase);
        }
        y += 38.0f;
    }

    if (!sys->valid) {
        ui_draw_banner((Rectangle){x, y, w, 34.0f}, sys->err_msg, BANNER_ERROR, t);
        return;
    }

    double w0 = st->bode_auto_freq ? 0.0 : pow(10.0, st->bode_log_wmin);
    double w1 = st->bode_auto_freq ? 0.0 : pow(10.0, st->bode_log_wmax);
    if (!st->bode_auto_freq && w1 <= w0 * 1.2) {
        w1 = w0 * 100.0;
    }

    RataCtrlBode bode;
    if (ctrl_bode(&sys->open_loop, w0, w1, 600u, &bode, ctx->frame_arena) != RATA_OK) {
        ui_draw_banner((Rectangle){x, y, w, 34.0f}, "Bode evaluation failed.", BANNER_ERROR, t);
        return;
    }

    DrawLine((int)x, (int)y, (int)(x + w), (int)y, t->border);
    y += 8.0f;
    ui_draw_text(t, "Open-Loop L(jw) Margins:", x, y, 12.5f, t->accent);
    y += 20.0f;

    char line[112];
    if (bode.has_gain_crossover) {
        Color pm_c = (bode.phase_margin_deg > 0.0) ? t->success : t->danger;
        snprintf(line, sizeof(line), "Gain Xover w_gc : %.4g rad/s", bode.w_gc_rad_s);
        ui_draw_text(t, line, x, y, 12.0f, t->text_primary); y += 18.0f;
        snprintf(line, sizeof(line), "Phase Margin PM : %+.2f deg", bode.phase_margin_deg);
        ui_draw_text(t, line, x, y, 12.5f, pm_c); y += 20.0f;
    } else {
        ui_draw_text(t, "Gain Xover w_gc : None (|L| != 0 dB)", x, y, 12.0f, t->text_secondary);
        y += 20.0f;
    }

    if (bode.has_phase_crossover) {
        Color gm_c = (bode.gain_margin_db > 0.0) ? t->success : t->danger;
        snprintf(line, sizeof(line), "Phase Xover w_pc : %.4g rad/s", bode.w_pc_rad_s);
        ui_draw_text(t, line, x, y, 12.0f, t->text_primary); y += 18.0f;
        snprintf(line, sizeof(line), "Gain Margin GM : %+.2f dB", bode.gain_margin_db);
        ui_draw_text(t, line, x, y, 12.5f, gm_c); y += 22.0f;
    } else {
        ui_draw_text(t, "Phase Xover w_pc : None (arg L != -180 deg)", x, y, 12.0f, t->text_secondary);
        y += 18.0f;
        ui_draw_text(t, "Gain Margin GM : +inf dB", x, y, 12.5f, t->success);
        y += 22.0f;
    }

    if (bode.has_jw_pole_clamped) {
        ui_draw_banner((Rectangle){x, y, w, 32.0f},
                       "jw-axis pole clamped at +200 dB.", BANNER_WARN, t);
        y += 38.0f;
    }

    if (y + 38.0f < left.y + left.height) {
        DrawLine((int)x, (int)y, (int)(x + w), (int)y, t->border);
        y += 6.0f;
        ui_ratacalc_draw_elided(t, "Assumptions: Unity feedback margins; unwrapped phase",
                                x, y, w, 11.2f, t->text_muted);
        ui_ratacalc_draw_elided(t, "anchored to analytic w -> 0+ sheet.",
                                x, y + 14.5f, w, 11.2f, t->text_muted);
    }

    float half_h = (right.height - 8.0f) * 0.5f;
    Rectangle top_box = {right.x, right.y, right.width, half_h};
    Rectangle bot_box = {right.x, right.y + half_h + 8.0f, right.width, half_h};

    st->view_bode_mag.log_x = true;
    st->view_bode_phase.log_x = true;

    PlotMarker mmk[3];
    size_t mmc = 0u;
    mmk[mmc++] = (PlotMarker){PLOT_MARKER_HLINE, 0.0, 0.0, "0 dB", t->text_muted};
    if (bode.has_gain_crossover) {
        mmk[mmc++] = (PlotMarker){PLOT_MARKER_VLINE, bode.w_gc_rad_s, 0.0, "w_gc", t->success};
    }
    if (bode.has_phase_crossover) {
        mmk[mmc++] = (PlotMarker){PLOT_MARKER_VLINE, bode.w_pc_rad_s, 0.0, NULL, t->warning};
    }

    PlotTrace tr_m = {bode.omega_rad_s, bode.mag_db, bode.len, "|L(jw)| dB", t->traces[0], PLOT_LINE, 2.0f};
    PlotConfig cfg_m = {"Bode Magnitude |L(jw)|", "Freq w (rad/s)", "Mag dB", true, true, false, false};
    ui_plot_draw(top_box, &cfg_m, &st->view_bode_mag, &tr_m, 1u, mmk, mmc, t);

    PlotMarker pmk[3];
    size_t pmc = 0u;
    pmk[pmc++] = (PlotMarker){PLOT_MARKER_HLINE, 0.0, -180.0, "-180 deg", t->warning};
    if (bode.has_gain_crossover) {
        pmk[pmc++] = (PlotMarker){PLOT_MARKER_VLINE, bode.w_gc_rad_s, 0.0, NULL, t->success};
    }
    if (bode.has_phase_crossover) {
        pmk[pmc++] = (PlotMarker){PLOT_MARKER_VLINE, bode.w_pc_rad_s, 0.0, "w_pc", t->warning};
    }

    PlotTrace tr_p = {bode.omega_rad_s, bode.phase_deg, bode.len, "arg L(jw)", t->traces[1], PLOT_LINE, 2.0f};
    PlotConfig cfg_p = {"Bode Phase arg L(jw)", "Freq w (rad/s)", "Ph deg", true, true, false, false};
    ui_plot_draw(bot_box, &cfg_p, &st->view_bode_phase, &tr_p, 1u, pmk, pmc, t);
}

void ui_rataloop_draw_nyquist(RataLoopState *st,
                              const RataLoopResolved *sys,
                              Rectangle body,
                              RataWorkspaceCtx *ctx) {
    const RataTheme *t = ctx->theme;
    float left_w = 328.0f;
    Rectangle left = {body.x, body.y, left_w, body.height};
    Rectangle right = {body.x + left_w + 8.0f, body.y, body.width - left_w - 8.0f, body.height};

    ui_draw_panel(left, t);
    ui_draw_section_title((Rectangle){left.x, left.y, left.width, 28.0f},
                          "Nyquist & Cauchy Criterion", t);

    float x = left.x + 8.0f;
    float w = left.width - 16.0f;
    float y = left.y + 36.0f;

    if (ui_slider_row((Rectangle){x, y, w, 34.0f},
                      "Clamp Radius", "", &st->nyq_clamp_r, 2.0, 50.0, t)) {
        ui_plot_view_reset(&st->view_nyquist);
    }
    y += 40.0f;
    if (ui_toggle_chip((Rectangle){x, y, w, 24.0f},
                       "Show w < 0 Conjugate Mirror", &st->nyq_show_mirror, t)) {
        ui_plot_view_reset(&st->view_nyquist);
    }
    y += 28.0f;
    (void)ui_toggle_chip((Rectangle){x, y, w, 24.0f},
                         "Show |L(jw)| = 1 Crossover Circle", &st->nyq_show_unit_circle, t);
    y += 32.0f;

    if (!sys->valid) {
        ui_draw_banner((Rectangle){x, y, w, 34.0f}, sys->err_msg, BANNER_ERROR, t);
        return;
    }

    RataCtrlNyquist nyq;
    if (ctrl_nyquist(&sys->open_loop, 0.0, 0.0, 450u, st->nyq_clamp_r, &nyq, ctx->frame_arena) != RATA_OK) {
        ui_draw_banner((Rectangle){x, y, w, 34.0f}, "Nyquist contour failed.", BANNER_ERROR, t);
        return;
    }

    DrawLine((int)x, (int)y, (int)(x + w), (int)y, t->border);
    y += 8.0f;
    ui_draw_text(t, "Cauchy Principle (Z = N + P):", x, y, 12.5f, t->accent);
    y += 20.0f;

    char line[112];
    snprintf(line, sizeof(line), "Open-Loop RHP Poles (P) : %d", (int)nyq.open_rhp_poles);
    ui_draw_text(t, line, x, y, 12.0f, t->text_primary); y += 18.0f;
    snprintf(line, sizeof(line), "CW Encirclements of (-1, 0) (N) : %+d", (int)nyq.net_encirclements);
    ui_draw_text(t, line, x, y, 12.0f, t->text_primary); y += 18.0f;
    snprintf(line, sizeof(line), "Closed-Loop RHP Poles (Z) : %d", (int)nyq.closed_rhp_poles);
    ui_draw_text(t, line, x, y, 12.0f, t->text_primary); y += 20.0f;

    Color vc = nyq.cl_stable ? t->success : t->danger;
    ui_ratacalc_draw_elided(t, nyq.cl_stable
                                   ? "Verdict: Unity Feedback STABLE (Z = 0)"
                                   : "Verdict: Unity Feedback UNSTABLE",
                            x, y, w, 12.5f, vc);
    y += 24.0f;

    if (nyq.has_jw_axis_poles) {
        ui_draw_banner((Rectangle){x, y, w, 34.0f},
                       "jw-axis poles indented into RHP (sigma = +0+).", BANNER_WARN, t);
        y += 40.0f;
    }

    if (y + 38.0f < left.y + left.height) {
        DrawLine((int)x, (int)y, (int)(x + w), (int)y, t->border);
        y += 6.0f;
        ui_ratacalc_draw_elided(t, "Assumption: Unity negative feedback 1 + L(s) = 0;",
                                x, y, w, 11.2f, t->text_muted);
        ui_ratacalc_draw_elided(t, "critical point at -1 + j0.",
                                x, y + 14.5f, w, 11.2f, t->text_muted);
    }

    st->view_nyquist.equal_aspect = true;
    PlotTrace traces[2];
    size_t tc = 0u;
    traces[tc++] = (PlotTrace){nyq.re_pos, nyq.im_pos, nyq.half_len, "w > 0", t->traces[0], PLOT_LINE, 2.2f};
    if (st->nyq_show_mirror) {
        traces[tc++] = (PlotTrace){nyq.re_neg, nyq.im_neg, nyq.half_len, "w < 0", t->traces[2], PLOT_LINE, 1.5f};
    }

    PlotMarker mk[1] = {
        {PLOT_MARKER_POLE, -1.0, 0.0, "-1 + j0", t->danger}
    };
    PlotConfig cfg = {
        "Nyquist Contour L(jw)",
        "Re{L(jw)}",
        "Im{L}",
        true, true, true, st->nyq_show_unit_circle
    };
    ui_plot_draw(right, &cfg, &st->view_nyquist, traces, tc, mk, 1u, t);
}

void ui_rataloop_draw_rlocus(RataLoopState *st,
                             const RataLoopResolved *sys,
                             Rectangle body,
                             RataWorkspaceCtx *ctx) {
    const RataTheme *t = ctx->theme;
    float left_w = 328.0f;
    Rectangle left = {body.x, body.y, left_w, body.height};
    Rectangle right = {body.x + left_w + 8.0f, body.y, body.width - left_w - 8.0f, body.height};

    ui_draw_panel(left, t);
    ui_draw_section_title((Rectangle){left.x, left.y, left.width, 28.0f},
                          "Evan's Root Locus", t);

    float x = left.x + 8.0f;
    float w = left.width - 16.0f;
    float y = left.y + 36.0f;

    if (ui_slider_row((Rectangle){x, y, w, 34.0f},
                      "Sweep K_max", "", &st->rl_k_max, 2.0, 200.0, t)) {
        if (st->rl_k_active > st->rl_k_max) {
            st->rl_k_active = st->rl_k_max;
        }
        snprintf(st->rl_k_buf, sizeof(st->rl_k_buf), "%.4g", st->rl_k_active);
        ui_plot_view_reset(&st->view_rlocus);
    }
    y += 38.0f;

    if (ui_slider_row((Rectangle){x, y, w, 34.0f},
                      "Active Gain K", "", &st->rl_k_active, 0.0, st->rl_k_max, t)) {
        snprintf(st->rl_k_buf, sizeof(st->rl_k_buf), "%.4g", st->rl_k_active);
    }
    y += 38.0f;

    if (ui_text_field((Rectangle){x, y, w, 40.0f},
                      "Exact Gain K (1 + K L(s) = 0)",
                      st->rl_k_buf, (int)sizeof(st->rl_k_buf), 3401, ctx->focus, t)) {
        char *ep = NULL;
        double kv = strtod(st->rl_k_buf, &ep);
        if (ep != st->rl_k_buf && isfinite(kv) && kv >= 0.0) {
            st->rl_k_active = kv;
            if (kv > st->rl_k_max) {
                st->rl_k_max = kv * 1.25;
                ui_plot_view_reset(&st->view_rlocus);
            }
        }
    }
    y += 46.0f;

    if (!sys->valid) {
        ui_draw_banner((Rectangle){x, y, w, 34.0f}, sys->err_msg, BANNER_ERROR, t);
        return;
    }

    RataCtrlRootLocus rl;
    if (ctrl_root_locus(&sys->open_loop, st->rl_k_max, st->rl_k_active, 160u, &rl, ctx->frame_arena) != RATA_OK) {
        ui_draw_banner((Rectangle){x, y, w, 34.0f},
                       "Root locus requires non-constant L(s) (deg >= 1).", BANNER_WARN, t);
        return;
    }

    DrawLine((int)x, (int)y, (int)(x + w), (int)y, t->border);
    y += 8.0f;
    Color sc = (rl.active_stability == CTRL_STABLE)
                   ? t->success
                   : ((rl.active_stability == CTRL_MARGINAL) ? t->warning : t->danger);
    ui_ratacalc_draw_elided(t, ctrl_stability_str(rl.active_stability), x, y, w, 12.2f, sc);
    y += 19.0f;

    char buf[112];
    snprintf(buf, sizeof(buf), "Branches : %zu  |  Asymptotes (n - m) : %zu",
             rl.num_branches, rl.num_asymptotes);
    ui_draw_text(t, buf, x, y, 11.8f, t->text_primary); y += 17.0f;
    if (rl.num_asymptotes > 0u) {
        snprintf(buf, sizeof(buf), "Centroid sigma_a : %.4g rad/s", rl.centroid_sigma);
        ui_draw_text(t, buf, x, y, 11.8f, t->text_secondary); y += 18.0f;
    }

    ui_draw_text(t, "Closed-Loop Poles @ Active K:", x, y, 12.0f, t->accent);
    y += 17.0f;
    for (size_t i = 0u; i < rl.num_active_poles && y + 16.0f < left.y + left.height; ++i) {
        cplx p = rl.active_poles[i];
        if (fabs(p.im) <= 1.0e-6) {
            snprintf(buf, sizeof(buf), "  s_%zu = %+.4g rad/s", i + 1u, p.re);
        } else {
            snprintf(buf, sizeof(buf), "  s_%zu = %+.4g %+.4gj rad/s", i + 1u, p.re, p.im);
        }
        ui_ratacalc_draw_elided(t, buf, x, y, w, 11.5f, t->text_primary);
        y += 15.5f;
    }

    Color branch_cols[4] = {t->traces[0], t->traces[2], t->traces[3], t->traces[4]};
    PlotTrace traces[RATA_CTRL_MAX_ORDER];
    size_t tc = 0u;
    for (size_t b = 0u; b < rl.num_branches && tc < RATA_CTRL_MAX_ORDER; ++b) {
        traces[tc++] = (PlotTrace){
            rl.branch_re + b * rl.num_gains,
            rl.branch_im + b * rl.num_gains,
            rl.num_gains,
            (b == 0u) ? "Locus K>=0" : NULL,
            branch_cols[b & 3u],
            PLOT_LINE,
            2.0f
        };
    }

    PlotMarker mk[3u * RATA_CTRL_MAX_ORDER + 2u];
    size_t mc = 0u;
    mk[mc++] = (PlotMarker){PLOT_MARKER_VLINE, 0.0, 0.0, "jw axis", t->warning};

    RataCtrlPoleZero ol_pz;
    if (ctrl_poles_zeros(&sys->open_loop, &ol_pz, ctx->frame_arena) == RATA_OK) {
        for (size_t i = 0u; i < ol_pz.num_poles; ++i) {
            mk[mc++] = (PlotMarker){
                PLOT_MARKER_POLE, ol_pz.poles[i].re, ol_pz.poles[i].im,
                (i == 0u) ? "OL Pole" : NULL, t->text_secondary
            };
        }
        for (size_t i = 0u; i < ol_pz.num_zeros; ++i) {
            mk[mc++] = (PlotMarker){
                PLOT_MARKER_ZERO, ol_pz.zeros[i].re, ol_pz.zeros[i].im,
                (i == 0u) ? "OL Zero" : NULL, t->traces[0]
            };
        }
    }
    for (size_t i = 0u; i < rl.num_active_poles; ++i) {
        mk[mc++] = (PlotMarker){
            PLOT_MARKER_POLE, rl.active_poles[i].re, rl.active_poles[i].im,
            (i == 0u) ? "CL(K)" : NULL, t->traces[1]
        };
    }

    PlotConfig cfg = {
        "Root Locus (1 + K L(s) = 0)",
        "Real sigma (1/s)",
        "Im w",
        true, true, true, false
    };
    ui_plot_draw(right, &cfg, &st->view_rlocus, traces, tc, mk, mc, t);
}

static void draw_routh_grid(Rectangle panel,
                            const RataRouthTable *rt,
                            const RataCtrlTf *tf,
                            const RataTheme *t) {
    ui_draw_panel(panel, t);
    char pstr[88], hdr[136];
    ctrl_format_poly_s(tf->den, tf->den_deg, pstr, sizeof(pstr));
    snprintf(hdr, sizeof(hdr), "Routh-Hurwitz Array: D(s) = %.84s", pstr);
    ui_draw_section_title((Rectangle){panel.x, panel.y, panel.width, 28.0f}, hdr, t);

    ui_begin_scissor(t, panel.x + 2.0f, panel.y + 30.0f, panel.width - 4.0f, panel.height - 32.0f);

    float x0 = panel.x + 12.0f;
    float y0 = panel.y + 36.0f;
    float label_w = 54.0f;
    size_t max_cols = (rt->num_cols < 8u) ? rt->num_cols : 8u;
    float col_w = (panel.width - label_w - 28.0f) / (float)((max_cols > 0u) ? max_cols : 1u);
    if (col_w > 115.0f) { col_w = 115.0f; }
    if (col_w < 62.0f)  { col_w = 62.0f; }

    float row_h = (panel.height - 46.0f) / (float)((rt->num_rows > 0u) ? rt->num_rows : 1u);
    if (row_h > 28.0f) { row_h = 28.0f; }
    if (row_h < 18.0f) { row_h = 18.0f; }

    int prev_sgn = (rt->cells[0][0] >= 0.0) ? 1 : -1;
    for (size_t r = 0u; r < rt->num_rows; ++r) {
        float ry = y0 + (float)r * row_h;
        if (ry + row_h > panel.y + panel.height + 4.0f) {
            break;
        }
        char slbl[24];
        snprintf(slbl, sizeof(slbl), "s^%d", (int)rt->row_powers[r]);
        ui_draw_text(t, slbl, x0, ry + 3.0f, 12.5f, t->accent);
        DrawLine((int)(x0 + label_w - 6.0f), (int)ry,
                 (int)(x0 + label_w - 6.0f), (int)(ry + row_h), t->border);

        double c0 = rt->cells[r][0];
        bool flipped = false;
        if (r > 0u && fabs(c0) > 1.0e-13) {
            int sgn = (c0 > 0.0) ? 1 : -1;
            if (sgn != prev_sgn) {
                flipped = true;
                prev_sgn = sgn;
            }
        }

        for (size_t j = 0u; j < max_cols; ++j) {
            float cx = x0 + label_w + (float)j * col_w;
            Rectangle cell = {cx, ry, col_w - 4.0f, row_h - 2.0f};
            Color bg = (j == 0u) ? t->bg_plot : t->bg_panel;
            Color bd = (j == 0u && flipped) ? t->danger : t->border;
            DrawRectangleRec(cell, bg);
            DrawRectangleLinesEx(cell, 1.0f, bd);

            char vbuf[32];
            snprintf(vbuf, sizeof(vbuf), "%.4g", rt->cells[r][j]);
            Color tc = (j == 0u) ? (flipped ? t->danger : t->text_primary) : t->text_secondary;
            ui_ratacalc_draw_elided(t, vbuf, cell.x + 6.0f, cell.y + 3.0f,
                                    cell.width - 10.0f, 12.0f, tc);
        }
    }

    EndScissorMode();
}

static void fmt_err_const(double v, const char *unit, char *out, size_t cap) {
    if (isinf(v)) {
        snprintf(out, cap, "inf%s%s", (unit[0] != '\0') ? " " : "", unit);
    } else {
        calc_format_si(v, unit, out, cap);
    }
}

void ui_rataloop_draw_routh_sse(RataLoopState *st,
                                const RataLoopResolved *sys,
                                Rectangle body,
                                RataWorkspaceCtx *ctx) {
    const RataTheme *t = ctx->theme;
    float left_w = 340.0f;
    Rectangle left = {body.x, body.y, left_w, body.height};
    Rectangle right = {body.x + left_w + 8.0f, body.y, body.width - left_w - 8.0f, body.height};

    ui_draw_panel(left, t);
    ui_draw_section_title((Rectangle){left.x, left.y, left.width, 28.0f},
                          "Routh & Steady-State Error", t);

    float x = left.x + 8.0f;
    float w = left.width - 16.0f;
    float y = left.y + 36.0f;

    static const char *const r_tgts[2] = {"Closed-Loop D_T(s)", "Open-Loop D_L(s)"};
    (void)ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, r_tgts, 2, &st->routh_target, t);
    y += 32.0f;

    if (!sys->valid) {
        ui_draw_banner((Rectangle){x, y, w, 34.0f}, sys->err_msg, BANNER_ERROR, t);
        return;
    }

    const RataCtrlTf *r_tf = (st->routh_target == 0) ? &sys->closed_loop : &sys->open_loop;
    RataRouthTable rt;
    RataCtrlSse sse;
    (void)ctrl_routh_table(r_tf, &rt, ctx->frame_arena);
    (void)ctrl_steady_state_error(&sys->open_loop, &sse, ctx->frame_arena);

    ui_draw_text(t, "Routh-Hurwitz Summary:", x, y, 12.5f, t->accent);
    y += 19.0f;

    char buf[112];
    snprintf(buf, sizeof(buf), "Polynomial Order : n = %zu", rt.deg);
    ui_draw_text(t, buf, x, y, 12.0f, t->text_primary); y += 18.0f;
    snprintf(buf, sizeof(buf), "Col-1 Sign Changes (RHP Roots) : %d", (int)rt.sign_changes);
    ui_draw_text(t, buf, x, y, 12.0f, (rt.sign_changes == 0) ? t->success : t->danger); y += 19.0f;

    Color sc = (rt.stability == CTRL_STABLE)
                   ? t->success
                   : ((rt.stability == CTRL_MARGINAL) ? t->warning : t->danger);
    ui_ratacalc_draw_elided(t, ctrl_stability_str(rt.stability), x, y, w, 12.0f, sc);
    y += 20.0f;

    if (rt.used_eps_shift) {
        ui_ratacalc_draw_elided(t, "Special Case 1: First-col 0 replaced by +eps (1e-7).",
                                x, y, w, 11.4f, t->warning);
        y += 17.0f;
    }
    if (rt.used_aux_deriv) {
        ui_ratacalc_draw_elided(t, "Special Case 2: Zero row replaced by dA(s)/ds.",
                                x, y, w, 11.4f, t->warning);
        y += 17.0f;
    }

    DrawLine((int)x, (int)y + 2, (int)(x + w), (int)y + 2, t->border);
    y += 10.0f;
    ui_draw_text(t, "Unity-Feedback Static Error Constants:", x, y, 12.5f, t->accent);
    y += 19.0f;

    snprintf(buf, sizeof(buf), "System Type (poles at s = 0 in L) : Type %d", (int)sse.system_type);
    ui_draw_text(t, buf, x, y, 12.0f, t->text_primary); y += 18.0f;

    char kps[32], kvs[32], kas[32];
    fmt_err_const(sse.kp, "", kps, sizeof(kps));
    fmt_err_const(sse.kv, "1/s", kvs, sizeof(kvs));
    fmt_err_const(sse.ka, "1/s^2", kas, sizeof(kas));
    snprintf(buf, sizeof(buf), "Kp = %s  |  Kv = %s", kps, kvs);
    ui_ratacalc_draw_elided(t, buf, x, y, w, 11.8f, t->text_secondary); y += 17.0f;
    snprintf(buf, sizeof(buf), "Ka = %s", kas);
    ui_ratacalc_draw_elided(t, buf, x, y, w, 11.8f, t->text_secondary); y += 22.0f;

    ui_draw_banner((Rectangle){x, y, w, 34.0f},
                   sse.cl_stable
                       ? "FVT Valid: Closed-loop 1 + L(s) is stable."
                       : "WARNING: 1 + L(s) UNSTABLE — FVT invalid!",
                   sse.cl_stable ? BANNER_OK : BANNER_ERROR,
                   t);

    /* Right side: top Routh grid + bottom Steady-State Error derivation sheet */
    float top_h = right.height * 0.44f;
    if (top_h < 155.0f) { top_h = 155.0f; }
    Rectangle routh_box = {right.x, right.y, right.width, top_h};
    draw_routh_grid(routh_box, &rt, r_tf, t);

    RataCalcSheet sh;
    calc_sheet_init(&sh,
                    "Unity-Feedback Steady-State Error (Final Value Theorem)",
                    "Assuming E(s) = R(s) / (1 + L(s)) and closed-loop poles strictly in open LHP.");
    calc_sheet_add_given_si(&sh, "Type", (double)sse.system_type, "");
    calc_sheet_add_given(&sh, "Kp", kps);
    calc_sheet_add_given(&sh, "Kv", kvs);
    calc_sheet_add_given(&sh, "Ka", kas);

    char b_step[40], b_ramp[40], b_par[40], sub_s[128], sub_r[128], sub_p[128];
    fmt_err_const(sse.ess_step, "", b_step, sizeof(b_step));
    fmt_err_const(sse.ess_ramp, "", b_ramp, sizeof(b_ramp));
    fmt_err_const(sse.ess_parabola, "", b_par, sizeof(b_par));
    if (!sse.cl_stable) {
        snprintf(b_step, sizeof(b_step), "DIVERGES");
        snprintf(b_ramp, sizeof(b_ramp), "DIVERGES");
        snprintf(b_par, sizeof(b_par), "DIVERGES");
    }
    snprintf(sub_s, sizeof(sub_s), "Kp = lim_{s->0} L(s) = %s  =>  1 / (1 + %s)", kps, kps);
    snprintf(sub_r, sizeof(sub_r), "Kv = lim_{s->0} s*L(s) = %s  =>  1 / (%s)", kvs, kvs);
    snprintf(sub_p, sizeof(sub_p), "Ka = lim_{s->0} s^2*L(s) = %s  =>  1 / (%s)", kas, kas);

    calc_sheet_add_step(&sh, "Unit Step Tracking Error u(t)",
                        "e_{ss,step} = frac{1}{1 + K_p}",
                        sub_s, sse.ess_step, b_step, "");
    calc_sheet_add_step(&sh, "Unit Ramp Tracking Error t*u(t)",
                        "e_{ss,ramp} = frac{1}{K_v}",
                        sub_r, sse.ess_ramp, b_ramp, "");
    calc_sheet_add_step(&sh, "Unit Parabola Tracking Error (t^2/2)*u(t)",
                        "e_{ss,parab} = frac{1}{K_a}",
                        sub_p, sse.ess_parabola, b_par, "");

    Rectangle sse_box = {right.x, right.y + top_h + 8.0f,
                         right.width, right.height - top_h - 8.0f};
    ui_ratacalc_draw_sheet(sse_box, &sh, t, ctx->frame_arena);
}
