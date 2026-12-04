#include "ui/ui_ratacalc.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ui/ui_formula.h"
#include "ui/ui_ratacalc_digital.h"
#include "ui/ui_widgets.h"

void ui_ratacalc_draw_elided(const RataTheme *theme,
                             const char *text,
                             float x,
                             float y,
                             float max_width,
                             float font_size,
                             Color color) {
    if (theme == NULL || text == NULL || text[0] == '\0' || max_width <= 2.0f) {
        return;
    }
    if ((float)ui_measure_text(theme, text, font_size) <= max_width) {
        ui_draw_text(theme, text, x, y, font_size, color);
        return;
    }
    char buf[256];
    size_t slen = strlen(text);
    if (slen >= sizeof(buf) - 4u) {
        slen = sizeof(buf) - 4u;
    }
    while (slen > 0u) {
        memcpy(buf, text, slen);
        memcpy(buf + slen, "...", 4u);
        if ((float)ui_measure_text(theme, buf, font_size) <= max_width) {
            ui_draw_text(theme, buf, x, y, font_size, color);
            return;
        }
        slen--;
    }
}

void ui_ratacalc_draw_sheet(Rectangle bounds,
                            const RataCalcSheet *sheet,
                            const RataTheme *t,
                            RataArena *scratch) {
    if (sheet == NULL || t == NULL || scratch == NULL) {
        return;
    }
    ui_draw_panel(bounds, t);
    ui_draw_section_title((Rectangle){bounds.x, bounds.y, bounds.width, 28.0f},
                          sheet->heading, t);

    if (bounds.height < 60.0f || bounds.width < 80.0f) {
        return;
    }

    ui_begin_scissor(t, bounds.x + 1.0f, bounds.y + 28.0f,
                     bounds.width - 2.0f, bounds.height - 29.0f);

    float gx = bounds.x + 8.0f;
    float gy = bounds.y + 33.0f;
    ui_draw_text(t, "Given:", gx, gy, 11.5f, t->accent);
    gx += (float)ui_measure_text(t, "Given:", 11.5f) + 7.0f;

    for (size_t i = 0u; i < sheet->given_count; ++i) {
        char chip[104];
        snprintf(chip, sizeof(chip), "%s = %s",
                 sheet->givens[i].symbol, sheet->givens[i].value_str);
        float cw = (float)ui_measure_text(t, chip, 11.5f);
        if (gx + cw > bounds.x + bounds.width - 8.0f && gx > bounds.x + 56.0f) {
            gx = bounds.x + 12.0f;
            gy += 14.5f;
        }
        ui_draw_text(t, chip, gx, gy, 11.5f, t->text_secondary);
        gx += cw + 10.0f;
    }

    float y = gy + 17.0f;
    DrawLine((int)(bounds.x + 6.0f), (int)y,
             (int)(bounds.x + bounds.width - 6.0f), (int)y, t->border);
    y += 5.0f;

    if (sheet->step_count > 0u) {
        float avail_h = (bounds.y + bounds.height - 6.0f) - y;
        float gap = 4.5f;
        float card_h = (avail_h - gap * (float)(sheet->step_count - 1u)) /
                       (float)sheet->step_count;
        if (card_h > 106.0f) {
            card_h = 106.0f;
        }
        if (card_h < 56.0f) {
            card_h = 56.0f;
        }

        for (size_t i = 0u; i < sheet->step_count; ++i) {
            const RataCalcStep *sp = &sheet->steps[i];
            Rectangle card = {bounds.x + 6.0f, y, bounds.width - 12.0f, card_h};
            if (card.y > bounds.y + bounds.height) {
                break;
            }
            DrawRectangleRec(card, t->bg_plot);
            DrawRectangleLinesEx(card, 1.0f, t->border);

            /* Right-aligned result badge */
            float tw = (float)ui_measure_text(t, sp->result_str, 12.0f);
            float badge_w = tw + 14.0f;
            if (badge_w < 26.0f) {
                badge_w = 26.0f;
            }
            float max_bw = card.width * 0.46f;
            if (badge_w > max_bw) {
                badge_w = max_bw;
            }
            Rectangle badge = {
                card.x + card.width - badge_w - 5.0f,
                card.y + 3.5f,
                badge_w,
                18.5f
            };
            DrawRectangleRec(badge, t->bg_button_active);
            DrawRectangleLinesEx(badge, 1.0f, t->accent);
            float tx = (tw + 12.0f <= badge.width)
                           ? (badge.x + (badge.width - tw) * 0.5f)
                           : (badge.x + 6.0f);
            ui_ratacalc_draw_elided(t, sp->result_str, tx, badge.y + 2.5f,
                                    badge.width - 8.0f, 12.0f, t->text_primary);

            /* Step header elided strictly before badge */
            char hdr[128];
            snprintf(hdr, sizeof(hdr), "%zu. %s", i + 1u, sp->title);
            float hdr_max_w = badge.x - (card.x + 7.0f) - 6.0f;
            ui_ratacalc_draw_elided(t, hdr, card.x + 7.0f, card.y + 4.5f,
                                     hdr_max_w, 12.0f, t->accent);

            /* Formula markup in middle */
            float sub_h = (card_h >= 74.0f) ? 15.0f : 13.0f;
            float f_top = card.y + 21.5f;
            float f_h = card_h - 21.5f - sub_h - 1.5f;
            if (f_h >= 16.0f) {
                Rectangle f_box = {card.x + 3.0f, f_top, card.width - 6.0f, f_h};
                float f_sz = (card_h >= 82.0f) ? 13.5f : ((card_h >= 68.0f) ? 11.4f : 10.2f);
                ui_formula_draw(f_box, sp->formula, f_sz, t->text_primary, t, scratch);
            }

            /* Substitution readout at bottom */
            char sub_line[192];
            snprintf(sub_line, sizeof(sub_line), "= %s", sp->subst);
            ui_ratacalc_draw_elided(t, sub_line, card.x + 7.0f,
                                    card.y + card_h - sub_h, card.width - 14.0f,
                                    11.2f, t->text_muted);

            y += card_h + gap;
        }
    }

    EndScissorMode();
}

