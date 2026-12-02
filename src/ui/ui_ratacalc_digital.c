#include "ui/ui_ratacalc_digital.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ui/ui_widgets.h"

static size_t parse_bit_pattern(const char *s, uint8_t *bits_out, size_t cap) {
    size_t n = 0u;
    if (s != NULL) {
        for (size_t i = 0u; s[i] != '\0' && n < cap; ++i) {
            if (s[i] == '0') {
                bits_out[n++] = 0u;
            } else if (s[i] == '1') {
                bits_out[n++] = 1u;
            }
        }
    }
    if (n == 0u && cap >= 8u) {
        static const uint8_t fallback[8] = {1u, 0u, 1u, 1u, 0u, 0u, 1u, 0u};
        memcpy(bits_out, fallback, sizeof(fallback));
        n = 8u;
    }
    return n;
}

void ui_ratacalc_draw_pcm_line_tab(RataCalcState *st, Rectangle area, RataWorkspaceCtx *ctx) {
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
                          "PCM Quantizer & Line Codes", t);

    float x = left.x + 10.0f;
    float w = left.width - 20.0f;
    float y = left.y + 34.0f;

    static const char *sub_labels[2] = {"Quantizer & PCM", "Line Codes & PSD"};
    if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, sub_labels, 2, &st->pcm_submode, t)) {
        ctx->focus->active_id = 0;
    }
    y += 32.0f;

    size_t mark = rata_arena_mark(ctx->frame_arena);

    if (st->pcm_submode == 0) {
        double b_d = (double)st->pcm_bits;
        if (ui_slider_row((Rectangle){x, y, w, 33.0f}, "Resolution b", "bits",
                          &b_d, 1.0, 16.0, t)) {
            st->pcm_bits = (int32_t)floor(b_d + 0.5);
            ui_plot_view_reset(&st->view_pcm_top);
            ui_plot_view_reset(&st->view_pcm_bot);
        }
        y += 37.0f;
        if (ui_slider_row((Rectangle){x, y, w, 33.0f}, "Full-Scale Vmax", "V",
                          &st->pcm_vmax_v, 0.5, 10.0, t)) {
            ui_plot_view_reset(&st->view_pcm_top);
            ui_plot_view_reset(&st->view_pcm_bot);
        }
        y += 37.0f;
        if (ui_slider_row((Rectangle){x, y, w, 33.0f}, "Input Peak Am", "V",
                          &st->pcm_am_v, 0.05, 12.0, t)) {
            ui_plot_view_reset(&st->view_pcm_top);
            ui_plot_view_reset(&st->view_pcm_bot);
        }
        y += 37.0f;

        static const char *sig_labels[2] = {"Sinusoid", "Uniform [-Am,Am]"};
        (void)ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, sig_labels, 2, &st->pcm_sig_type, t);
        y += 30.0f;

        (void)ui_toggle_chip((Rectangle){x, y, w, 25.0f}, "mu-Law Companding (G.711)",
                             &st->pcm_use_mulaw, t);
        y += 31.0f;
        if (st->pcm_use_mulaw) {
            (void)ui_slider_row((Rectangle){x, y, w, 32.0f}, "Law Param mu", "",
                                &st->pcm_mu, 10.0, 500.0, t);
            y += 35.0f;
        }
        (void)ui_slider_row((Rectangle){x, y, w, 33.0f}, "Sample Rate fs", "kHz",
                            &st->pcm_fs_khz, 1.0, 96.0, t);
        y += 37.0f;
        double ch_d = (double)st->pcm_tdm_ch;
        if (ui_slider_row((Rectangle){x, y, w, 33.0f}, "TDM Channels M", "ch",
                          &ch_d, 1.0, 32.0, t)) {
            st->pcm_tdm_ch = (int32_t)floor(ch_d + 0.5);
        }
        y += 39.0f;

        float pbw = (w - 4.0f) * 0.5f;
        if (ui_button((Rectangle){x, y, pbw, 23.0f}, "G.711 T1 (24ch)", false, t)) {
            st->pcm_bits = 8; st->pcm_fs_khz = 8.0; st->pcm_tdm_ch = 24;
            st->pcm_use_mulaw = true; st->pcm_mu = 255.0;
            st->pcm_vmax_v = 2.0; st->pcm_am_v = 0.5;
            ui_plot_view_reset(&st->view_pcm_top);
            ui_plot_view_reset(&st->view_pcm_bot);
        }
        if (ui_button((Rectangle){x + pbw + 4.0f, y, pbw, 23.0f}, "CD Audio 16b", false, t)) {
            st->pcm_bits = 16; st->pcm_fs_khz = 44.1; st->pcm_tdm_ch = 2;
            st->pcm_use_mulaw = false; st->pcm_vmax_v = 2.0; st->pcm_am_v = 2.0;
            ui_plot_view_reset(&st->view_pcm_top);
            ui_plot_view_reset(&st->view_pcm_bot);
        }

        RataPcmInput pin = {
            st->pcm_bits,
            st->pcm_vmax_v,
            st->pcm_am_v,
            (st->pcm_sig_type == 0),
            st->pcm_use_mulaw,
            st->pcm_mu,
            st->pcm_fs_khz * 1.0e3,
            st->pcm_tdm_ch
        };
        RataPcmResult pout;
        RataCalcSheet sheet;
        if (comms_solve_pcm(&pin, &pout, &sheet) == RATA_OK) {
            ui_ratacalc_draw_sheet(mid, &sheet, t, ctx->frame_arena);

            const size_t NP = 320u;
            double *tx = (double *)rata_arena_alloc(ctx->frame_arena, NP * sizeof(double), 8u);
            double *vx = (double *)rata_arena_alloc(ctx->frame_arena, NP * sizeof(double), 8u);
            double *vq = (double *)rata_arena_alloc(ctx->frame_arena, NP * sizeof(double), 8u);
            double *eq = (double *)rata_arena_alloc(ctx->frame_arena, NP * sizeof(double), 8u);
            if (tx != NULL && vx != NULL && vq != NULL && eq != NULL) {
                for (size_t i = 0u; i < NP; ++i) {
                    double phase = (double)i / (double)(NP - 1u);
                    tx[i] = phase;
                    double xi = (st->pcm_sig_type == 0)
                                    ? (st->pcm_am_v * sin(RATA_TWO_PI * phase))
                                    : (st->pcm_am_v * (2.0 * phase - 1.0));
                    vx[i] = xi;
                    (void)comms_quantize_midriser(xi, st->pcm_bits, st->pcm_vmax_v,
                                                  &vq[i], &eq[i]);
                }
                float top_h = (right.height - 8.0f) * 0.56f;
                PlotConfig tcfg = {
                    "Uniform Mid-Riser Quantizer x(t) vs x_q(t)",
                    "Normalized Cycle (t / T0)",
                    "V",
                    true, true, true, false
                };
                PlotTrace ttr[2] = {
                    {tx, vx, NP, "x(t)", t->traces[2], PLOT_LINE, 1.5f},
                    {tx, vq, NP, "x_q(t)", t->traces[0], PLOT_STEP, 2.0f}
                };
                ui_plot_draw((Rectangle){right.x, right.y, right.width, top_h},
                             &tcfg, &st->view_pcm_top, ttr, 2u, NULL, 0u, t);

                PlotConfig bcfg = {
                    "Quantization Error e_q(t) = x(t) - x_q(t)",
                    "Normalized Cycle (t / T0)",
                    "e_q V",
                    true, true, true, false
                };
                PlotTrace btr = {tx, eq, NP, "e_q(t)", t->traces[1], PLOT_LINE, 1.8f};
                double half_d = 0.5 * pout.delta_v;
                PlotMarker bmk[2] = {
                    {PLOT_MARKER_HLINE, 0.0, half_d, "+Delta/2", t->accent},
                    {PLOT_MARKER_HLINE, 0.0, -half_d, "-Delta/2", t->accent}
                };
                ui_plot_draw((Rectangle){right.x, right.y + top_h + 8.0f,
                                         right.width, right.height - top_h - 8.0f},
                             &bcfg, &st->view_pcm_bot, &btr, 1u, bmk, 2u, t);
            }

            if (pout.overloaded) {
                ui_draw_banner(banner,
                               "WARNING: Quantizer Overload (Am > Vmax) — outer levels clip; granular Delta^2/12 formula underestimates distortion.",
                               BANNER_WARN, t);
            } else {
                ui_draw_banner(banner,
                               "Assumptions: mid-riser uniform steps [-Vmax, +Vmax]; e_q uniform in [-Delta/2, +Delta/2]; zero-ISI B_min = Rb/2.",
                               BANNER_INFO, t);
            }
        }
    } else {
        static const char *lc_r1[3] = {"Uni-NRZ", "Pol-NRZ", "Uni-RZ"};
        static const char *lc_r2[2] = {"Bipolar AMI", "Manchester"};
        int s1 = (st->line_kind < 3) ? st->line_kind : -1;
        if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, lc_r1, 3, &s1, t)) {
            st->line_kind = s1;
            ui_plot_view_reset(&st->view_line_wave);
            ui_plot_view_reset(&st->view_line_psd);
        }
        y += 28.0f;
        int s2 = (st->line_kind >= 3) ? (st->line_kind - 3) : -1;
        if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, lc_r2, 2, &s2, t)) {
            st->line_kind = s2 + 3;
            ui_plot_view_reset(&st->view_line_wave);
            ui_plot_view_reset(&st->view_line_psd);
        }
        y += 32.0f;

        if (ui_text_field((Rectangle){x, y, w, 40.0f}, "Bit Sequence (0 / 1):",
                          st->line_bits_str, (int)sizeof(st->line_bits_str),
                          2401, ctx->focus, t)) {
            ui_plot_view_reset(&st->view_line_wave);
        }
        y += 48.0f;

        if (ui_slider_row((Rectangle){x, y, w, 34.0f}, "Pulse Level A", "V",
                          &st->line_amp_v, 0.2, 5.0, t)) {
            ui_plot_view_reset(&st->view_line_wave);
        }
        y += 38.0f;
        if (ui_slider_row((Rectangle){x, y, w, 34.0f}, "Bit Rate Rb", "kb/s",
                          &st->line_rb_kbps, 1.0, 2000.0, t)) {
            ui_plot_view_reset(&st->view_line_wave);
            ui_plot_view_reset(&st->view_line_psd);
        }
        y += 40.0f;

        if (ui_button((Rectangle){x, y, w, 24.0f}, "Use TDM PCM Bit Rate -> Rb", false, t)) {
            double tdm_kbps = (double)st->pcm_tdm_ch * st->pcm_fs_khz * (double)st->pcm_bits;
            if (tdm_kbps >= 1.0 && tdm_kbps <= 10000.0) {
                st->line_rb_kbps = tdm_kbps;
                ui_plot_view_reset(&st->view_line_wave);
                ui_plot_view_reset(&st->view_line_psd);
            }
        }

        RataLineCodeInfo linfo;
        RataCalcSheet sheet;
        double rb_hz = st->line_rb_kbps * 1.0e3;
        if (comms_solve_line_code((RataLineCodeKind)st->line_kind, st->line_amp_v,
                                  rb_hz, &linfo, &sheet) == RATA_OK) {
            ui_ratacalc_draw_sheet(mid, &sheet, t, ctx->frame_arena);

            uint8_t bits[32];
            size_t n_bits = parse_bit_pattern(st->line_bits_str, bits, 32u);
            const size_t spb = 16u;
            size_t wcap = n_bits * spb;
            double *tw = (double *)rata_arena_alloc(ctx->frame_arena, wcap * sizeof(double), 8u);
            double *vw = (double *)rata_arena_alloc(ctx->frame_arena, wcap * sizeof(double), 8u);
            size_t wlen = 0u;
            if (tw != NULL && vw != NULL &&
                comms_line_code_waveform((RataLineCodeKind)st->line_kind, bits, n_bits,
                                         st->line_amp_v, rb_hz, spb,
                                         tw, vw, wcap, &wlen) == RATA_OK) {
                for (size_t i = 0u; i < wlen; ++i) {
                    tw[i] *= rb_hz; /* Normalized bit intervals t / Tb */
                }
                float top_h = (right.height - 8.0f) * 0.50f;
                PlotConfig wcfg = {
                    "Encoded Baseband Waveform v(t)",
                    "Bit Intervals (t / Tb)",
                    "V",
                    true, true, true, false
                };
                PlotTrace wtr = {tw, vw, wlen, "v(t)", t->traces[0], PLOT_STEP, 2.2f};
                ui_plot_draw((Rectangle){right.x, right.y, right.width, top_h},
                             &wcfg, &st->view_line_wave, &wtr, 1u, NULL, 0u, t);

                const size_t NF = 240u;
                double *fk = (double *)rata_arena_alloc(ctx->frame_arena, NF * sizeof(double), 8u);
                double *ps = (double *)rata_arena_alloc(ctx->frame_arena, NF * sizeof(double), 8u);
                if (fk != NULL && ps != NULL) {
                    double f_span = 3.0 * rb_hz;
                    for (size_t i = 0u; i < NF; ++i) {
                        double fh = f_span * (double)i / (double)(NF - 1u);
                        fk[i] = fh * 1.0e-3; /* kHz */
                        ps[i] = comms_line_code_psd((RataLineCodeKind)st->line_kind, fh, rb_hz);
                    }
                    PlotConfig pcfg = {
                        "Normalized Continuous PSD S(f) / (A^2 * Tb)",
                        "Frequency f (kHz)",
                        "PSD",
                        true, true, true, false
                    };
                    PlotTrace ptr = {fk, ps, NF, "S_cont", t->traces[1], PLOT_LINE, 2.0f};
                    PlotMarker pmk = {
                        PLOT_MARKER_VLINE, linfo.first_null_hz * 1.0e-3, 0.0, "f_null", t->accent
                    };
                    ui_plot_draw((Rectangle){right.x, right.y + top_h + 8.0f,
                                             right.width, right.height - top_h - 8.0f},
                                 &pcfg, &st->view_line_psd, &ptr, 1u, &pmk, 1u, t);
                }
            }

            ui_draw_banner(banner,
                           "Assumptions: equiprobable i.i.d. bits; Unipolar NRZ/RZ continuous PSD excludes discrete DC/clock delta impulses.",
                           BANNER_INFO, t);
        }
    }

    rata_arena_restore(ctx->frame_arena, mark);
}

