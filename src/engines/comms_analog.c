#include "engines/comms_analog.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

double comms_bessel_jn(int n, double beta) {
    if (!isfinite(beta)) {
        return 0.0;
    }
    int an = (n < 0) ? -n : n;
    double ab = fabs(beta);
    if (ab == 0.0) {
        return (an == 0) ? 1.0 : 0.0;
    }

    /* Composite midpoint quadrature of (1/pi) * int_0^pi cos(n*theta - beta*sin(theta)) dtheta.
     * Half-period smooth periodic integrand converges super-exponentially. */
    size_t m = (size_t)(2 * an) + (size_t)ceil(2.5 * ab) + 96u;
    if (m < 128u) {
        m = 128u;
    }
    if (m > 8192u) {
        m = 8192u;
    }
    double dtheta = RATA_PI / (double)m;
    double sum = 0.0;
    for (size_t k = 0u; k < m; ++k) {
        double theta = ((double)k + 0.5) * dtheta;
        sum += cos((double)an * theta - ab * sin(theta));
    }
    double val = sum / (double)m;

    /* Apply parity signs: J_{-n}(x) = (-1)^n J_n(x) and J_n(-x) = (-1)^n J_n(x). */
    int sign_flips = 0;
    if (n < 0 && (an & 1) != 0) {
        sign_flips ^= 1;
    }
    if (beta < 0.0 && (an & 1) != 0) {
        sign_flips ^= 1;
    }
    return (sign_flips != 0) ? -val : val;
}

void comms_format_distance(double meters, char *buf, size_t buf_cap) {
    if (buf == NULL || buf_cap == 0u) {
        return;
    }
    if (!isfinite(meters)) {
        snprintf(buf, buf_cap, "Inf");
        return;
    }
    if (fabs(meters) >= 1000.0) {
        snprintf(buf, buf_cap, "%.4g km", meters / 1000.0);
    } else {
        calc_format_si(meters, "m", buf, buf_cap);
    }
}