void ui_ratacalc_init(void *state_ptr) {
    RataCalcState *st = (RataCalcState *)state_ptr;
    if (st == NULL) {
        return;
    }
    memset(st, 0, sizeof(*st));
    st->active_tab = RC_TAB_WORKBENCH;

    /* Tab 0: EE Workbench defaults */
    snprintf(st->scratch_src, sizeof(st->scratch_src),
             "R = 50; L = 100e-9; c = 25e-12; f0 = 1 / (2*pi*sqrt(L*c)); Q = (1/R)*sqrt(L/c)");
    st->rf_unit = RF_UNIT_DBM;
    st->rf_sig_val = -75.0;
    st->rf_r_ohm = 50.0;
    st->rf_temp_k = 290.0;
    st->rf_nf_db = 4.0;
    st->rf_bw_mhz = 20.0;
    st->rf_rb_mbps = 10.0;

    /* Tab 1: Analog Modulation defaults */
    st->amod_kind = ANALOG_MOD_AM_DSBLC;
    st->amod_ac_v = 10.0;
    st->amod_fc_khz = 100.0;
    st->amod_am_v = 6.0;
    st->amod_fm_khz = 10.0;
    st->amod_kf_khz_v = 5.0;
    st->amod_kp_rad_v = 0.5;
    st->amod_r_ohm = 50.0;

    /* Tab 2: Link Budget defaults (2.4 GHz wireless link) */
    st->link_model = 0;
    st->link_pt_dbm = 20.0;
    st->link_gt_dbi = 6.0;
    st->link_gr_dbi = 6.0;
    st->link_freq_mhz = 2400.0;
    st->link_dist_km = 2.5;
    st->link_path_exp = 2.8;
    st->link_misc_db = 3.0;
    st->link_nf_db = 5.0;
    st->link_bw_mhz = 2.0;
    st->link_rb_mbps = 1.0;
    st->link_req_ebn0_db = 10.0;

    /* Tab 3: Quantization & PCM + Line Codes defaults (T1 24-ch telephony example) */
    st->pcm_submode = 0;
    st->pcm_bits = 4;
    st->pcm_vmax_v = 2.0;
    st->pcm_am_v = 1.8;
    st->pcm_sig_type = 0;
    st->pcm_use_mulaw = false;
    st->pcm_mu = 255.0;
    st->pcm_fs_khz = 8.0;
    st->pcm_tdm_ch = 24;
    st->line_kind = LINE_MANCHESTER;
    snprintf(st->line_bits_str, sizeof(st->line_bits_str), "10110010");
    st->line_amp_v = 1.0;
    st->line_rb_kbps = 100.0;

    /* Tab 4: BER & Matched Filter defaults */
    st->ber_submode = 0;
    st->ber_mod = BER_MOD_BPSK;
    st->ber_dir = 0;
    st->ber_ebn0_db = 9.6;
    st->ber_log10_target = -5.0;
    st->mf_shape = PULSE_HALF_SINE;
    st->mf_amp_v = 2.0;
    st->mf_dur_ms = 1.0;
    st->mf_n0_uw_hz = 400.0;

    /* Tab 5: Shannon Capacity defaults */
    st->shan_mode = SHANNON_SOLVE_C;
    st->shan_bw_mhz = 20.0;
    st->shan_snr_db = 15.0;
    st->shan_cap_mbps = 100.0;
    st->shan_rb_mbps = 64.0;
}