void ui_ratacalc_draw_ber_mf_tab(RataCalcState *st, Rectangle area, RataWorkspaceCtx *ctx) {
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
                          "AWGN BER & Matched Filter", t);

    float x = left.x + 10.0f;
    float w = left.width - 20.0f;
    float y = left.y + 34.0f;

    static const char *sub_labels[2] = {"AWGN BER", "Matched Filter"};
    (void)ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, sub_labels, 2, &st->ber_submode, t);
    y += 32.0f;

    size_t mark = rata_arena_mark(ctx->frame_arena);

    if (st->ber_submode == 0) {
        static const char *dir_labels[2] = {"Eb/N0 -> BER", "BER -> Eb/N0"};
        (void)ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, dir_labels, 2, &st->ber_dir, t);
        y += 31.0f;

        static const char *m_r1[4] = {"BPSK", "QPSK", "C-FSK", "NC-FSK"};
        static const char *m_r2[3] = {"DBPSK", "16-QAM", "64-QAM"};
        int s1 = (st->ber_mod < 4) ? st->ber_mod : -1;
        if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, m_r1, 4, &s1, t)) {
            st->ber_mod = s1;
            ui_plot_view_reset(&st->view_ber_curve);
        }
        y += 28.0f;
        int s2 = (st->ber_mod >= 4) ? (st->ber_mod - 4) : -1;
        if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, m_r2, 3, &s2, t)) {
            st->ber_mod = s2 + 4;
            ui_plot_view_reset(&st->view_ber_curve);
        }
        y += 34.0f;

        if (st->ber_dir == 0) {
            (void)ui_slider_row((Rectangle){x, y, w, 34.0f}, "Input Eb/N0", "dB",
                                &st->ber_ebn0_db, -4.0, 24.0, t);
            y += 40.0f;
        } else {
            (void)ui_slider_row((Rectangle){x, y, w, 34.0f}, "Target log10(Pb)", "",
                                &st->ber_log10_target, -12.0, -1.0, t);
            y += 40.0f;
        }

        float pbw = (w - 8.0f) / 3.0f;
        if (ui_button((Rectangle){x, y, pbw, 24.0f}, "Pb = 1e-3", false, t)) {
            st->ber_dir = 1; st->ber_log10_target = -3.0;
        }
        if (ui_button((Rectangle){x + pbw + 4.0f, y, pbw, 24.0f}, "Pb = 1e-5", false, t)) {
            st->ber_dir = 1; st->ber_log10_target = -5.0;
        }
        if (ui_button((Rectangle){x + 2.0f * (pbw + 4.0f), y, pbw, 24.0f}, "Pb = 1e-6", false, t)) {
            st->ber_dir = 1; st->ber_log10_target = -6.0;
        }

        RataBerInput bin = {
            (RataBerModKind)st->ber_mod,
            (st->ber_dir == 1),
            st->ber_ebn0_db,
            pow(10.0, st->ber_log10_target)
        };
        RataBerResult bout;
        RataCalcSheet sheet;
        if (comms_solve_ber(&bin, &bout, &sheet) == RATA_OK) {
            ui_ratacalc_draw_sheet(mid, &sheet, t, ctx->frame_arena);

            /* Waterfall curves: log10(BER) vs Eb/N0 (dB) across [-2, 22] dB */
            const size_t NB = 160u;
            double *xg = (double *)rata_arena_alloc(ctx->frame_arena, NB * sizeof(double), 8u);
            double *y_act = (double *)rata_arena_alloc(ctx->frame_arena, NB * sizeof(double), 8u);
            double *y_bpsk = (double *)rata_arena_alloc(ctx->frame_arena, NB * sizeof(double), 8u);
            double *y_q16 = (double *)rata_arena_alloc(ctx->frame_arena, NB * sizeof(double), 8u);
            double *y_q64 = (double *)rata_arena_alloc(ctx->frame_arena, NB * sizeof(double), 8u);
            if (xg != NULL && y_act != NULL && y_bpsk != NULL && y_q16 != NULL && y_q64 != NULL) {
                for (size_t i = 0u; i < NB; ++i) {
                    double db = -2.0 + 26.0 * (double)i / (double)(NB - 1u);
                    double lin = pow(10.0, db / 10.0);
                    xg[i] = db;
                    double p_act = comms_ber_eval((RataBerModKind)st->ber_mod, lin);
                    double p_bp = comms_ber_eval(BER_MOD_BPSK, lin);
                    double p_16 = comms_ber_eval(BER_MOD_QAM16, lin);
                    double p_64 = comms_ber_eval(BER_MOD_QAM64, lin);
                    y_act[i]  = (p_act > 1.0e-12) ? log10(p_act) : -12.0;
                    y_bpsk[i] = (p_bp  > 1.0e-12) ? log10(p_bp)  : -12.0;
                    y_q16[i]  = (p_16  > 1.0e-12) ? log10(p_16)  : -12.0;
                    y_q64[i]  = (p_64  > 1.0e-12) ? log10(p_64)  : -12.0;
                }
                PlotConfig bcfg = {
                    "AWGN Waterfall Curves log10(Pb) vs Eb/N0",
                    "Eb/N0 (dB)",
                    "log Pb",
                    true, true, false, false
                };
                PlotTrace btr[4] = {
                    {xg, y_bpsk, NB, "BPSK/QPSK", t->traces[2], PLOT_LINE, 1.4f},
                    {xg, y_q16,  NB, "16-QAM",    t->traces[3], PLOT_LINE, 1.4f},
                    {xg, y_q64,  NB, "64-QAM",    t->traces[4], PLOT_LINE, 1.4f},
                    {xg, y_act,  NB, "Selected",  t->traces[0], PLOT_LINE, 2.4f}
                };
                double op_log_pb = (bout.ber > 1.0e-12) ? log10(bout.ber) : -12.0;
                PlotMarker bmk[2] = {
                    {PLOT_MARKER_VLINE, bout.ebn0_db, 0.0, "Eb/N0", t->accent},
                    {PLOT_MARKER_HLINE, 0.0, op_log_pb, "Pb", t->accent}
                };
                ui_plot_draw(right, &bcfg, &st->view_ber_curve, btr, 4u, bmk, 2u, t);
            }
            ui_draw_banner(banner,
                           "Assumptions: coherent phase sync (except NC-BFSK/DBPSK); Gray nearest-neighbor mapping for 16/64-QAM; Q(x)=0.5*erfc(x/sqrt(2)).",
                           BANNER_INFO, t);
        }
    } else {
        static const char *ps_r1[2] = {"Rect", "Half-Sine"};
        static const char *ps_r2[2] = {"Triangular", "Raised-Cos"};
        int s1 = (st->mf_shape < 2) ? st->mf_shape : -1;
        if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, ps_r1, 2, &s1, t)) {
            st->mf_shape = s1;
            ui_plot_view_reset(&st->view_mf_pulses);
            ui_plot_view_reset(&st->view_mf_corr);
        }
        y += 28.0f;
        int s2 = (st->mf_shape >= 2) ? (st->mf_shape - 2) : -1;
        if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, ps_r2, 2, &s2, t)) {
            st->mf_shape = s2 + 2;
            ui_plot_view_reset(&st->view_mf_pulses);
            ui_plot_view_reset(&st->view_mf_corr);
        }
        y += 34.0f;

        if (ui_slider_row((Rectangle){x, y, w, 34.0f}, "Pulse Peak A", "V",
                          &st->mf_amp_v, 0.2, 10.0, t)) {
            ui_plot_view_reset(&st->view_mf_pulses);
            ui_plot_view_reset(&st->view_mf_corr);
        }
        y += 38.0f;
        if (ui_slider_row((Rectangle){x, y, w, 34.0f}, "Duration T", "ms",
                          &st->mf_dur_ms, 0.1, 20.0, t)) {
            ui_plot_view_reset(&st->view_mf_pulses);
            ui_plot_view_reset(&st->view_mf_corr);
        }
        y += 38.0f;
        (void)ui_slider_row((Rectangle){x, y, w, 34.0f}, "Noise PSD N0", "uW/Hz",
                            &st->mf_n0_uw_hz, 10.0, 5000.0, t);

        RataMatchedFilterInput mfin = {
            (RataPulseShape)st->mf_shape,
            st->mf_amp_v,
            st->mf_dur_ms * 1.0e-3,
            st->mf_n0_uw_hz * 1.0e-6
        };
        RataMatchedFilterResult mfout;
        RataCalcSheet sheet;
        if (comms_solve_matched_filter(&mfin, &mfout, &sheet) == RATA_OK) {
            ui_ratacalc_draw_sheet(mid, &sheet, t, ctx->frame_arena);

            const size_t NM = 201u;
            double *tm = (double *)rata_arena_alloc(ctx->frame_arena, NM * sizeof(double), 8u);
            double *sm = (double *)rata_arena_alloc(ctx->frame_arena, NM * sizeof(double), 8u);
            double *hm = (double *)rata_arena_alloc(ctx->frame_arena, NM * sizeof(double), 8u);
            double *ym = (double *)rata_arena_alloc(ctx->frame_arena, NM * sizeof(double), 8u);
            if (tm != NULL && sm != NULL && hm != NULL && ym != NULL &&
                comms_matched_filter_curves(&mfin, NM, tm, sm, hm, ym) == RATA_OK) {
                for (size_t i = 0u; i < NM; ++i) {
                    tm[i] *= 1000.0; /* ms */
                }
                float top_h = (right.height - 8.0f) * 0.48f;
                PlotConfig pcfg = {
                    "Pulse s(t) & Filter h_opt(t)",
                    "Time t (ms)",
                    "V",
                    true, true, true, false
                };
                PlotTrace ptr[2] = {
                    {tm, sm, NM, "s(t)", t->traces[0], PLOT_LINE, 2.0f},
                    {tm, hm, NM, "h_opt(t)", t->traces[2], PLOT_LINE, 1.5f}
                };
                ui_plot_draw((Rectangle){right.x, right.y, right.width, top_h},
                             &pcfg, &st->view_mf_pulses, ptr, 2u, NULL, 0u, t);

                PlotConfig ccfg = {
                    "Correlator Output y(t) = (s * h_opt)(t)",
                    "Time t (ms)",
                    "y(t)",
                    true, true, true, false
                };
                PlotTrace ctr = {tm, ym, NM, "y(t)", t->traces[1], PLOT_LINE, 2.2f};
                PlotMarker cmk = {PLOT_MARKER_VLINE, st->mf_dur_ms, 0.0, "Sample t=T", t->accent};
                ui_plot_draw((Rectangle){right.x, right.y + top_h + 8.0f,
                                         right.width, right.height - top_h - 8.0f},
                             &ccfg, &st->view_mf_corr, &ctr, 1u, &cmk, 1u, t);
            }

            ui_draw_banner(banner,
                           "Assumptions: causal filter h_opt(t) = s(T - t); two-sided AWGN PSD Sn(f) = N0/2; SNR_max = 2*Es/N0 depends only on Es.",
                           BANNER_INFO, t);
        }
    }

    rata_arena_restore(ctx->frame_arena, mark);
}