RataStatus comms_solve_analog_mod(const RataAnalogModInput *in,
                                  RataAnalogModResult *out,
                                  RataCalcSheet *sheet_out) {
    if (in == NULL || out == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    if (!isfinite(in->ac_v) || !isfinite(in->fc_hz) || !isfinite(in->am_v) ||
        !isfinite(in->fm_hz) || !isfinite(in->r_ohm)) {
        return RATA_ERR_INVALID_ARG;
    }
    if (in->ac_v <= 0.0 || in->fc_hz <= 0.0 || in->am_v < 0.0 ||
        in->fm_hz <= 0.0 || in->r_ohm <= 0.0) {
        return RATA_ERR_RANGE;
    }
    if (in->kind == ANALOG_MOD_FM && (!isfinite(in->kf_hz_per_v) || in->kf_hz_per_v <= 0.0)) {
        return RATA_ERR_RANGE;
    }
    if (in->kind == ANALOG_MOD_PM && (!isfinite(in->kp_rad_per_v) || in->kp_rad_per_v <= 0.0)) {
        return RATA_ERR_RANGE;
    }

    memset(out, 0, sizeof(*out));
    double pc0 = (in->ac_v * in->ac_v) / (2.0 * in->r_ohm);
    out->p_unmod_w = pc0;

    switch (in->kind) {
        case ANALOG_MOD_AM_DSBLC: {
            double mu = in->am_v / in->ac_v;
            out->mod_index = mu;
            out->overmodulated = (mu > 1.0 + 1.0e-12);
            out->delta_f_hz = 0.0;
            out->bw_carson_hz = 2.0 * in->fm_hz;
            out->bw_99_hz = out->bw_carson_hz;
            out->n_99_sidebands = 1;
            out->p_carrier_w = pc0;
            out->p_sideband_w = pc0 * (mu * mu) * 0.5;
            out->p_total_w = out->p_carrier_w + out->p_sideband_w;
            out->efficiency = (out->p_total_w > 0.0) ? (out->p_sideband_w / out->p_total_w) : 0.0;
            break;
        }

        case ANALOG_MOD_DSB_SC: {
            out->mod_index = in->am_v / in->ac_v;
            out->overmodulated = false;
            out->delta_f_hz = 0.0;
            out->bw_carson_hz = 2.0 * in->fm_hz;
            out->bw_99_hz = out->bw_carson_hz;
            out->n_99_sidebands = 1;
            out->p_carrier_w = 0.0;
            out->p_sideband_w = (in->ac_v * in->am_v) * (in->ac_v * in->am_v) / (4.0 * in->r_ohm);
            out->p_total_w = out->p_sideband_w;
            out->efficiency = (out->p_total_w > 0.0) ? 1.0 : 0.0;
            break;
        }

        case ANALOG_MOD_SSB_USB: {
            out->mod_index = in->am_v / in->ac_v;
            out->overmodulated = false;
            out->delta_f_hz = 0.0;
            out->bw_carson_hz = in->fm_hz;
            out->bw_99_hz = out->bw_carson_hz;
            out->n_99_sidebands = 1;
            out->p_carrier_w = 0.0;
            out->p_sideband_w = (in->ac_v * in->am_v) * (in->ac_v * in->am_v) / (8.0 * in->r_ohm);
            out->p_total_w = out->p_sideband_w;
            out->efficiency = (out->p_total_w > 0.0) ? 1.0 : 0.0;
            break;
        }

        case ANALOG_MOD_FM:
        case ANALOG_MOD_PM: {
            double beta = 0.0;
            double df = 0.0;
            if (in->kind == ANALOG_MOD_FM) {
                df = in->kf_hz_per_v * in->am_v;
                beta = df / in->fm_hz;
            } else {
                beta = in->kp_rad_per_v * in->am_v;
                df = beta * in->fm_hz;
            }
            if (beta > 500.0) {
                return RATA_ERR_RANGE;
            }
            out->mod_index = beta;
            out->overmodulated = false;
            out->delta_f_hz = df;
            out->bw_carson_hz = 2.0 * (df + in->fm_hz);

            double j0 = comms_bessel_jn(0, beta);
            double e_acc = j0 * j0;
            int32_t k99 = 0;
            while (e_acc < 0.99 && k99 < 600) {
                k99++;
                double jk = comms_bessel_jn((int)k99, beta);
                e_acc += 2.0 * jk * jk;
            }
            out->n_99_sidebands = k99;
            out->bw_99_hz = 2.0 * (double)k99 * in->fm_hz;

            out->p_total_w = pc0;
            out->p_carrier_w = pc0 * j0 * j0;
            out->p_sideband_w = pc0 - out->p_carrier_w;
            if (out->p_sideband_w < 0.0) {
                out->p_sideband_w = 0.0;
            }
            out->efficiency = (pc0 > 0.0) ? (out->p_sideband_w / pc0) : 0.0;
            break;
        }

        default:
            return RATA_ERR_INVALID_ARG;
    }

    if (sheet_out != NULL) {
        const char *scheme_names[5] = {
            "AM DSB-LC Derivation",
            "DSB-SC Product Modulator Derivation",
            "SSB-USB Modulator Derivation",
            "Frequency Modulation (FM) Derivation",
            "Phase Modulation (PM) Derivation"
        };
        calc_sheet_init(sheet_out,
                        scheme_names[(int)in->kind],
                        "Single-tone message m(t) = Am*cos(2*pi*fm*t) into resistive load R.");
        calc_sheet_add_given_si(sheet_out, "A_c", in->ac_v, "V");
        calc_sheet_add_given_si(sheet_out, "f_c", in->fc_hz, "Hz");
        calc_sheet_add_given_si(sheet_out, "A_m", in->am_v, "V");
        calc_sheet_add_given_si(sheet_out, "f_m", in->fm_hz, "Hz");
        calc_sheet_add_given_si(sheet_out, "R", in->r_ohm, "Ohm");

        char sub[CALC_TEXT_MAX];
        char res[64];
        char fm_s[48], df_s[48], pc_s[48], psb_s[48];
        calc_format_si(in->fm_hz, "Hz", fm_s, sizeof(fm_s));

        if (in->kind == ANALOG_MOD_AM_DSBLC) {
            snprintf(sub, sizeof(sub), "%.4g V / %.4g V%s",
                     in->am_v, in->ac_v, out->overmodulated ? " (OVERMODULATED > 1)" : "");
            snprintf(res, sizeof(res), "%.3f (%.1f%%)", out->mod_index, out->mod_index * 100.0);
            calc_sheet_add_step(sheet_out, "AM Modulation Index",
                                "\\mu = frac{A_m}{A_c}",
                                sub, out->mod_index, res, "");

            snprintf(sub, sizeof(sub), "2 * %s", fm_s);
            calc_sheet_add_step_si(sheet_out, "Transmission Bandwidth",
                                   "B_T = 2 f_m", sub, out->bw_carson_hz, "Hz");

            calc_format_si(out->p_carrier_w, "W", pc_s, sizeof(pc_s));
            calc_format_si(out->p_sideband_w, "W", psb_s, sizeof(psb_s));
            snprintf(sub, sizeof(sub), "Pc = %s, Psb = %s", pc_s, psb_s);
            calc_sheet_add_step_si(sheet_out, "Total Transmitted Power",
                                   "P_t = P_c (1 + frac{\\mu^2}{2}),   P_c = frac{A_c^2}{2 R}",
                                   sub, out->p_total_w, "W");

            snprintf(sub, sizeof(sub), "%.4g^2 / (2 + %.4g^2)", out->mod_index, out->mod_index);
            snprintf(res, sizeof(res), "%.2f%%", out->efficiency * 100.0);
            calc_sheet_add_step(sheet_out, "Modulation Power Efficiency",
                                "\\eta = frac{P_{sb}}{P_t} = frac{\\mu^2}{2 + \\mu^2}",
                                sub, out->efficiency, res, "%");
        } else if (in->kind == ANALOG_MOD_DSB_SC || in->kind == ANALOG_MOD_SSB_USB) {
            bool is_ssb = (in->kind == ANALOG_MOD_SSB_USB);
            snprintf(sub, sizeof(sub), is_ssb ? "1 * %s (upper sideband only)" : "2 * %s", fm_s);
            calc_sheet_add_step_si(sheet_out, "Transmission Bandwidth",
                                   is_ssb ? "B_T = f_m" : "B_T = 2 f_m",
                                   sub, out->bw_carson_hz, "Hz");

            snprintf(sub, sizeof(sub), "(%.4g * %.4g)^2 / (%d * %.4g Ohm)",
                     in->ac_v, in->am_v, is_ssb ? 8 : 4, in->r_ohm);
            calc_sheet_add_step_si(sheet_out, "Transmitted Sideband Power",
                                   is_ssb ? "P_t = frac{A_c^2 A_m^2}{8 R}"
                                          : "P_t = frac{A_c^2 A_m^2}{4 R}",
                                   sub, out->p_total_w, "W");

            snprintf(sub, sizeof(sub), "Carrier suppressed (P_c = 0 W)");
            snprintf(res, sizeof(res), "%.1f%%", out->efficiency * 100.0);
            calc_sheet_add_step(sheet_out, "Power Efficiency",
                                "\\eta = frac{P_{sb}}{P_t}", sub, out->efficiency, res, "%");
        } else {
            bool is_fm = (in->kind == ANALOG_MOD_FM);
            if (is_fm) {
                calc_sheet_add_given_si(sheet_out, "k_f", in->kf_hz_per_v, "Hz/V");
                snprintf(sub, sizeof(sub), "%.4g Hz/V * %.4g V", in->kf_hz_per_v, in->am_v);
                calc_sheet_add_step_si(sheet_out, "Peak Frequency Deviation",
                                       "\\Delta f = k_f A_m", sub, out->delta_f_hz, "Hz");

                calc_format_si(out->delta_f_hz, "Hz", df_s, sizeof(df_s));
                snprintf(sub, sizeof(sub), "%s / %s", df_s, fm_s);
                snprintf(res, sizeof(res), "%.4g rad", out->mod_index);
                calc_sheet_add_step(sheet_out, "FM Modulation Index",
                                    "\\beta = frac{\\Delta f}{f_m}",
                                    sub, out->mod_index, res, "rad");
            } else {
                calc_sheet_add_given_si(sheet_out, "k_p", in->kp_rad_per_v, "rad/V");
                snprintf(sub, sizeof(sub), "%.4g rad/V * %.4g V", in->kp_rad_per_v, in->am_v);
                snprintf(res, sizeof(res), "%.4g rad", out->mod_index);
                calc_sheet_add_step(sheet_out, "PM Modulation Index",
                                    "\\beta = k_p A_m", sub, out->mod_index, res, "rad");

                snprintf(sub, sizeof(sub), "%.4g * %s", out->mod_index, fm_s);
                calc_sheet_add_step_si(sheet_out, "Peak Frequency Deviation",
                                       "\\Delta f = \\beta f_m", sub, out->delta_f_hz, "Hz");
            }

            calc_format_si(out->delta_f_hz, "Hz", df_s, sizeof(df_s));
            snprintf(sub, sizeof(sub), "2 * (%s + %s)", df_s, fm_s);
            calc_sheet_add_step_si(sheet_out, "Carson Rule Bandwidth",
                                   "B_{Carson} = 2 (\\Delta f + f_m)",
                                   sub, out->bw_carson_hz, "Hz");

            snprintf(sub, sizeof(sub), "K_99 = %d sideband pairs: 2 * %d * %s",
                     (int)out->n_99_sidebands, (int)out->n_99_sidebands, fm_s);
            calc_sheet_add_step_si(sheet_out, "99% Bessel Energy Bandwidth",
                                   "J_0^2(\\beta) + 2 \\sum_{k=1}^{K} J_k^2(\\beta) \\ge 0.99",
                                   sub, out->bw_99_hz, "Hz");

            calc_format_si(out->p_carrier_w, "W", pc_s, sizeof(pc_s));
            calc_format_si(out->p_sideband_w, "W", psb_s, sizeof(psb_s));
            snprintf(sub, sizeof(sub), "Pc = %s, Psb = %s (eta = %.1f%%)",
                     pc_s, psb_s, out->efficiency * 100.0);
            calc_sheet_add_step_si(sheet_out, "Constant-Envelope Power",
                                   "P_t = frac{A_c^2}{2 R},   P_c = P_t J_0^2(\\beta)",
                                   sub, out->p_total_w, "W");
        }
    }

    return RATA_OK;
}

RataStatus comms_analog_waveform(const RataAnalogModInput *in,
                                 double duration_s,
                                 size_t n_points,
                                 double *t_out,
                                 double *s_out,
                                 double *env_pos_out,
                                 double *env_neg_out) {
    if (in == NULL || t_out == NULL || s_out == NULL || n_points < 2u || duration_s <= 0.0) {
        return RATA_ERR_INVALID_ARG;
    }
    RataAnalogModResult res;
    RataStatus st = comms_solve_analog_mod(in, &res, NULL);
    if (st != RATA_OK) {
        return st;
    }

    double dt = duration_s / (double)(n_points - 1u);
    for (size_t i = 0u; i < n_points; ++i) {
        double t = (double)i * dt;
        double wc_t = RATA_TWO_PI * in->fc_hz * t;
        double wm_t = RATA_TWO_PI * in->fm_hz * t;
        double s = 0.0;
        double ep = in->ac_v;
        double en = -in->ac_v;

        switch (in->kind) {
            case ANALOG_MOD_AM_DSBLC: {
                double env = in->ac_v * (1.0 + res.mod_index * cos(wm_t));
                s = env * cos(wc_t);
                ep = env;
                en = -env;
                break;
            }
            case ANALOG_MOD_DSB_SC: {
                double env = in->ac_v * in->am_v * cos(wm_t);
                s = env * cos(wc_t);
                ep = fabs(env);
                en = -fabs(env);
                break;
            }
            case ANALOG_MOD_SSB_USB: {
                double amp = 0.5 * in->ac_v * in->am_v;
                s = amp * cos(wc_t + wm_t);
                ep = amp;
                en = -amp;
                break;
            }
            case ANALOG_MOD_FM:
                s = in->ac_v * cos(wc_t + res.mod_index * sin(wm_t));
                break;
            case ANALOG_MOD_PM:
                s = in->ac_v * cos(wc_t + res.mod_index * cos(wm_t));
                break;
        }

        t_out[i] = t;
        s_out[i] = s;
        if (env_pos_out != NULL) {
            env_pos_out[i] = ep;
        }
        if (env_neg_out != NULL) {
            env_neg_out[i] = en;
        }
    }
    return RATA_OK;
}

RataStatus comms_analog_spectrum(const RataAnalogModInput *in,
                                 double *freq_hz_out,
                                 double *amp_v_out,
                                 size_t cap,
                                 size_t *count_out) {
    if (in == NULL || freq_hz_out == NULL || amp_v_out == NULL || count_out == NULL || cap < 3u) {
        return RATA_ERR_INVALID_ARG;
    }
    *count_out = 0u;
    RataAnalogModResult res;
    RataStatus st = comms_solve_analog_mod(in, &res, NULL);
    if (st != RATA_OK) {
        return st;
    }

    size_t n = 0u;
    switch (in->kind) {
        case ANALOG_MOD_AM_DSBLC:
            if (in->fc_hz >= in->fm_hz) {
                freq_hz_out[n] = in->fc_hz - in->fm_hz;
                amp_v_out[n++] = 0.5 * in->am_v;
            }
            freq_hz_out[n] = in->fc_hz;
            amp_v_out[n++] = in->ac_v;
            freq_hz_out[n] = in->fc_hz + in->fm_hz;
            amp_v_out[n++] = 0.5 * in->am_v;
            break;

        case ANALOG_MOD_DSB_SC:
            if (in->fc_hz >= in->fm_hz) {
                freq_hz_out[n] = in->fc_hz - in->fm_hz;
                amp_v_out[n++] = 0.5 * in->ac_v * in->am_v;
            }
            freq_hz_out[n] = in->fc_hz;
            amp_v_out[n++] = 0.0;
            freq_hz_out[n] = in->fc_hz + in->fm_hz;
            amp_v_out[n++] = 0.5 * in->ac_v * in->am_v;
            break;

        case ANALOG_MOD_SSB_USB:
            freq_hz_out[n] = in->fc_hz;
            amp_v_out[n++] = 0.0;
            freq_hz_out[n] = in->fc_hz + in->fm_hz;
            amp_v_out[n++] = 0.5 * in->ac_v * in->am_v;
            break;

        case ANALOG_MOD_FM:
        case ANALOG_MOD_PM: {
            int k_span = (int)res.n_99_sidebands + 3;
            if (k_span < 4) {
                k_span = 4;
            }
            if ((size_t)(2 * k_span + 1) > cap) {
                k_span = (int)((cap - 1u) / 2u);
            }
            for (int k = -k_span; k <= k_span && n < cap; ++k) {
                double fk = in->fc_hz + (double)k * in->fm_hz;
                if (fk < 0.0) {
                    continue;
                }
                freq_hz_out[n] = fk;
                amp_v_out[n++] = in->ac_v * fabs(comms_bessel_jn(k, res.mod_index));
            }
            break;
        }
    }

    *count_out = n;
    return RATA_OK;
}

RataStatus comms_solve_link_budget(const RataLinkBudgetInput *in,
                                   RataLinkBudgetResult *out,
                                   RataCalcSheet *sheet_out) {
    if (in == NULL || out == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    if (!isfinite(in->pt_dbm) || !isfinite(in->gt_dbi) || !isfinite(in->gr_dbi) ||
        !isfinite(in->freq_hz) || !isfinite(in->dist_m) || !isfinite(in->path_loss_exp) ||
        !isfinite(in->misc_loss_db) || !isfinite(in->rx_temp_k) || !isfinite(in->rx_nf_db) ||
        !isfinite(in->bw_hz) || !isfinite(in->bit_rate_bps) || !isfinite(in->req_ebn0_db)) {
        return RATA_ERR_INVALID_ARG;
    }
    if (in->freq_hz <= 0.0 || in->dist_m <= 0.0 || in->misc_loss_db < 0.0 ||
        in->rx_temp_k <= 0.0 || in->rx_nf_db < 0.0 || in->bw_hz <= 0.0 ||
        in->bit_rate_bps <= 0.0) {
        return RATA_ERR_RANGE;
    }
    double n_exp = in->use_log_distance ? in->path_loss_exp : 2.0;
    if (n_exp <= 0.0) {
        return RATA_ERR_RANGE;
    }

    memset(out, 0, sizeof(*out));
    out->wavelength_m = CALC_SI_C / in->freq_hz;
    out->eff_path_exp = n_exp;
    out->eirp_dbm = in->pt_dbm + in->gt_dbi;
    out->eirp_watts = pow(10.0, (out->eirp_dbm - 30.0) / 10.0);

    /* Reference 1 m free-space loss PL(d0 = 1 m) = 20*log10(4*pi / lambda). */
    out->fspl_1m_db = 20.0 * log10((4.0 * RATA_PI) / out->wavelength_m);
    out->path_loss_db = out->fspl_1m_db + 10.0 * n_exp * log10(in->dist_m);

    out->pr_dbm = out->eirp_dbm + in->gr_dbi - out->path_loss_db - in->misc_loss_db;
    out->pr_watts = pow(10.0, (out->pr_dbm - 30.0) / 10.0);

    double f_lin = pow(10.0, in->rx_nf_db / 10.0);
    double te = CALC_SI_T0 * (f_lin - 1.0);
    out->t_sys_k = in->rx_temp_k + te;
    double n0_w_hz = CALC_SI_KB * out->t_sys_k;
    out->n0_dbm_hz = 10.0 * log10(n0_w_hz) + 30.0;
    out->noise_floor_dbm = out->n0_dbm_hz + 10.0 * log10(in->bw_hz);

    out->cn0_db_hz = out->pr_dbm - out->n0_dbm_hz;
    out->snr_db = out->pr_dbm - out->noise_floor_dbm;
    out->ebn0_db = out->cn0_db_hz - 10.0 * log10(in->bit_rate_bps);

    out->pr_min_dbm = out->n0_dbm_hz + 10.0 * log10(in->bit_rate_bps) + in->req_ebn0_db;
    out->fade_margin_db = out->pr_dbm - out->pr_min_dbm;
    out->link_closes = (out->fade_margin_db >= 0.0);

    double max_exp = out->fade_margin_db / (10.0 * n_exp);
    out->d_max_m = (max_exp < 300.0) ? (in->dist_m * pow(10.0, max_exp)) : INFINITY;

    if (sheet_out != NULL) {
        calc_sheet_init(sheet_out,
                        "RF Link Budget Derivation",
                        in->use_log_distance
                            ? "Log-distance model PL(d0)+10*n*log10(d/d0) with d0 = 1 m; T0 = 290 K."
                            : "Friis free-space propagation (n = 2, isotropic dBi gains); T0 = 290 K.");
        char gbuf[64];
        snprintf(gbuf, sizeof(gbuf), "%.4g dBm", in->pt_dbm);
        calc_sheet_add_given(sheet_out, "P_t", gbuf);
        snprintf(gbuf, sizeof(gbuf), "%.4g dBi", in->gt_dbi);
        calc_sheet_add_given(sheet_out, "G_t", gbuf);
        snprintf(gbuf, sizeof(gbuf), "%.4g dBi", in->gr_dbi);
        calc_sheet_add_given(sheet_out, "G_r", gbuf);
        calc_sheet_add_given_si(sheet_out, "f", in->freq_hz, "Hz");
        comms_format_distance(in->dist_m, gbuf, sizeof(gbuf));
        calc_sheet_add_given(sheet_out, "d", gbuf);
        calc_sheet_add_given_si(sheet_out, "R_b", in->bit_rate_bps, "b/s");

        char sub[CALC_TEXT_MAX];
        char res[64];
        char f_s[48], d_s[48], lam_s[48], dmax_s[48];
        calc_format_si(in->freq_hz, "Hz", f_s, sizeof(f_s));
        comms_format_distance(in->dist_m, d_s, sizeof(d_s));
        calc_format_si(out->wavelength_m, "m", lam_s, sizeof(lam_s));

        snprintf(sub, sizeof(sub), "2.9979e8 / %s = %s; EIRP = %.2f + %.2f = %.2f dBm",
                 f_s, lam_s, in->pt_dbm, in->gt_dbi, out->eirp_dbm);
        calc_sheet_add_step_si(sheet_out, "Wavelength & EIRP",
                               "\\lambda = frac{c}{f},   EIRP = P_t + G_t",
                               sub, out->wavelength_m, "m");

        if (in->use_log_distance) {
            snprintf(sub, sizeof(sub), "PL(1m)=%.2f dB + 10*%.3g*log10(%.4g m)",
                     out->fspl_1m_db, n_exp, in->dist_m);
        } else {
            snprintf(sub, sizeof(sub), "20 * log10(4 * pi * %s / %s)", d_s, lam_s);
        }
        snprintf(res, sizeof(res), "%.2f dB", out->path_loss_db);
        calc_sheet_add_step(sheet_out,
                            in->use_log_distance ? "Log-Distance Path Loss" : "Free-Space Path Loss",
                            in->use_log_distance
                                ? "PL = 20 log_{10}(frac{4 \\pi d_0}{\\lambda}) + 10 n log_{10}(frac{d}{d_0})"
                                : "FSPL = 20 log_{10}(frac{4 \\pi d}{\\lambda})",
                            sub, out->path_loss_db, res, "dB");

        snprintf(sub, sizeof(sub), "%.2f + %.2f - %.2f - %.2f dB",
                 out->eirp_dbm, in->gr_dbi, out->path_loss_db, in->misc_loss_db);
        snprintf(res, sizeof(res), "%.2f dBm", out->pr_dbm);
        calc_sheet_add_step(sheet_out, "Received Carrier Power",
                            "P_r = EIRP + G_r - PL - L_{misc}",
                            sub, out->pr_dbm, res, "dBm");

        snprintf(sub, sizeof(sub), "N0 = %.2f dBm/Hz, C/N0 = %.2f dB-Hz, Pn = %.2f dBm",
                 out->n0_dbm_hz, out->cn0_db_hz, out->noise_floor_dbm);
        snprintf(res, sizeof(res), "%.2f dB", out->snr_db);
        calc_sheet_add_step(sheet_out, "C/N0 & Receiver SNR",
                            "frac{C}{N_0} = P_r - N_0,   SNR = frac{C}{N_0 B}",
                            sub, out->snr_db, res, "dB");

        snprintf(sub, sizeof(sub), "%.2f dB-Hz - 10*log10(%.4g b/s) (req %.2f dB)",
                 out->cn0_db_hz, in->bit_rate_bps, in->req_ebn0_db);
        snprintf(res, sizeof(res), "%.2f dB", out->ebn0_db);
        calc_sheet_add_step(sheet_out, "Received Eb/N0",
                            "frac{E_b}{N_0} = frac{C}{N_0} - 10 log_{10}(R_b)",
                            sub, out->ebn0_db, res, "dB");

        comms_format_distance(out->d_max_m, dmax_s, sizeof(dmax_s));
        snprintf(sub, sizeof(sub), "Pr_min = %.2f dBm, Margin = %+.2f dB",
                 out->pr_min_dbm, out->fade_margin_db);
        calc_sheet_add_step(sheet_out, "Sensitivity, Margin & Max Range",
                            "M = P_r - P_{r,min},   d_{max} = d \\cdot 10^{M / (10 n)}",
                            sub, out->d_max_m, dmax_s, (out->d_max_m >= 1000.0) ? "km" : "m");
    }

    return RATA_OK;
}