static void draw_workbench_tab(RataCalcState *st, Rectangle area, RataWorkspaceCtx *ctx) {
    const RataTheme *t = ctx->theme;
    float ctrl_w = (area.width < 900.0f) ? 250.0f : 276.0f;
    Rectangle left = {area.x, area.y, ctrl_w, area.height};
    float rem_w = area.width - ctrl_w - 8.0f;
    float sheet_w = rem_w * 0.47f;
    Rectangle mid = {left.x + ctrl_w + 8.0f, area.y, sheet_w, area.height - 30.0f};
    Rectangle right = {mid.x + sheet_w + 8.0f, area.y, rem_w - sheet_w - 8.0f, area.height - 30.0f};
    Rectangle banner = {mid.x, area.y + area.height - 24.0f, rem_w, 24.0f};

    ui_draw_panel(left, t);
    ui_draw_section_title((Rectangle){left.x, left.y, left.width, 28.0f},
                          "EE Workbench & RF Noise", t);

    float x = left.x + 10.0f;
    float w = left.width - 20.0f;
    float y = left.y + 34.0f;

    (void)ui_text_field((Rectangle){x, y, w, 40.0f},
                        "EE Scratchpad (';' statements, c/k_B/q_e/T0):",
                        st->scratch_src, (int)sizeof(st->scratch_src), 2101, ctx->focus, t);
    y += 45.0f;

    float pbw = (w - 8.0f) / 3.0f;
    if (ui_button((Rectangle){x, y, pbw, 22.0f}, "RLC Tank", false, t)) {
        snprintf(st->scratch_src, sizeof(st->scratch_src),
                 "R = 50; L = 100e-9; c = 25e-12; f0 = 1/(2*pi*sqrt(L*c)); Q = (1/R)*sqrt(L/c)");
    }
    if (ui_button((Rectangle){x + pbw + 4.0f, y, pbw, 22.0f}, "Thermal Vt", false, t)) {
        snprintf(st->scratch_src, sizeof(st->scratch_src),
                 "T = 300; Vt = k_B * T / q_e; Id = 1e-12 * (exp(0.7 / Vt) - 1)");
    }
    if (ui_button((Rectangle){x + 2.0f * (pbw + 4.0f), y, pbw, 22.0f}, "Quarter-Wave", false, t)) {
        snprintf(st->scratch_src, sizeof(st->scratch_src),
                 "f = 2.4e9; lam = c / f; L_q = lam / 4; Z_in = 75^2 / 50");
    }
    y += 28.0f;

    DrawLine((int)x, (int)y, (int)(x + w), (int)y, t->border);
    y += 6.0f;
    ui_draw_text(t, "RF Signal Input Unit:", x, y, 12.0f, t->text_secondary);
    y += 15.0f;

    static const char *unit_labels[5] = {"dBm", "dBW", "W", "Vrms", "Vpk"};
    int prev_unit = st->rf_unit;
    if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, unit_labels, 5, &st->rf_unit, t)) {
        if (st->rf_unit != prev_unit) {
            if (st->rf_unit == RF_UNIT_DBM)   { st->rf_sig_val = -75.0; }
            if (st->rf_unit == RF_UNIT_DBW)   { st->rf_sig_val = -105.0; }
            if (st->rf_unit == RF_UNIT_WATTS) { st->rf_sig_val = 0.001; }
            if (st->rf_unit == RF_UNIT_VRMS)  { st->rf_sig_val = 0.2236; }
            if (st->rf_unit == RF_UNIT_VPK)   { st->rf_sig_val = 0.3162; }
            ui_plot_view_reset(&st->view_rf_noise);
        }
    }
    y += 30.0f;

    double s_min = -130.0, s_max = 30.0;
    const char *s_unit = "dBm";
    if (st->rf_unit == RF_UNIT_DBW)   { s_min = -160.0; s_max = 0.0;   s_unit = "dBW"; }
    if (st->rf_unit == RF_UNIT_WATTS) { s_min = 1e-6;   s_max = 2.0;   s_unit = "W"; }
    if (st->rf_unit == RF_UNIT_VRMS)  { s_min = 1e-4;   s_max = 5.0;   s_unit = "V"; }
    if (st->rf_unit == RF_UNIT_VPK)   { s_min = 1e-4;   s_max = 7.0;   s_unit = "V"; }

    if (ui_slider_row((Rectangle){x, y, w, 32.0f}, "Signal Level", s_unit,
                      &st->rf_sig_val, s_min, s_max, t)) {
        ui_plot_view_reset(&st->view_rf_noise);
    }
    y += 35.0f;
    if (ui_slider_row((Rectangle){x, y, w, 32.0f}, "Impedance R", "Ohm",
                      &st->rf_r_ohm, 10.0, 600.0, t)) {
        ui_plot_view_reset(&st->view_rf_noise);
    }
    y += 35.0f;
    if (ui_slider_row((Rectangle){x, y, w, 32.0f}, "Source Temp T", "K",
                      &st->rf_temp_k, 4.0, 1000.0, t)) {
        ui_plot_view_reset(&st->view_rf_noise);
    }
    y += 35.0f;
    if (ui_slider_row((Rectangle){x, y, w, 32.0f}, "Noise Figure NF", "dB",
                      &st->rf_nf_db, 0.0, 20.0, t)) {
        ui_plot_view_reset(&st->view_rf_noise);
    }
    y += 35.0f;
    if (ui_slider_row((Rectangle){x, y, w, 32.0f}, "Bandwidth B", "MHz",
                      &st->rf_bw_mhz, 0.05, 100.0, t)) {
        ui_plot_view_reset(&st->view_rf_noise);
    }
    y += 35.0f;
    if (ui_slider_row((Rectangle){x, y, w, 32.0f}, "Bit Rate Rb", "Mb/s",
                      &st->rf_rb_mbps, 0.05, 100.0, t)) {
        ui_plot_view_reset(&st->view_rf_noise);
    }

    size_t mark = rata_arena_mark(ctx->frame_arena);
    RataRfNoiseInput rfin = {
        (RataRfPowerUnit)st->rf_unit,
        st->rf_sig_val,
        st->rf_r_ohm,
        st->rf_temp_k,
        st->rf_bw_mhz * 1.0e6,
        st->rf_nf_db,
        st->rf_rb_mbps * 1.0e6
    };
    RataRfNoiseResult rfout;
    RataCalcSheet sheet;
    if (calc_solve_rf_noise(&rfin, &rfout, &sheet) == RATA_OK) {
        ui_ratacalc_draw_sheet(mid, &sheet, t, ctx->frame_arena);
    }

    /* Right column: Top Scratchpad Notebook readout + Bottom Noise Floor vs BW plot */
    float nb_h = 190.0f;
    if (right.height < 420.0f) {
        nb_h = 150.0f;
    }
    Rectangle nb_card = {right.x, right.y, right.width, nb_h};
    ui_draw_panel(nb_card, t);
    ui_draw_section_title((Rectangle){nb_card.x, nb_card.y, nb_card.width, 26.0f},
                          "Scratchpad Results & 2019 SI Constants", t);

    RataCalcNotebook nb;
    RataStatus nb_st = calc_eval_notebook_cstr(st->scratch_src, &nb, ctx->frame_arena);
    ui_begin_scissor(t, nb_card.x + 2.0f, nb_card.y + 27.0f,
                     nb_card.width - 4.0f, nb_card.height - 29.0f);
    float ny = nb_card.y + 32.0f;
    if (nb_st == RATA_OK) {
        for (size_t i = 0u; i < nb.result_count && ny < nb_card.y + nb_card.height - 34.0f; ++i) {
            char line[192];
            snprintf(line, sizeof(line), "%s = %s   (%s)",
                     nb.results[i].lhs, nb.results[i].formatted, nb.results[i].expr_text);
            ui_ratacalc_draw_elided(t, line, nb_card.x + 8.0f, ny,
                                    nb_card.width - 16.0f, 12.0f, t->text_primary);
            ny += 16.5f;
        }
    } else {
        char emsg[192];
        snprintf(emsg, sizeof(emsg), "Scratchpad error (line %zu): %s", nb.err_line, nb.err_msg);
        ui_ratacalc_draw_elided(t, emsg, nb_card.x + 8.0f, ny,
                                nb_card.width - 16.0f, 12.0f, t->danger);
    }
    ui_ratacalc_draw_elided(t,
                            "SI: c=2.9979e8 m/s  k_B=1.3806e-23 J/K  q_e=1.6022e-19 C  T0=290 K",
                            nb_card.x + 8.0f, nb_card.y + nb_card.height - 19.0f,
                            nb_card.width - 16.0f, 11.0f, t->text_muted);
    EndScissorMode();

    /* Plot: Noise Floor Pn(B) vs Signal Power across Bandwidth */
    const size_t N = 160u;
    double *bw_x = (double *)rata_arena_alloc(ctx->frame_arena, N * sizeof(double), 8u);
    double *pn_y = (double *)rata_arena_alloc(ctx->frame_arena, N * sizeof(double), 8u);
    double *ps_y = (double *)rata_arena_alloc(ctx->frame_arena, N * sizeof(double), 8u);
    if (bw_x != NULL && pn_y != NULL && ps_y != NULL) {
        double b_max = (st->rf_bw_mhz > 5.0) ? (st->rf_bw_mhz * 2.0) : 10.0;
        for (size_t i = 0u; i < N; ++i) {
            double bm = 0.05 + (b_max - 0.05) * (double)i / (double)(N - 1u);
            bw_x[i] = bm;
            pn_y[i] = rfout.n0_sys_dbm_hz + 10.0 * log10(bm * 1.0e6);
            ps_y[i] = rfout.p_dbm;
        }
        Rectangle plot_r = {right.x, nb_card.y + nb_h + 8.0f,
                            right.width, right.height - nb_h - 8.0f};
        PlotConfig pcfg = {
            "Signal vs Thermal Noise Floor Pn(B)",
            "Bandwidth B (MHz)",
            "dBm",
            true, true, false, false
        };
        PlotTrace tr[2] = {
            {bw_x, ps_y, N, "Signal P", t->traces[0], PLOT_LINE, 2.0f},
            {bw_x, pn_y, N, "Noise Pn(B)", t->traces[1], PLOT_LINE, 2.0f}
        };
        PlotMarker mk = {PLOT_MARKER_VLINE, st->rf_bw_mhz, 0.0, "Active B", t->accent};
        ui_plot_draw(plot_r, &pcfg, &st->view_rf_noise, tr, 2u, &mk, 1u, t);
    }

    ui_draw_banner(banner,
                   "Assumptions: matched resistive load R; IEEE reference T0 = 290 K (Te = T0*(F - 1)); exact 2019 SI k_B, q_e, c.",
                   BANNER_INFO, t);
    rata_arena_restore(ctx->frame_arena, mark);
}

