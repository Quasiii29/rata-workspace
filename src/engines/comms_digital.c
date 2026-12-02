#include "engines/comms_digital.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static double norm_sinc(double x) {
    if (fabs(x) < 1.0e-12) {
        return 1.0;
    }
    double px = RATA_PI * x;
    return sin(px) / px;
}

RataStatus comms_quantize_midriser(double x,
                                   int32_t bits,
                                   double v_max,
                                   double *xq_out,
                                   double *err_out) {
    if (xq_out == NULL || !isfinite(x) || !isfinite(v_max)) {
        return RATA_ERR_INVALID_ARG;
    }
    if (bits < 1 || bits > 24 || v_max <= 0.0) {
        return RATA_ERR_RANGE;
    }
    uint64_t levels = 1ULL << (unsigned)bits;
    double delta = (2.0 * v_max) / (double)levels;
    double idx_f = floor((x + v_max) / delta);
    if (idx_f < 0.0) {
        idx_f = 0.0;
    } else if (idx_f > (double)(levels - 1ULL)) {
        idx_f = (double)(levels - 1ULL);
    }
    double xq = -v_max + (idx_f + 0.5) * delta;
    *xq_out = xq;
    if (err_out != NULL) {
        *err_out = x - xq;
    }
    return RATA_OK;
}