void ui_ratacalc_draw_shannon_tab(RataCalcState *st, Rectangle area, RataWorkspaceCtx *ctx) {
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
                          "Shannon-Hartley Capacity", t);

    float x = left.x + 10.0f;
    float w = left.width - 20.0f;
    float y = left.y + 34.0f;

    static const char *mode_labels[3] = {"Solve C", "Solve SNR", "Solve BW"};
    if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, mode_labels, 3, &st->shan_mode, t)) {
        ui_plot_view_reset(&st->view_shan_cap);
        ui_plot_view_reset(&st->view_shan_plane);
    }
    y += 32.0f;

    if (st->shan_mode != SHANNON_SOLVE_BW) {
        if (ui_slider_row((Rectangle){x, y, w, 34.0f}, "Bandwidth B", "MHz",
                          &st->shan_bw_mhz, 0.1, 200.0, t)) {
            ui_plot_view_reset(&st->view_shan_cap);
            ui_plot_view_reset(&st->view_shan_plane);
        }
        y += 38.0f;
    }
    if (st->shan_mode != SHANNON_SOLVE_SNR) {
        if (ui_slider_row((Rectangle){x, y, w, 34.0f}, "Channel SNR", "dB",
                          &st->shan_snr_db, -15.0, 40.0, t)) {
            ui_plot_view_reset(&st->view_shan_cap);
            ui_plot_view_reset(&st->view_shan_plane);
        }
        y += 38.0f;
    }
    if (st->shan_mode != SHANNON_SOLVE_C) {
        if (ui_slider_row((Rectangle){x, y, w, 34.0f}, "Target Cap C", "Mb/s",
                          &st->shan_cap_mbps, 0.5, 500.0, t)) {
            ui_plot_view_reset(&st->view_shan_cap);
            ui_plot_view_reset(&st->view_shan_plane);
        }
        y += 38.0f;
    }

    if (ui_slider_row((Rectangle){x, y, w, 34.0f}, "Operating Rb", "Mb/s",
                      &st->shan_rb_mbps, 0.1, 500.0, t)) {
        ui_plot_view_reset(&st->view_shan_plane);
    }
    y += 42.0f;

    float pbw = (w - 4.0f) * 0.5f;
    if (ui_button((Rectangle){x, y, pbw, 24.0f}, "WLAN 20 MHz", false, t)) {
        st->shan_mode = SHANNON_SOLVE_C;
        st->shan_bw_mhz = 20.0; st->shan_snr_db = 15.0; st->shan_rb_mbps = 64.0;
        ui_plot_view_reset(&st->view_shan_cap);
        ui_plot_view_reset(&st->view_shan_plane);
    }
    if (ui_button((Rectangle){x + pbw + 4.0f, y, pbw, 24.0f}, "Power-Limited", false, t)) {
        st->shan_mode = SHANNON_SOLVE_C;
        st->shan_bw_mhz = 100.0; st->shan_snr_db = -10.0; st->shan_rb_mbps = 10.0;
        ui_plot_view_reset(&st->view_shan_cap);
        ui_plot_view_reset(&st->view_shan_plane);
    }

    size_t mark = rata_arena_mark(ctx->frame_arena);
    RataShannonInput sinp = {
        (RataShannonSolveMode)st->shan_mode,
        st->shan_bw_mhz * 1.0e6,
        st->shan_snr_db,
        st->shan_cap_mbps * 1.0e6,
        st->shan_rb_mbps * 1.0e6
    };
    RataShannonResult sout;
    RataCalcSheet sheet;
    if (comms_solve_shannon(&sinp, &sout, &sheet) == RATA_OK) {
        ui_ratacalc_draw_sheet(mid, &sheet, t, ctx->frame_arena);

        const size_t NS = 160u;
        double *snr_x = (double *)rata_arena_alloc(ctx->frame_arena, NS * sizeof(double), 8u);
        double *cap_y = (double *)rata_arena_alloc(ctx->frame_arena, NS * sizeof(double), 8u);
        double *eb_x  = (double *)rata_arena_alloc(ctx->frame_arena, NS * sizeof(double), 8u);
        double *eta_y = (double *)rata_arena_alloc(ctx->frame_arena, NS * sizeof(double), 8u);

        if (snr_x != NULL && cap_y != NULL && eb_x != NULL && eta_y != NULL) {
            double bw_mhz = sout.bw_hz * 1.0e-6;
            for (size_t i = 0u; i < NS; ++i) {
                double db = -15.0 + 55.0 * (double)i / (double)(NS - 1u);
                snr_x[i] = db;
                cap_y[i] = bw_mhz * (log1p(pow(10.0, db / 10.0)) / RATA_LN2);

                double eta = 0.02 + 12.0 * (double)i / (double)(NS - 1u);
                eta_y[i] = eta;
                eb_x[i] = 10.0 * log10(expm1(eta * RATA_LN2) / eta);
            }

            float top_h = (right.height - 8.0f) * 0.48f;
            PlotConfig ccfg = {
                "Capacity C(SNR) at Active B",
                "SNR (dB)",
                "Mb/s",
                true, true, false, false
            };
            PlotTrace ctr = {snr_x, cap_y, NS, "C (Mb/s)", t->traces[0], PLOT_LINE, 2.0f};
            PlotMarker cmk[2] = {
                {PLOT_MARKER_VLINE, sout.snr_db, 0.0, "SNR", t->accent},
                {PLOT_MARKER_HLINE, 0.0, st->shan_rb_mbps, "Rb",
                 sout.reliable ? t->success : t->danger}
            };
            ui_plot_draw((Rectangle){right.x, right.y, right.width, top_h},
                         &ccfg, &st->view_shan_cap, &ctr, 1u, cmk, 2u, t);

            double op_eb_x[1] = {sout.ebn0_actual_db};
            double op_eta_y[1] = {sout.eta_op_bps_hz};
            PlotConfig ecfg = {
                "eta vs Eb/N0 Plane",
                "Eb/N0 (dB)",
                "b/s/Hz",
                true, true, false, false
            };
            PlotTrace etr[2] = {
                {eb_x, eta_y, NS, "eta_max", t->traces[1], PLOT_LINE, 2.0f},
                {op_eb_x, op_eta_y, 1u, "Op Pt",
                 sout.reliable ? t->success : t->danger, PLOT_SCATTER, 3.0f}
            };
            PlotMarker emk = {
                PLOT_MARKER_VLINE, sout.shannon_limit_db, 0.0, "-1.59 dB", t->accent
            };
            ui_plot_draw((Rectangle){right.x, right.y + top_h + 8.0f,
                                     right.width, right.height - top_h - 8.0f},
                         &ecfg, &st->view_shan_plane, etr, 2u, &emk, 1u, t);
        }

        ui_draw_banner(banner,
                       sout.reliable
                           ? "RELIABLE REGIME (Rb <= C): operating point lies in achievable AWGN region; wideband limit = -1.5917 dB."
                           : "UNRELIABLE REGIME (Rb > C): rate exceeds Shannon capacity; converse theorem forbids arbitrarily small BER.",
                       sout.reliable ? BANNER_OK : BANNER_WARN, t);
    } else {
        ui_draw_banner(banner, "Parameters out of numerical range for Shannon solver.", BANNER_ERROR, t);
    }

    rata_arena_restore(ctx->frame_arena, mark);
}