static void draw_analog_mod_tab(RataCalcState *st, Rectangle area, RataWorkspaceCtx *ctx) {
    const RataTheme *t = ctx->theme;
    float ctrl_w = (area.width < 900.0f) ? 250.0f : 276.0f;
    Rectangle left = {area.x, area.y, ctrl_w, area.height};
    float rem_w = area.width - ctrl_w - 8.0f;
    float sheet_w = rem_w * 0.46f;
    Rectangle mid = {left.x + ctrl_w + 8.0f, area.y, sheet_w, area.height - 30.0f};
    Rectangle right = {mid.x + sheet_w + 8.0f, area.y, rem_w - sheet_w - 8.0f, area.height - 30.0f};
    Rectangle banner = {mid.x, area.y + area.height - 24.0f, rem_w, 24.0f};

    ui_draw_panel(left, t);
    ui_draw_section_title((Rectangle){left.x, left.y, left.width, 28.0f},
                          "AM / DSB / SSB / FM / PM", t);

    float x = left.x + 10.0f;
    float w = left.width - 20.0f;
    float y = left.y + 34.0f;

    static const char *row1[3] = {"AM DSB-LC", "DSB-SC", "SSB-USB"};
    static const char *row2[2] = {"FM", "PM"};
    int sel1 = (st->amod_kind < 3) ? st->amod_kind : -1;
    if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, row1, 3, &sel1, t)) {
        st->amod_kind = sel1;
        ui_plot_view_reset(&st->view_amod_wave);
        ui_plot_view_reset(&st->view_amod_spec);
    }
    y += 28.0f;
    int sel2 = (st->amod_kind >= 3) ? (st->amod_kind - 3) : -1;
    if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, row2, 2, &sel2, t)) {
        st->amod_kind = sel2 + 3;
        ui_plot_view_reset(&st->view_amod_wave);
        ui_plot_view_reset(&st->view_amod_spec);
    }
    y += 32.0f;

    if (ui_slider_row((Rectangle){x, y, w, 33.0f}, "Carrier Ac", "V",
                      &st->amod_ac_v, 0.5, 25.0, t)) {
        ui_plot_view_reset(&st->view_amod_wave);
        ui_plot_view_reset(&st->view_amod_spec);
    }
    y += 37.0f;
    if (ui_slider_row((Rectangle){x, y, w, 33.0f}, "Carrier fc", "kHz",
                      &st->amod_fc_khz, 20.0, 500.0, t)) {
        ui_plot_view_reset(&st->view_amod_wave);
        ui_plot_view_reset(&st->view_amod_spec);
    }
    y += 37.0f;
    if (ui_slider_row((Rectangle){x, y, w, 33.0f}, "Message Am", "V",
                      &st->amod_am_v, 0.0, 25.0, t)) {
        ui_plot_view_reset(&st->view_amod_wave);
        ui_plot_view_reset(&st->view_amod_spec);
    }
    y += 37.0f;
    if (ui_slider_row((Rectangle){x, y, w, 33.0f}, "Message fm", "kHz",
                      &st->amod_fm_khz, 1.0, 50.0, t)) {
        ui_plot_view_reset(&st->view_amod_wave);
        ui_plot_view_reset(&st->view_amod_spec);
    }
    y += 37.0f;

    if (st->amod_kind == ANALOG_MOD_FM) {
        if (ui_slider_row((Rectangle){x, y, w, 33.0f}, "Sensitivity kf", "kHz/V",
                          &st->amod_kf_khz_v, 0.5, 25.0, t)) {
            ui_plot_view_reset(&st->view_amod_wave);
            ui_plot_view_reset(&st->view_amod_spec);
        }
        y += 37.0f;
    } else if (st->amod_kind == ANALOG_MOD_PM) {
        if (ui_slider_row((Rectangle){x, y, w, 33.0f}, "Sensitivity kp", "rad/V",
                          &st->amod_kp_rad_v, 0.05, 3.0, t)) {
            ui_plot_view_reset(&st->view_amod_wave);
            ui_plot_view_reset(&st->view_amod_spec);
        }
        y += 37.0f;
    }

    if (ui_slider_row((Rectangle){x, y, w, 33.0f}, "Load R", "Ohm",
                      &st->amod_r_ohm, 10.0, 600.0, t)) {
        ui_plot_view_reset(&st->view_amod_spec);
    }
    y += 40.0f;

    /* Quick textbook presets */
    float bw = (w - 4.0f) * 0.5f;
    if (ui_button((Rectangle){x, y, bw, 24.0f}, "AM Overmod", false, t)) {
        st->amod_kind = ANALOG_MOD_AM_DSBLC;
        st->amod_ac_v = 8.0; st->amod_am_v = 12.0;
        st->amod_fc_khz = 100.0; st->amod_fm_khz = 10.0;
        ui_plot_view_reset(&st->view_amod_wave);
        ui_plot_view_reset(&st->view_amod_spec);
    }
    if (ui_button((Rectangle){x + bw + 4.0f, y, bw, 24.0f}, "FM Broadcast", false, t)) {
        st->amod_kind = ANALOG_MOD_FM;
        st->amod_ac_v = 10.0; st->amod_am_v = 5.0;
        st->amod_fc_khz = 200.0; st->amod_fm_khz = 15.0;
        st->amod_kf_khz_v = 15.0; /* df = 75 kHz, beta = 5, Carson = 180 kHz */
        ui_plot_view_reset(&st->view_amod_wave);
        ui_plot_view_reset(&st->view_amod_spec);
    }

    size_t mark = rata_arena_mark(ctx->frame_arena);
    RataAnalogModInput amin = {
        (RataAnalogModKind)st->amod_kind,
        st->amod_ac_v,
        st->amod_fc_khz * 1.0e3,
        st->amod_am_v,
        st->amod_fm_khz * 1.0e3,
        st->amod_kf_khz_v * 1.0e3,
        st->amod_kp_rad_v,
        st->amod_r_ohm
    };
    RataAnalogModResult amout;
    RataCalcSheet sheet;
    if (comms_solve_analog_mod(&amin, &amout, &sheet) == RATA_OK) {
        ui_ratacalc_draw_sheet(mid, &sheet, t, ctx->frame_arena);

        const size_t NW = 420u;
        double *tw = (double *)rata_arena_alloc(ctx->frame_arena, NW * sizeof(double), 8u);
        double *sw = (double *)rata_arena_alloc(ctx->frame_arena, NW * sizeof(double), 8u);
        double *ep = (double *)rata_arena_alloc(ctx->frame_arena, NW * sizeof(double), 8u);
        double *en = (double *)rata_arena_alloc(ctx->frame_arena, NW * sizeof(double), 8u);
        double dur_s = 2.0 / amin.fm_hz;
        if (tw != NULL && sw != NULL && ep != NULL && en != NULL &&
            comms_analog_waveform(&amin, dur_s, NW, tw, sw, ep, en) == RATA_OK) {
            for (size_t i = 0u; i < NW; ++i) {
                tw[i] *= 1000.0; /* ms */
            }
            float top_h = (right.height - 8.0f) * 0.50f;
            PlotConfig wcfg = {
                "Modulated Waveform s(t)",
                "Time t (ms)",
                "V",
                true, true, true, false
            };
            PlotTrace wtr[3] = {
                {tw, sw, NW, "s(t)", t->traces[0], PLOT_LINE, 1.8f},
                {tw, ep, NW, "+env", t->traces[2], PLOT_LINE, 1.2f},
                {tw, en, NW, "-env", t->traces[2], PLOT_LINE, 1.2f}
            };
            size_t n_wtr = (st->amod_kind == ANALOG_MOD_AM_DSBLC ||
                            st->amod_kind == ANALOG_MOD_DSB_SC) ? 3u : 1u;
            ui_plot_draw((Rectangle){right.x, right.y, right.width, top_h},
                         &wcfg, &st->view_amod_wave, wtr, n_wtr, NULL, 0u, t);

            double f_lines[64];
            double a_lines[64];
            size_t n_lines = 0u;
            if (comms_analog_spectrum(&amin, f_lines, a_lines, 64u, &n_lines) == RATA_OK) {
                for (size_t i = 0u; i < n_lines; ++i) {
                    f_lines[i] *= 1.0e-3; /* kHz */
                }
                PlotConfig scfg = {
                    "One-Sided Amplitude Spectrum",
                    "Frequency f (kHz)",
                    "|S| V",
                    true, true, true, false
                };
                PlotTrace str = {f_lines, a_lines, n_lines, "|S(f)|", t->traces[1], PLOT_STEM, 2.2f};
                double half_bw_khz = 0.5 * amout.bw_carson_hz * 1.0e-3;
                PlotMarker smk[2] = {
                    {PLOT_MARKER_VLINE, st->amod_fc_khz - half_bw_khz, 0.0, "", t->accent},
                    {PLOT_MARKER_VLINE, st->amod_fc_khz + half_bw_khz, 0.0, "Carson BW", t->accent}
                };
                size_t n_mk = (st->amod_kind == ANALOG_MOD_SSB_USB) ? 0u : 2u;
                ui_plot_draw((Rectangle){right.x, right.y + top_h + 8.0f,
                                         right.width, right.height - top_h - 8.0f},
                             &scfg, &st->view_amod_spec, &str, 1u, smk, n_mk, t);
            }
        }

        if (amout.overmodulated) {
            ui_draw_banner(banner,
                           "WARNING: AM DSB-LC Overmodulation (mu > 1) — envelope phase reversal distorts diode envelope detection.",
                           BANNER_WARN, t);
        } else {
            ui_draw_banner(banner,
                           "Assumptions: single-tone sinusoidal message; SSB-USB = 0.5*Ac*Am*cos(2*pi*(fc+fm)*t); Bessel Jn via midpoint quadrature.",
                           BANNER_INFO, t);
        }
    }
    rata_arena_restore(ctx->frame_arena, mark);
}