RataStatus comms_solve_pcm(const RataPcmInput *in,
                           RataPcmResult *out,
                           RataCalcSheet *sheet_out) {
    if (in == NULL || out == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    if (!isfinite(in->v_max) || !isfinite(in->sig_peak_v) ||
        !isfinite(in->mu_param) || !isfinite(in->fs_hz)) {
        return RATA_ERR_INVALID_ARG;
    }
    if (in->bits_per_sample < 1 || in->bits_per_sample > 24 ||
        in->v_max <= 0.0 || in->sig_peak_v <= 0.0 ||
        in->fs_hz <= 0.0 || in->tdm_channels < 1) {
        return RATA_ERR_RANGE;
    }
    if (in->use_mulaw && in->mu_param <= 0.0) {
        return RATA_ERR_RANGE;
    }

    memset(out, 0, sizeof(*out));
    out->levels = 1ULL << (unsigned)in->bits_per_sample;
    double l_d = (double)out->levels;
    out->delta_v = (2.0 * in->v_max) / l_d;
    out->q_noise_var_v2 = (out->delta_v * out->delta_v) / 12.0;
    out->overloaded = (in->sig_peak_v > in->v_max + 1.0e-12);

    out->sig_power_v2 = in->sig_is_sinusoid
                            ? (0.5 * in->sig_peak_v * in->sig_peak_v)
                            : ((in->sig_peak_v * in->sig_peak_v) / 3.0);

    double sqnr_uni_lin = out->sig_power_v2 / out->q_noise_var_v2;
    out->sqnr_uniform_db = 10.0 * log10(sqnr_uni_lin);

    if (in->use_mulaw) {
        /* Normalized signal moments u = x / Vmax (clamped to 1 in companding law). */
        double alpha = in->sig_peak_v / in->v_max;
        if (alpha > 1.0) {
            alpha = 1.0;
        }
        double u2_mean = in->sig_is_sinusoid ? (0.5 * alpha * alpha) : ((alpha * alpha) / 3.0);
        double u_abs_mean = in->sig_is_sinusoid ? ((2.0 / RATA_PI) * alpha) : (0.5 * alpha);
        double mu = in->mu_param;
        double ln_1pmu = log1p(mu);
        double denom = (ln_1pmu * ln_1pmu) *
                       ((1.0 / (mu * mu)) + (2.0 * u_abs_mean / mu) + u2_mean);
        out->sqnr_active_lin = (3.0 * l_d * l_d * u2_mean) / denom;
        out->sqnr_active_db = 10.0 * log10(out->sqnr_active_lin);
    } else {
        out->sqnr_active_lin = sqnr_uni_lin;
        out->sqnr_active_db = out->sqnr_uniform_db;
    }

    out->rb_channel_bps = in->fs_hz * (double)in->bits_per_sample;
    out->rb_tdm_bps = (double)in->tdm_channels * out->rb_channel_bps;
    out->bw_nyquist_hz = 0.5 * out->rb_tdm_bps;

    if (sheet_out != NULL) {
        calc_sheet_init(sheet_out,
                        "Quantization & TDM PCM Derivation",
                        out->overloaded
                            ? "WARNING: Am > Vmax (quantizer overload/clipping present)."
                            : "Granular high-resolution quantization regime (e_q uniform on [-Delta/2, +Delta/2]).");
        char gbuf[64];
        snprintf(gbuf, sizeof(gbuf), "%d bits", (int)in->bits_per_sample);
        calc_sheet_add_given(sheet_out, "b", gbuf);
        calc_sheet_add_given_si(sheet_out, "V_{max}", in->v_max, "V");
        calc_sheet_add_given_si(sheet_out, "A_m", in->sig_peak_v, "V");
        calc_sheet_add_given_si(sheet_out, "f_s", in->fs_hz, "Hz");
        snprintf(gbuf, sizeof(gbuf), "%d ch", (int)in->tdm_channels);
        calc_sheet_add_given(sheet_out, "M", gbuf);

        char sub[CALC_TEXT_MAX];
        char res[64];
        char del_s[48], fs_s[48], rb_s[48];

        snprintf(sub, sizeof(sub), "L = 2^%d = %llu,  2 * %.4g V / %llu",
                 (int)in->bits_per_sample, (unsigned long long)out->levels,
                 in->v_max, (unsigned long long)out->levels);
        calc_sheet_add_step_si(sheet_out, "Levels & Step Size",
                               "L = 2^b,   \\Delta = frac{2 V_{max}}{L}",
                               sub, out->delta_v, "V");

        calc_format_si(out->delta_v, "V", del_s, sizeof(del_s));
        snprintf(sub, sizeof(sub), "(%s)^2 / 12", del_s);
        calc_sheet_add_step_si(sheet_out, "Granular Quantization Variance",
                               "\\sigma_q^2 = frac{\\Delta^2}{12}",
                               sub, out->q_noise_var_v2, "V^2");

        if (in->use_mulaw) {
            snprintf(sub, sizeof(sub), "mu = %.4g compander (uniform SQNR = %.2f dB)",
                     in->mu_param, out->sqnr_uniform_db);
            snprintf(res, sizeof(res), "%.2f dB", out->sqnr_active_db);
            calc_sheet_add_step(sheet_out, "mu-Law Companded SQNR",
                                "SQNR_{\\mu} \\approx frac{3 L^2}{ln^2(1 + \\mu)}",
                                sub, out->sqnr_active_db, res, "dB");
        } else {
            snprintf(sub, sizeof(sub), "Ps = %.4g V^2 (%s), 6.02*%d %s",
                     out->sig_power_v2, in->sig_is_sinusoid ? "sinusoid" : "uniform",
                     (int)in->bits_per_sample,
                     in->sig_is_sinusoid ? "+ 1.76 dB - backoff" : "dB - backoff");
            snprintf(res, sizeof(res), "%.2f dB", out->sqnr_active_db);
            calc_sheet_add_step(sheet_out, "Signal-to-Quantization-Noise Ratio",
                                "SQNR = frac{P_s}{\\sigma_q^2}",
                                sub, out->sqnr_active_db, res, "dB");
        }

        calc_format_si(in->fs_hz, "Hz", fs_s, sizeof(fs_s));
        snprintf(sub, sizeof(sub), "%d * %s * %d bits",
                 (int)in->tdm_channels, fs_s, (int)in->bits_per_sample);
        calc_sheet_add_step_si(sheet_out, "TDM PCM Line Bit Rate",
                               "R_b = M \\cdot f_s \\cdot b",
                               sub, out->rb_tdm_bps, "b/s");

        calc_format_si(out->rb_tdm_bps, "b/s", rb_s, sizeof(rb_s));
        snprintf(sub, sizeof(sub), "%s / 2 (ideal zero-ISI sinc pulse)", rb_s);
        calc_sheet_add_step_si(sheet_out, "Minimum Nyquist Channel BW",
                               "B_{min} = frac{R_b}{2}",
                               sub, out->bw_nyquist_hz, "Hz");
    }

    return RATA_OK;
}

double comms_line_code_psd(RataLineCodeKind kind, double f_hz, double bit_rate_bps) {
    if (!isfinite(f_hz) || !isfinite(bit_rate_bps) || bit_rate_bps <= 0.0) {
        return 0.0;
    }
    double x = fabs(f_hz) / bit_rate_bps; /* f * Tb */
    switch (kind) {
        case LINE_UNIPOLAR_NRZ: {
            double s = norm_sinc(x);
            return 0.25 * s * s;
        }
        case LINE_POLAR_NRZ: {
            double s = norm_sinc(x);
            return s * s;
        }
        case LINE_UNIPOLAR_RZ: {
            double s = norm_sinc(0.5 * x);
            return 0.0625 * s * s;
        }
        case LINE_BIPOLAR_AMI: {
            double s = norm_sinc(x);
            double sn = sin(RATA_PI * x);
            return s * s * sn * sn;
        }
        case LINE_MANCHESTER: {
            double s = norm_sinc(0.5 * x);
            double sn = sin(0.5 * RATA_PI * x);
            return s * s * sn * sn;
        }
        default:
            return 0.0;
    }
}

RataStatus comms_line_code_waveform(RataLineCodeKind kind,
                                    const uint8_t *bits,
                                    size_t n_bits,
                                    double amp_v,
                                    double bit_rate_bps,
                                    size_t samples_per_bit,
                                    double *t_out,
                                    double *v_out,
                                    size_t out_cap,
                                    size_t *out_len) {
    if (bits == NULL || t_out == NULL || v_out == NULL || out_len == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    if (n_bits == 0u || samples_per_bit < 2u || (samples_per_bit % 2u) != 0u ||
        !isfinite(amp_v) || amp_v <= 0.0 || !isfinite(bit_rate_bps) || bit_rate_bps <= 0.0) {
        return RATA_ERR_RANGE;
    }
    size_t total = n_bits * samples_per_bit;
    if (total > out_cap) {
        return RATA_ERR_OUT_OF_MEMORY;
    }

    double tb = 1.0 / bit_rate_bps;
    double dt = tb / (double)samples_per_bit;
    size_t half = samples_per_bit / 2u;
    double ami_sign = 1.0;
    size_t idx = 0u;

    for (size_t b = 0u; b < n_bits; ++b) {
        bool one = (bits[b] != 0u);
        double v_first = 0.0;
        double v_second = 0.0;
        switch (kind) {
            case LINE_UNIPOLAR_NRZ:
                v_first = one ? amp_v : 0.0;
                v_second = v_first;
                break;
            case LINE_POLAR_NRZ:
                v_first = one ? amp_v : -amp_v;
                v_second = v_first;
                break;
            case LINE_UNIPOLAR_RZ:
                v_first = one ? amp_v : 0.0;
                v_second = 0.0;
                break;
            case LINE_BIPOLAR_AMI:
                if (one) {
                    v_first = ami_sign * amp_v;
                    v_second = v_first;
                    ami_sign = -ami_sign;
                }
                break;
            case LINE_MANCHESTER:
                v_first = one ? amp_v : -amp_v;
                v_second = -v_first;
                break;
            default:
                return RATA_ERR_INVALID_ARG;
        }
        for (size_t s = 0u; s < samples_per_bit; ++s) {
            t_out[idx] = (double)idx * dt;
            v_out[idx] = (s < half) ? v_first : v_second;
            idx++;
        }
    }

    *out_len = total;
    return RATA_OK;
}

RataStatus comms_solve_line_code(RataLineCodeKind kind,
                                 double amp_v,
                                 double bit_rate_bps,
                                 RataLineCodeInfo *info_out,
                                 RataCalcSheet *sheet_out) {
    if (info_out == NULL || !isfinite(amp_v) || !isfinite(bit_rate_bps)) {
        return RATA_ERR_INVALID_ARG;
    }
    if (amp_v <= 0.0 || bit_rate_bps <= 0.0) {
        return RATA_ERR_RANGE;
    }
    memset(info_out, 0, sizeof(*info_out));

    const char *name = "Baseband Line Code";
    const char *psd_formula = "frac{S(f)}{A^2 T_b} = sinc^2(f T_b)";
    switch (kind) {
        case LINE_UNIPOLAR_NRZ:
            name = "Unipolar NRZ Line Code";
            psd_formula = "frac{S_{cont}(f)}{A^2 T_b} = frac{1}{4} sinc^2(f T_b)";
            info_out->first_null_hz = bit_rate_bps;
            info_out->psd_dc_norm = 0.25;
            info_out->avg_power_v2 = 0.5 * amp_v * amp_v;
            info_out->has_dc_wander = true;
            info_out->self_clocking = false;
            break;
        case LINE_POLAR_NRZ:
            name = "Polar NRZ Line Code";
            psd_formula = "frac{S(f)}{A^2 T_b} = sinc^2(f T_b)";
            info_out->first_null_hz = bit_rate_bps;
            info_out->psd_dc_norm = 1.0;
            info_out->avg_power_v2 = amp_v * amp_v;
            info_out->has_dc_wander = true;
            info_out->self_clocking = false;
            break;
        case LINE_UNIPOLAR_RZ:
            name = "Unipolar RZ (50% Duty) Line Code";
            psd_formula = "frac{S_{cont}(f)}{A^2 T_b} = frac{1}{16} sinc^2(frac{f T_b}{2})";
            info_out->first_null_hz = 2.0 * bit_rate_bps;
            info_out->psd_dc_norm = 0.0625;
            info_out->avg_power_v2 = 0.25 * amp_v * amp_v;
            info_out->has_dc_wander = true;
            info_out->self_clocking = true;
            break;
        case LINE_BIPOLAR_AMI:
            name = "Bipolar AMI (NRZ) Line Code";
            psd_formula = "frac{S(f)}{A^2 T_b} = sinc^2(f T_b) sin^2(\\pi f T_b)";
            info_out->first_null_hz = bit_rate_bps;
            info_out->psd_dc_norm = 0.0;
            info_out->avg_power_v2 = 0.5 * amp_v * amp_v;
            info_out->has_dc_wander = false;
            info_out->self_clocking = false;
            break;
        case LINE_MANCHESTER:
            name = "Manchester (Split-Phase) Line Code";
            psd_formula = "frac{S(f)}{A^2 T_b} = sinc^2(frac{f T_b}{2}) sin^2(frac{\\pi f T_b}{2})";
            info_out->first_null_hz = 2.0 * bit_rate_bps;
            info_out->psd_dc_norm = 0.0;
            info_out->avg_power_v2 = amp_v * amp_v;
            info_out->has_dc_wander = false;
            info_out->self_clocking = true;
            break;
        default:
            return RATA_ERR_INVALID_ARG;
    }

    if (sheet_out != NULL) {
        calc_sheet_init(sheet_out, name,
                        "Equiprobable i.i.d. bits P(0)=P(1)=0.5; sinc(x)=sin(pi*x)/(pi*x).");
        calc_sheet_add_given_si(sheet_out, "A", amp_v, "V");
        calc_sheet_add_given_si(sheet_out, "R_b", bit_rate_bps, "b/s");
        calc_sheet_add_given_si(sheet_out, "T_b", 1.0 / bit_rate_bps, "s");

        char sub[CALC_TEXT_MAX];
        char res[64];
        char rb_s[48];
        calc_format_si(bit_rate_bps, "b/s", rb_s, sizeof(rb_s));

        snprintf(sub, sizeof(sub), "At f = 0 Hz: S_cont(0)/(A^2*Tb) = %.4g", info_out->psd_dc_norm);
        snprintf(res, sizeof(res), "%.4g", info_out->psd_dc_norm);
        calc_sheet_add_step(sheet_out, "Normalized Continuous PSD",
                            psd_formula, sub, info_out->psd_dc_norm, res, "");

        bool double_bw = (kind == LINE_UNIPOLAR_RZ || kind == LINE_MANCHESTER);
        snprintf(sub, sizeof(sub), "%s * %s", double_bw ? "2" : "1", rb_s);
        calc_sheet_add_step_si(sheet_out, "First Positive Spectral Null",
                               double_bw ? "f_{null} = 2 R_b" : "f_{null} = R_b",
                               sub, info_out->first_null_hz, "Hz");

        snprintf(sub, sizeof(sub), "DC wander: %s | Mid-bit clock: %s",
                 info_out->has_dc_wander ? "Yes (DC present)" : "No (AC-coupled)",
                 info_out->self_clocking ? "Guaranteed/RZ" : "Needs run-length limit");
        calc_sheet_add_step_si(sheet_out, "Average Line Power",
                               "P_{avg} = E[v^2(t)]",
                               sub, info_out->avg_power_v2, "V^2");
    }
    return RATA_OK;
}

double comms_qfunc(double x) {
    if (isnan(x)) {
        return 0.0;
    }
    return 0.5 * erfc(x / sqrt(2.0));
}

double comms_ber_eval(RataBerModKind mod, double ebn0_lin) {
    if (!isfinite(ebn0_lin) || ebn0_lin < 0.0) {
        return 0.5;
    }
    switch (mod) {
        case BER_MOD_BPSK:
        case BER_MOD_QPSK:
            return comms_qfunc(sqrt(2.0 * ebn0_lin));
        case BER_MOD_BFSK_COH:
            return comms_qfunc(sqrt(ebn0_lin));
        case BER_MOD_BFSK_NONCOH:
            return 0.5 * exp(-0.5 * ebn0_lin);
        case BER_MOD_DBPSK:
            return 0.5 * exp(-ebn0_lin);
        case BER_MOD_QAM16:
            return 0.75 * comms_qfunc(sqrt(0.8 * ebn0_lin));
        case BER_MOD_QAM64:
            return (7.0 / 12.0) * comms_qfunc(sqrt((2.0 / 7.0) * ebn0_lin));
        default:
            return 0.5;
    }
}

RataStatus comms_solve_ber(const RataBerInput *in,
                           RataBerResult *out,
                           RataCalcSheet *sheet_out) {
    if (in == NULL || out == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    int32_t m_ord = 2;
    int32_t k_bits = 1;
    const char *mod_name = "Coherent BPSK";
    const char *ber_formula = "P_b = Q(sqrt{2 frac{E_b}{N_0}})";

    switch (in->mod) {
        case BER_MOD_BPSK:
            m_ord = 2; k_bits = 1; mod_name = "Coherent BPSK";
            ber_formula = "P_b = Q(sqrt{2 frac{E_b}{N_0}})";
            break;
        case BER_MOD_QPSK:
            m_ord = 4; k_bits = 2; mod_name = "Coherent Gray QPSK";
            ber_formula = "P_b = Q(sqrt{2 frac{E_b}{N_0}})";
            break;
        case BER_MOD_BFSK_COH:
            m_ord = 2; k_bits = 1; mod_name = "Coherent Orthogonal BFSK";
            ber_formula = "P_b = Q(sqrt{frac{E_b}{N_0}})";
            break;
        case BER_MOD_BFSK_NONCOH:
            m_ord = 2; k_bits = 1; mod_name = "Non-Coherent BFSK";
            ber_formula = "P_b = frac{1}{2} exp(-frac{E_b}{2 N_0})";
            break;
        case BER_MOD_DBPSK:
            m_ord = 2; k_bits = 1; mod_name = "Differential BPSK (DBPSK)";
            ber_formula = "P_b = frac{1}{2} exp(-frac{E_b}{N_0})";
            break;
        case BER_MOD_QAM16:
            m_ord = 16; k_bits = 4; mod_name = "Square Gray 16-QAM";
            ber_formula = "P_b \\approx frac{3}{4} Q(sqrt{frac{4}{5} frac{E_b}{N_0}})";
            break;
        case BER_MOD_QAM64:
            m_ord = 64; k_bits = 6; mod_name = "Square Gray 64-QAM";
            ber_formula = "P_b \\approx frac{7}{12} Q(sqrt{frac{2}{7} frac{E_b}{N_0}})";
            break;
        default:
            return RATA_ERR_INVALID_ARG;
    }

    memset(out, 0, sizeof(*out));
    out->m_order = m_ord;
    out->bits_per_sym = k_bits;

    if (!in->solve_ebn0) {
        if (!isfinite(in->ebn0_db) || in->ebn0_db < -60.0 || in->ebn0_db > 60.0) {
            return RATA_ERR_RANGE;
        }
        out->ebn0_db = in->ebn0_db;
        out->ebn0_lin = pow(10.0, in->ebn0_db / 10.0);
        out->ber = comms_ber_eval(in->mod, out->ebn0_lin);
    } else {
        double max_pb = comms_ber_eval(in->mod, 0.0);
        if (!isfinite(in->target_ber) || in->target_ber <= 1.0e-18 || in->target_ber >= max_pb) {
            return RATA_ERR_RANGE;
        }
        double lo_db = -50.0;
        double hi_db = 45.0;
        double pb_lo = comms_ber_eval(in->mod, pow(10.0, lo_db / 10.0));
        double pb_hi = comms_ber_eval(in->mod, pow(10.0, hi_db / 10.0));
        if (in->target_ber >= pb_lo) {
            lo_db = -90.0;
        }
        if (in->target_ber <= pb_hi) {
            return RATA_ERR_RANGE;
        }
        for (int iter = 0; iter < 84; ++iter) {
            double mid_db = 0.5 * (lo_db + hi_db);
            double pb_mid = comms_ber_eval(in->mod, pow(10.0, mid_db / 10.0));
            if (pb_mid > in->target_ber) {
                lo_db = mid_db;
            } else {
                hi_db = mid_db;
            }
        }
        out->ebn0_db = 0.5 * (lo_db + hi_db);
        out->ebn0_lin = pow(10.0, out->ebn0_db / 10.0);
        out->ber = comms_ber_eval(in->mod, out->ebn0_lin);
    }

    out->esn0_db = out->ebn0_db + 10.0 * log10((double)k_bits);

    if (sheet_out != NULL) {
        calc_sheet_init(sheet_out,
                        mod_name,
                        "Coherent/non-coherent AWGN channel; Gray nearest-neighbor mapping for square M-QAM.");
        char gbuf[64];
        snprintf(gbuf, sizeof(gbuf), "M = %d (%d b/sym)", (int)m_ord, (int)k_bits);
        calc_sheet_add_given(sheet_out, "M", gbuf);
        if (!in->solve_ebn0) {
            snprintf(gbuf, sizeof(gbuf), "%.3f dB", in->ebn0_db);
            calc_sheet_add_given(sheet_out, "Eb/N0", gbuf);
        } else {
            snprintf(gbuf, sizeof(gbuf), "%.3e", in->target_ber);
            calc_sheet_add_given(sheet_out, "Target Pb", gbuf);
        }

        char sub[CALC_TEXT_MAX];
        char res[64];
        snprintf(sub, sizeof(sub), "10^(%.3f / 10) = %.4g,  Es/N0 = %.2f dB",
                 out->ebn0_db, out->ebn0_lin, out->esn0_db);
        snprintf(res, sizeof(res), "%.2f dB", out->ebn0_db);
        calc_sheet_add_step(sheet_out,
                            in->solve_ebn0 ? "Required Eb/N0 (Bisection)" : "Linear Eb/N0 & Symbol Es/N0",
                            "frac{E_s}{N_0} = (log_2 M) frac{E_b}{N_0}",
                            sub, out->ebn0_db, res, "dB");

        snprintf(sub, sizeof(sub), "Evaluated at Eb/N0 = %.4g (%.2f dB)",
                 out->ebn0_lin, out->ebn0_db);
        snprintf(res, sizeof(res), "%.3e", out->ber);
        calc_sheet_add_step(sheet_out, "AWGN Bit Error Probability",
                            ber_formula, sub, out->ber, res, "");
    }

    return RATA_OK;
}

static double eval_pulse_sample(RataPulseShape shape, double t, double amp, double dur) {
    if (t < 0.0 || t > dur) {
        return 0.0;
    }
    switch (shape) {
        case PULSE_RECT:
            return amp;
        case PULSE_HALF_SINE:
            return amp * sin(RATA_PI * t / dur);
        case PULSE_TRIANGULAR:
            return amp * (1.0 - (2.0 * fabs(t - 0.5 * dur)) / dur);
        case PULSE_RAISED_COSINE: {
            double s = sin(RATA_PI * t / dur);
            return amp * s * s;
        }
        default:
            return 0.0;
    }
}

RataStatus comms_solve_matched_filter(const RataMatchedFilterInput *in,
                                      RataMatchedFilterResult *out,
                                      RataCalcSheet *sheet_out) {
    if (in == NULL || out == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    if (!isfinite(in->amp_v) || !isfinite(in->duration_s) || !isfinite(in->n0_w_hz)) {
        return RATA_ERR_INVALID_ARG;
    }
    if (in->amp_v <= 0.0 || in->duration_s <= 0.0 || in->n0_w_hz <= 0.0) {
        return RATA_ERR_RANGE;
    }

    double a2t = in->amp_v * in->amp_v * in->duration_s;
    double es = 0.0;
    const char *es_formula = "E_s = A^2 T";
    const char *shape_name = "Rectangular Pulse";

    switch (in->shape) {
        case PULSE_RECT:
            es = a2t;
            es_formula = "E_s = \\int_0^T A^2 dt = A^2 T";
            shape_name = "Rectangular Pulse";
            break;
        case PULSE_HALF_SINE:
            es = 0.5 * a2t;
            es_formula = "E_s = \\int_0^T A^2 sin^2(frac{\\pi t}{T}) dt = frac{A^2 T}{2}";
            shape_name = "Half-Sine Pulse";
            break;
        case PULSE_TRIANGULAR:
            es = a2t / 3.0;
            es_formula = "E_s = \\int_0^T s^2(t) dt = frac{A^2 T}{3}";
            shape_name = "Triangular Pulse";
            break;
        case PULSE_RAISED_COSINE:
            es = 0.375 * a2t;
            es_formula = "E_s = \\int_0^T A^2 sin^4(frac{\\pi t}{T}) dt = frac{3}{8} A^2 T";
            shape_name = "Raised-Cosine Pulse";
            break;
        default:
            return RATA_ERR_INVALID_ARG;
    }

    memset(out, 0, sizeof(*out));
    out->energy_es = es;
    out->peak_sample_y = es;
    out->noise_var_y = 0.5 * in->n0_w_hz * es;
    out->snr_max_lin = (2.0 * es) / in->n0_w_hz;
    out->snr_max_db = 10.0 * log10(out->snr_max_lin);

    if (sheet_out != NULL) {
        calc_sheet_init(sheet_out,
                        "Optimal AWGN Matched Filter",
                        "Two-sided AWGN PSD Sn(f) = N0/2; causal matched filter sampled at t = T.");
        calc_sheet_add_given(sheet_out, "Pulse", shape_name);
        calc_sheet_add_given_si(sheet_out, "A", in->amp_v, "V");
        calc_sheet_add_given_si(sheet_out, "T", in->duration_s, "s");
        calc_sheet_add_given_si(sheet_out, "N_0", in->n0_w_hz, "W/Hz");

        char sub[CALC_TEXT_MAX];
        char res[64];
        char t_s[48], es_s[48];
        calc_format_si(in->duration_s, "s", t_s, sizeof(t_s));

        snprintf(sub, sizeof(sub), "A = %.4g V, T = %s", in->amp_v, t_s);
        calc_sheet_add_step_si(sheet_out, "Pulse Symbol Energy (Es)",
                               es_formula, sub, out->energy_es, "V^2*s");

        calc_format_si(out->energy_es, "V^2*s", es_s, sizeof(es_s));
        snprintf(sub, sizeof(sub), "Causal h_opt(t) = s(T - t); peak y(T) = %s", es_s);
        calc_sheet_add_step_si(sheet_out, "Matched Filter & Peak Sample",
                               "h_{opt}(t) = s(T - t),   y(T) = E_s",
                               sub, out->peak_sample_y, "V^2*s");

        snprintf(sub, sizeof(sub), "sigma_y^2 = N0*Es/2 = %.3e; 2 * %.4g / %.3e = %.4g",
                 out->noise_var_y, out->energy_es, in->n0_w_hz, out->snr_max_lin);
        snprintf(res, sizeof(res), "%.2f dB", out->snr_max_db);
        calc_sheet_add_step(sheet_out, "Maximum Output SNR at t = T",
                            "SNR_{max} = frac{y^2(T)}{\\sigma_y^2} = frac{2 E_s}{N_0}",
                            sub, out->snr_max_db, res, "dB");
    }

    return RATA_OK;
}

RataStatus comms_matched_filter_curves(const RataMatchedFilterInput *in,
                                       size_t n_points,
                                       double *t_out,
                                       double *s_out,
                                       double *h_out,
                                       double *y_out) {
    if (in == NULL || t_out == NULL || s_out == NULL || h_out == NULL ||
        y_out == NULL || n_points < 3u) {
        return RATA_ERR_INVALID_ARG;
    }
    RataMatchedFilterResult res;
    RataStatus st = comms_solve_matched_filter(in, &res, NULL);
    if (st != RATA_OK) {
        return st;
    }

    double dur = in->duration_s;
    double dt = (2.0 * dur) / (double)(n_points - 1u);

    for (size_t i = 0u; i < n_points; ++i) {
        double t = (double)i * dt;
        t_out[i] = t;
        s_out[i] = eval_pulse_sample(in->shape, t, in->amp_v, dur);
        h_out[i] = eval_pulse_sample(in->shape, dur - t, in->amp_v, dur);

        /* Overlap of s(tau) on [0, T] and h_opt(t - tau) = s(tau - t + T) on [t - T, t]. */
        double tau_lo = (t > dur) ? (t - dur) : 0.0;
        double tau_hi = (t < dur) ? t : dur;
        if (tau_hi <= tau_lo + 1.0e-15 * dur) {
            y_out[i] = 0.0;
        } else {
            /* 128-panel composite Simpson's rule (exact on piecewise quadratics, O(h^4) smooth). */
            const size_t q_panels = 128u;
            double hq = (tau_hi - tau_lo) / (double)q_panels;
            double acc = 0.0;
            for (size_t q = 0u; q <= q_panels; ++q) {
                double tau = tau_lo + (double)q * hq;
                double sv = eval_pulse_sample(in->shape, tau, in->amp_v, dur);
                double hv = eval_pulse_sample(in->shape, tau - t + dur, in->amp_v, dur);
                double w = 1.0;
                if (q > 0u && q < q_panels) {
                    w = ((q & 1u) != 0u) ? 4.0 : 2.0;
                }
                acc += w * sv * hv;
            }
            y_out[i] = acc * (hq / 3.0);
        }
    }
    return RATA_OK;
}

RataStatus comms_solve_shannon(const RataShannonInput *in,
                               RataShannonResult *out,
                               RataCalcSheet *sheet_out) {
    if (in == NULL || out == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    out->shannon_limit_db = 10.0 * log10(RATA_LN2); /* -1.591745... dB */

    double bw = in->bw_hz;
    double snr_lin = 0.0;
    double snr_db = in->snr_db;
    double cap = in->capacity_bps;

    switch (in->mode) {
        case SHANNON_SOLVE_C:
            if (!isfinite(bw) || bw <= 0.0 || !isfinite(snr_db) || snr_db < -100.0 || snr_db > 200.0) {
                return RATA_ERR_RANGE;
            }
            snr_lin = pow(10.0, snr_db / 10.0);
            cap = bw * (log1p(snr_lin) / RATA_LN2);
            break;

        case SHANNON_SOLVE_SNR:
            if (!isfinite(bw) || bw <= 0.0 || !isfinite(cap) || cap <= 0.0) {
                return RATA_ERR_RANGE;
            }
            if ((cap / bw) > 512.0) {
                return RATA_ERR_RANGE;
            }
            snr_lin = expm1((cap / bw) * RATA_LN2);
            if (snr_lin <= 0.0 || !isfinite(snr_lin)) {
                return RATA_ERR_RANGE;
            }
            snr_db = 10.0 * log10(snr_lin);
            break;

        case SHANNON_SOLVE_BW:
            if (!isfinite(cap) || cap <= 0.0 || !isfinite(snr_db) || snr_db < -100.0 || snr_db > 200.0) {
                return RATA_ERR_RANGE;
            }
            snr_lin = pow(10.0, snr_db / 10.0);
            bw = cap / (log1p(snr_lin) / RATA_LN2);
            if (bw <= 0.0 || !isfinite(bw)) {
                return RATA_ERR_RANGE;
            }
            break;

        default:
            return RATA_ERR_INVALID_ARG;
    }

    double rb = (isfinite(in->rb_bps) && in->rb_bps > 0.0) ? in->rb_bps : cap;
    double eta_max = cap / bw;
    double eta_op = rb / bw;
    if (eta_op > 512.0) {
        return RATA_ERR_RANGE;
    }

    double ebn0_min_lin = (eta_op > 1.0e-8)
                              ? (expm1(eta_op * RATA_LN2) / eta_op)
                              : RATA_LN2 * (1.0 + 0.5 * eta_op * RATA_LN2);
    double ebn0_act_lin = snr_lin / eta_op;

    out->bw_hz = bw;
    out->snr_lin = snr_lin;
    out->snr_db = snr_db;
    out->capacity_bps = cap;
    out->eta_max_bps_hz = eta_max;
    out->eta_op_bps_hz = eta_op;
    out->ebn0_min_lin = ebn0_min_lin;
    out->ebn0_min_db = 10.0 * log10(ebn0_min_lin);
    out->ebn0_actual_db = 10.0 * log10(ebn0_act_lin);
    out->reliable = (rb <= cap * (1.0 + 1.0e-12));

    if (sheet_out != NULL) {
        calc_sheet_init(sheet_out,
                        "Shannon-Hartley Capacity Derivation",
                        out->reliable
                            ? "Bandlimited real AWGN channel: Rb <= C (arbitrarily low BER achievable)."
                            : "WARNING: Rb > C exceeds Shannon capacity (reliable error-free coding impossible).");
        char gbuf[64];
        if (in->mode != SHANNON_SOLVE_BW) {
            calc_sheet_add_given_si(sheet_out, "B", bw, "Hz");
        }
        if (in->mode != SHANNON_SOLVE_SNR) {
            snprintf(gbuf, sizeof(gbuf), "%.2f dB", snr_db);
            calc_sheet_add_given(sheet_out, "SNR", gbuf);
        }
        if (in->mode != SHANNON_SOLVE_C) {
            calc_sheet_add_given_si(sheet_out, "C", cap, "b/s");
        }
        calc_sheet_add_given_si(sheet_out, "R_b", rb, "b/s");

        char sub[CALC_TEXT_MAX];
        char res[64];
        char bw_s[48], cap_s[48], rb_s[48];
        calc_format_si(bw, "Hz", bw_s, sizeof(bw_s));
        calc_format_si(cap, "b/s", cap_s, sizeof(cap_s));
        calc_format_si(rb, "b/s", rb_s, sizeof(rb_s));

        if (in->mode == SHANNON_SOLVE_C) {
            snprintf(sub, sizeof(sub), "%s * log2(1 + %.4g)", bw_s, snr_lin);
            calc_sheet_add_step_si(sheet_out, "Channel Capacity (C)",
                                   "C = B log_2(1 + SNR)", sub, cap, "b/s");
        } else if (in->mode == SHANNON_SOLVE_SNR) {
            snprintf(sub, sizeof(sub), "2^(%s / %s) - 1 = %.4g", cap_s, bw_s, snr_lin);
            snprintf(res, sizeof(res), "%.2f dB", snr_db);
            calc_sheet_add_step(sheet_out, "Required Channel SNR",
                                "SNR = 2^{C / B} - 1", sub, snr_db, res, "dB");
        } else {
            snprintf(sub, sizeof(sub), "%s / log2(1 + %.4g)", cap_s, snr_lin);
            calc_sheet_add_step_si(sheet_out, "Required Channel Bandwidth (B)",
                                   "B = frac{C}{log_2(1 + SNR)}", sub, bw, "Hz");
        }

        snprintf(sub, sizeof(sub), "%s / %s (capacity max C/B = %.3g b/s/Hz)",
                 rb_s, bw_s, eta_max);
        snprintf(res, sizeof(res), "%.3g b/s/Hz", eta_op);
        calc_sheet_add_step(sheet_out, "Operating Spectral Efficiency",
                            "\\eta = frac{R_b}{B}", sub, eta_op, res, "b/s/Hz");

        snprintf(sub, sizeof(sub), "(2^%.3g - 1) / %.3g = %.4g (actual = %.2f dB)",
                 eta_op, eta_op, ebn0_min_lin, out->ebn0_actual_db);
        snprintf(res, sizeof(res), "%.2f dB", out->ebn0_min_db);
        calc_sheet_add_step(sheet_out, "Minimum Required Eb/N0",
                            "(frac{E_b}{N_0})_{min} = frac{2^{\\eta} - 1}{\\eta}",
                            sub, out->ebn0_min_db, res, "dB");

        snprintf(sub, sizeof(sub), "10 * log10(ln 2) as eta -> 0 (%s)",
                 out->reliable ? "Rb <= C: Reliable" : "Rb > C: Above Capacity!");
        snprintf(res, sizeof(res), "%.4f dB", out->shannon_limit_db);
        calc_sheet_add_step(sheet_out, "Ultimate Wideband Shannon Limit",
                            "lim_{\\eta \\to 0} frac{2^{\\eta} - 1}{\\eta} = ln(2)",
                            sub, out->shannon_limit_db, res, "dB");
    }

    return RATA_OK;
}