static void draw_link_budget_tab(RataCalcState *st, Rectangle area, RataWorkspaceCtx *ctx) {
    const RataTheme *t = ctx->theme;
    float ctrl_w = (area.width < 900.0f) ? 250.0f : 276.0f;
    Rectangle left = {area.x, area.y, ctrl_w, area.height};
    float rem_w = area.width - ctrl_w - 8.0f;
    float sheet_w = rem_w * 0.47f;
    Rectangle mid = {left.x + ctrl_w + 8.0f, area.y, sheet_w, area.height - 30.0f};
    Rectangle right = {mid.x + sheet_w + 8.0f, area.y, rem_w - sheet_w - 8.0f, area.height - 30.0f};
    Rectangle banner = {mid.x, area.y + area.height - 24.0f, rem_w, 24.0f};

    ui_draw_panel(left, t);
    ui_draw_section_title((Rectangle){left.x, left.y, left.width, 28.0f},
                          "RF Link Budget", t);

    float x = left.x + 10.0f;
    float w = left.width - 20.0f;
    float y = left.y + 34.0f;

    static const char *mdl_labels[2] = {"Friis (n = 2)", "Log-Dist (n)"};
    if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, mdl_labels, 2, &st->link_model, t)) {
        ui_plot_view_reset(&st->view_link_range);
        ui_plot_view_reset(&st->view_link_cascade);
    }
    y += 29.0f;

    if (ui_slider_row((Rectangle){x, y, w, 30.0f}, "Tx Power Pt", "dBm",
                      &st->link_pt_dbm, -10.0, 50.0, t)) {
        ui_plot_view_reset(&st->view_link_range);
        ui_plot_view_reset(&st->view_link_cascade);
    }
    y += 32.0f;
    if (ui_slider_row((Rectangle){x, y, w, 30.0f}, "Tx Gain Gt", "dBi",
                      &st->link_gt_dbi, 0.0, 40.0, t)) {
        ui_plot_view_reset(&st->view_link_range);
        ui_plot_view_reset(&st->view_link_cascade);
    }
    y += 32.0f;
    if (ui_slider_row((Rectangle){x, y, w, 30.0f}, "Rx Gain Gr", "dBi",
                      &st->link_gr_dbi, 0.0, 40.0, t)) {
        ui_plot_view_reset(&st->view_link_range);
        ui_plot_view_reset(&st->view_link_cascade);
    }
    y += 32.0f;
    if (ui_slider_row((Rectangle){x, y, w, 30.0f}, "Frequency f", "MHz",
                      &st->link_freq_mhz, 100.0, 15000.0, t)) {
        ui_plot_view_reset(&st->view_link_range);
        ui_plot_view_reset(&st->view_link_cascade);
    }
    y += 32.0f;
    if (ui_slider_row((Rectangle){x, y, w, 30.0f}, "Distance d", "km",
                      &st->link_dist_km, 0.05, 500.0, t)) {
        ui_plot_view_reset(&st->view_link_range);
        ui_plot_view_reset(&st->view_link_cascade);
    }
    y += 32.0f;
    if (st->link_model == 1) {
        if (ui_slider_row((Rectangle){x, y, w, 30.0f}, "Path Exp n", "",
                          &st->link_path_exp, 1.8, 4.5, t)) {
            ui_plot_view_reset(&st->view_link_range);
            ui_plot_view_reset(&st->view_link_cascade);
        }
        y += 32.0f;
    }
    if (ui_slider_row((Rectangle){x, y, w, 30.0f}, "Misc Loss", "dB",
                      &st->link_misc_db, 0.0, 20.0, t)) {
        ui_plot_view_reset(&st->view_link_range);
        ui_plot_view_reset(&st->view_link_cascade);
    }
    y += 32.0f;
    if (ui_slider_row((Rectangle){x, y, w, 30.0f}, "Rx NF", "dB",
                      &st->link_nf_db, 0.5, 15.0, t)) {
        ui_plot_view_reset(&st->view_link_range);
        ui_plot_view_reset(&st->view_link_cascade);
    }
    y += 32.0f;
    if (ui_slider_row((Rectangle){x, y, w, 30.0f}, "Bit Rate Rb", "Mb/s",
                      &st->link_rb_mbps, 0.05, 50.0, t)) {
        ui_plot_view_reset(&st->view_link_range);
        ui_plot_view_reset(&st->view_link_cascade);
    }
    y += 32.0f;
    if (ui_slider_row((Rectangle){x, y, w, 30.0f}, "Req Eb/N0", "dB",
                      &st->link_req_ebn0_db, 0.0, 20.0, t)) {
        ui_plot_view_reset(&st->view_link_range);
        ui_plot_view_reset(&st->view_link_cascade);
    }
    y += 34.0f;

    float pbw = (w - 4.0f) * 0.5f;
    if (ui_button((Rectangle){x, y, pbw, 22.0f}, "2.4 GHz WLAN", false, t)) {
        st->link_model = 0; st->link_pt_dbm = 20.0;
        st->link_gt_dbi = 6.0; st->link_gr_dbi = 6.0;
        st->link_freq_mhz = 2400.0; st->link_dist_km = 2.5;
        st->link_rb_mbps = 1.0; st->link_bw_mhz = 2.0;
        ui_plot_view_reset(&st->view_link_range);
        ui_plot_view_reset(&st->view_link_cascade);
    }
    if (ui_button((Rectangle){x + pbw + 4.0f, y, pbw, 22.0f}, "12 GHz Downlink", false, t)) {
        st->link_model = 0; st->link_pt_dbm = 40.0;
        st->link_gt_dbi = 32.0; st->link_gr_dbi = 36.0;
        st->link_freq_mhz = 12000.0; st->link_dist_km = 450.0;
        st->link_rb_mbps = 10.0; st->link_bw_mhz = 20.0;
        ui_plot_view_reset(&st->view_link_range);
        ui_plot_view_reset(&st->view_link_cascade);
    }

    size_t mark = rata_arena_mark(ctx->frame_arena);
    RataLinkBudgetInput lbin = {
        st->link_pt_dbm,
        st->link_gt_dbi,
        st->link_gr_dbi,
        st->link_freq_mhz * 1.0e6,
        st->link_dist_km * 1000.0,
        (st->link_model == 1),
        st->link_path_exp,
        st->link_misc_db,
        290.0,
        st->link_nf_db,
        st->link_bw_mhz * 1.0e6,
        st->link_rb_mbps * 1.0e6,
        st->link_req_ebn0_db
    };
    RataLinkBudgetResult lbout;
    RataCalcSheet sheet;
    if (comms_solve_link_budget(&lbin, &lbout, &sheet) == RATA_OK) {
        ui_ratacalc_draw_sheet(mid, &sheet, t, ctx->frame_arena);

        const size_t NR = 160u;
        double *dkm = (double *)rata_arena_alloc(ctx->frame_arena, NR * sizeof(double), 8u);
        double *prd = (double *)rata_arena_alloc(ctx->frame_arena, NR * sizeof(double), 8u);
        double *pmin = (double *)rata_arena_alloc(ctx->frame_arena, NR * sizeof(double), 8u);
        if (dkm != NULL && prd != NULL && pmin != NULL) {
            double span_km = st->link_dist_km * 3.0;
            if (isfinite(lbout.d_max_m) && lbout.d_max_m * 1.0e-3 < st->link_dist_km * 6.0 &&
                lbout.d_max_m * 1.0e-3 > span_km) {
                span_km = lbout.d_max_m * 1.0e-3 * 1.25;
            }
            if (span_km < 0.2) {
                span_km = 0.2;
            }
            double d0_km = span_km * 0.02;
            for (size_t i = 0u; i < NR; ++i) {
                double d_k = d0_km + (span_km - d0_km) * (double)i / (double)(NR - 1u);
                dkm[i] = d_k;
                double pl = lbout.fspl_1m_db + 10.0 * lbout.eff_path_exp * log10(d_k * 1000.0);
                prd[i] = lbout.eirp_dbm + st->link_gr_dbi - pl - st->link_misc_db;
                pmin[i] = lbout.pr_min_dbm;
            }
            float top_h = (right.height - 8.0f) * 0.54f;
            PlotConfig rcfg = {
                "Received Power Pr(d) vs Sensitivity",
                "Distance d (km)",
                "dBm",
                true, true, false, false
            };
            PlotTrace rtr[2] = {
                {dkm, prd, NR, "Pr(d)", t->traces[0], PLOT_LINE, 2.0f},
                {dkm, pmin, NR, "Pr_min", t->traces[3], PLOT_LINE, 1.5f}
            };
            PlotMarker rmk = {PLOT_MARKER_VLINE, st->link_dist_km, 0.0, "d", t->accent};
            ui_plot_draw((Rectangle){right.x, right.y, right.width, top_h},
                         &rcfg, &st->view_link_range, rtr, 2u, &rmk, 1u, t);

            /* Link power cascade diagram (0:Pt, 1:EIRP, 2:After PL, 3:Pr, 4:Pr_min, 5:Noise) */
            double cx[6] = {0.0, 1.0, 2.0, 3.0, 4.0, 5.0};
            double cy[6] = {
                st->link_pt_dbm,
                lbout.eirp_dbm,
                lbout.eirp_dbm - lbout.path_loss_db,
                lbout.pr_dbm,
                lbout.pr_min_dbm,
                lbout.noise_floor_dbm
            };
            PlotConfig ccfg = {
                "Link Power Cascade (0:Pt .. 5:Pn)",
                "Stage Index (0..5)",
                "dBm",
                true, false, false, false
            };
            PlotTrace ctr = {cx, cy, 6u, "Level", t->traces[2], PLOT_LINE, 2.2f};
            ui_plot_draw((Rectangle){right.x, right.y + top_h + 8.0f,
                                     right.width, right.height - top_h - 8.0f},
                         &ccfg, &st->view_link_cascade, &ctr, 1u, NULL, 0u, t);
        }

        char bmsg[192];
        char dm_s[48];
        comms_format_distance(lbout.d_max_m, dm_s, sizeof(dm_s));
        snprintf(bmsg, sizeof(bmsg),
                 "%s (Fade Margin = %+.2f dB, d_max = %s). Isotropic dBi gains; Ta = T0 = 290 K.",
                 lbout.link_closes ? "LINK CLOSES" : "LINK FAILS (Pr < Pr_min)",
                 lbout.fade_margin_db, dm_s);
        ui_draw_banner(banner, bmsg, lbout.link_closes ? BANNER_OK : BANNER_WARN, t);
    }
    rata_arena_restore(ctx->frame_arena, mark);
}

void ui_ratacalc_draw(void *state_ptr, Rectangle viewport, RataWorkspaceCtx *ctx) {
    RataCalcState *st = (RataCalcState *)state_ptr;
    if (st == NULL || ctx == NULL) {
        return;
    }

    static const char *tab_names[RC_TAB_COUNT] = {
        "EE Workbench", "AM / FM / PM", "Link Budget",
        "Quantization & PCM", "BER & Matched Filter", "Shannon Capacity"
    };
    Rectangle tab_bar = {viewport.x, viewport.y, viewport.width, 30.0f};
    if (ui_tab_bar(tab_bar, tab_names, RC_TAB_COUNT, &st->active_tab, ctx->theme)) {
        ctx->focus->active_id = 0;
    }

    Rectangle content = {viewport.x, viewport.y + 38.0f, viewport.width, viewport.height - 38.0f};
    switch (st->active_tab) {
        case RC_TAB_WORKBENCH:   draw_workbench_tab(st, content, ctx); break;
        case RC_TAB_ANALOG_MOD:  draw_analog_mod_tab(st, content, ctx); break;
        case RC_TAB_LINK_BUDGET: draw_link_budget_tab(st, content, ctx); break;
        case RC_TAB_PCM_LINE:    ui_ratacalc_draw_pcm_line_tab(st, content, ctx); break;
        case RC_TAB_BER_MF:      ui_ratacalc_draw_ber_mf_tab(st, content, ctx); break;
        case RC_TAB_SHANNON:     ui_ratacalc_draw_shannon_tab(st, content, ctx); break;
        default: break;
    }
}

RataStatus ui_ratacalc_save(const void *state_ptr, RataProjectDoc *doc) {
    const RataCalcState *st = (const RataCalcState *)state_ptr;
    if (st == NULL || doc == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    char num[64];
    snprintf(num, sizeof(num), "%d", st->active_tab);
    project_doc_set(doc, "ratacalc", "active_tab", num);
    project_doc_set(doc, "ratacalc", "scratch_src", st->scratch_src);

    snprintf(num, sizeof(num), "%d", st->rf_unit);
    project_doc_set(doc, "ratacalc", "rf_unit", num);
    snprintf(num, sizeof(num), "%.10g", st->rf_sig_val);
    project_doc_set(doc, "ratacalc", "rf_sig_val", num);
    snprintf(num, sizeof(num), "%.10g", st->rf_nf_db);
    project_doc_set(doc, "ratacalc", "rf_nf_db", num);

    snprintf(num, sizeof(num), "%d", st->amod_kind);
    project_doc_set(doc, "ratacalc", "amod_kind", num);
    snprintf(num, sizeof(num), "%.10g", st->amod_ac_v);
    project_doc_set(doc, "ratacalc", "amod_ac_v", num);
    snprintf(num, sizeof(num), "%.10g", st->amod_am_v);
    project_doc_set(doc, "ratacalc", "amod_am_v", num);
    snprintf(num, sizeof(num), "%.10g", st->amod_fc_khz);
    project_doc_set(doc, "ratacalc", "amod_fc_khz", num);
    snprintf(num, sizeof(num), "%.10g", st->amod_fm_khz);
    project_doc_set(doc, "ratacalc", "amod_fm_khz", num);

    snprintf(num, sizeof(num), "%d", st->link_model);
    project_doc_set(doc, "ratacalc", "link_model", num);
    snprintf(num, sizeof(num), "%.10g", st->link_pt_dbm);
    project_doc_set(doc, "ratacalc", "link_pt_dbm", num);
    snprintf(num, sizeof(num), "%.10g", st->link_freq_mhz);
    project_doc_set(doc, "ratacalc", "link_freq_mhz", num);
    snprintf(num, sizeof(num), "%.10g", st->link_dist_km);
    project_doc_set(doc, "ratacalc", "link_dist_km", num);

    snprintf(num, sizeof(num), "%d", (int)st->pcm_bits);
    project_doc_set(doc, "ratacalc", "pcm_bits", num);
    snprintf(num, sizeof(num), "%d", st->line_kind);
    project_doc_set(doc, "ratacalc", "line_kind", num);
    project_doc_set(doc, "ratacalc", "line_bits", st->line_bits_str);

    snprintf(num, sizeof(num), "%d", st->ber_mod);
    project_doc_set(doc, "ratacalc", "ber_mod", num);
    snprintf(num, sizeof(num), "%.10g", st->ber_ebn0_db);
    project_doc_set(doc, "ratacalc", "ber_ebn0_db", num);

    snprintf(num, sizeof(num), "%d", st->shan_mode);
    project_doc_set(doc, "ratacalc", "shan_mode", num);
    snprintf(num, sizeof(num), "%.10g", st->shan_bw_mhz);
    project_doc_set(doc, "ratacalc", "shan_bw_mhz", num);
    snprintf(num, sizeof(num), "%.10g", st->shan_snr_db);
    project_doc_set(doc, "ratacalc", "shan_snr_db", num);
    return RATA_OK;
}

RataStatus ui_ratacalc_load(void *state_ptr, const RataProjectDoc *doc) {
    RataCalcState *st = (RataCalcState *)state_ptr;
    if (st == NULL || doc == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    int32_t iv = 0;
    double dv = 0.0;
    if (project_doc_get_i32(doc, "ratacalc", "active_tab", &iv) &&
        iv >= 0 && iv < RC_TAB_COUNT) {
        st->active_tab = iv;
    }
    const char *s = project_doc_get(doc, "ratacalc", "scratch_src");
    if (s != NULL && s[0] != '\0') {
        snprintf(st->scratch_src, sizeof(st->scratch_src), "%s", s);
    }
    if (project_doc_get_i32(doc, "ratacalc", "rf_unit", &iv) && iv >= 0 && iv <= 4) {
        st->rf_unit = iv;
    }
    if (project_doc_get_double(doc, "ratacalc", "rf_sig_val", &dv)) {
        st->rf_sig_val = dv;
    }
    if (project_doc_get_double(doc, "ratacalc", "rf_nf_db", &dv) && dv >= 0.0) {
        st->rf_nf_db = dv;
    }
    if (project_doc_get_i32(doc, "ratacalc", "amod_kind", &iv) && iv >= 0 && iv <= 4) {
        st->amod_kind = iv;
    }
    if (project_doc_get_double(doc, "ratacalc", "amod_ac_v", &dv) && dv > 0.0) {
        st->amod_ac_v = dv;
    }
    if (project_doc_get_double(doc, "ratacalc", "amod_am_v", &dv) && dv >= 0.0) {
        st->amod_am_v = dv;
    }
    if (project_doc_get_double(doc, "ratacalc", "amod_fc_khz", &dv) && dv > 0.0) {
        st->amod_fc_khz = dv;
    }
    if (project_doc_get_double(doc, "ratacalc", "amod_fm_khz", &dv) && dv > 0.0) {
        st->amod_fm_khz = dv;
    }
    if (project_doc_get_i32(doc, "ratacalc", "link_model", &iv) && (iv == 0 || iv == 1)) {
        st->link_model = iv;
    }
    if (project_doc_get_double(doc, "ratacalc", "link_pt_dbm", &dv)) {
        st->link_pt_dbm = dv;
    }
    if (project_doc_get_double(doc, "ratacalc", "link_freq_mhz", &dv) && dv > 0.0) {
        st->link_freq_mhz = dv;
    }
    if (project_doc_get_double(doc, "ratacalc", "link_dist_km", &dv) && dv > 0.0) {
        st->link_dist_km = dv;
    }
    if (project_doc_get_i32(doc, "ratacalc", "pcm_bits", &iv) && iv >= 1 && iv <= 16) {
        st->pcm_bits = iv;
    }
    if (project_doc_get_i32(doc, "ratacalc", "line_kind", &iv) && iv >= 0 && iv <= 4) {
        st->line_kind = iv;
    }
    s = project_doc_get(doc, "ratacalc", "line_bits");
    if (s != NULL && s[0] != '\0') {
        snprintf(st->line_bits_str, sizeof(st->line_bits_str), "%s", s);
    }
    if (project_doc_get_i32(doc, "ratacalc", "ber_mod", &iv) && iv >= 0 && iv <= 6) {
        st->ber_mod = iv;
    }
    if (project_doc_get_double(doc, "ratacalc", "ber_ebn0_db", &dv) && dv >= -30.0 && dv <= 45.0) {
        st->ber_ebn0_db = dv;
    }
    if (project_doc_get_i32(doc, "ratacalc", "shan_mode", &iv) && iv >= 0 && iv <= 2) {
        st->shan_mode = iv;
    }
    if (project_doc_get_double(doc, "ratacalc", "shan_bw_mhz", &dv) && dv > 0.0) {
        st->shan_bw_mhz = dv;
    }
    if (project_doc_get_double(doc, "ratacalc", "shan_snr_db", &dv) && dv >= -50.0 && dv <= 100.0) {
        st->shan_snr_db = dv;
    }

    ui_plot_view_reset(&st->view_rf_noise);
    ui_plot_view_reset(&st->view_amod_wave);
    ui_plot_view_reset(&st->view_amod_spec);
    ui_plot_view_reset(&st->view_link_range);
    ui_plot_view_reset(&st->view_link_cascade);
    ui_plot_view_reset(&st->view_pcm_top);
    ui_plot_view_reset(&st->view_pcm_bot);
    ui_plot_view_reset(&st->view_line_wave);
    ui_plot_view_reset(&st->view_line_psd);
    ui_plot_view_reset(&st->view_ber_curve);
    ui_plot_view_reset(&st->view_mf_pulses);
    ui_plot_view_reset(&st->view_mf_corr);
    ui_plot_view_reset(&st->view_shan_cap);
    ui_plot_view_reset(&st->view_shan_plane);
    return RATA_OK;
}
