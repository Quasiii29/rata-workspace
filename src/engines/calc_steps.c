#include "engines/calc_steps.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "engines/expr.h"

static void copy_str(char *dst, size_t cap, const char *src) {
    if (dst == NULL || cap == 0u) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    snprintf(dst, cap, "%s", src);
}

void calc_format_si(double val, const char *unit, char *buf, size_t buf_cap) {
    if (buf == NULL || buf_cap == 0u) {
        return;
    }
    const char *u = (unit != NULL) ? unit : "";
    bool has_u = (u[0] != '\0');

    if (isnan(val)) {
        snprintf(buf, buf_cap, "NaN");
        return;
    }
    if (!isfinite(val)) {
        snprintf(buf, buf_cap, "%sInf", (val < 0.0) ? "-" : "+");
        return;
    }
    double av = fabs(val);
    if (av == 0.0) {
        if (has_u) {
            snprintf(buf, buf_cap, "0 %s", u);
        } else {
            snprintf(buf, buf_cap, "0");
        }
        return;
    }

    /* Outside femto..tera range [1e-15, 1e15), use clean scientific notation. */
    if (av < 0.9995e-15 || av >= 0.9995e15) {
        if (has_u) {
            snprintf(buf, buf_cap, "%.4g %s", val, u);
        } else {
            snprintf(buf, buf_cap, "%.4g", val);
        }
        return;
    }

    typedef struct SiPrefix {
        int exp3;
        const char *sym;
    } SiPrefix;
    static const SiPrefix table[] = {
        {-15, "f"}, {-12, "p"}, {-9, "n"}, {-6, "u"}, {-3, "m"},
        {  0, ""},  {  3, "k"}, { 6, "M"}, { 9, "G"}, {12, "T"}
    };

    int exp3 = (int)floor(log10(av) / 3.0) * 3;
    if (exp3 < -15) {
        exp3 = -15;
    } else if (exp3 > 12) {
        exp3 = 12;
    }
    double scaled = val / pow(10.0, (double)exp3);
    if (fabs(scaled) >= 999.95 && exp3 < 12) {
        exp3 += 3;
        scaled /= 1000.0;
    }
    /* Clean tiny -0.0 artifacts. */
    if (fabs(scaled) < 1.0e-15) {
        scaled = 0.0;
    }

    const char *pfx = "";
    size_t n_pfx = sizeof(table) / sizeof(table[0]);
    for (size_t i = 0u; i < n_pfx; ++i) {
        if (table[i].exp3 == exp3) {
            pfx = table[i].sym;
            break;
        }
    }

    if (has_u) {
        snprintf(buf, buf_cap, "%.4g %s%s", scaled, pfx, u);
    } else if (pfx[0] != '\0') {
        snprintf(buf, buf_cap, "%.4g %s", scaled, pfx);
    } else {
        snprintf(buf, buf_cap, "%.4g", scaled);
    }
}

void calc_sheet_init(RataCalcSheet *sheet, const char *heading, const char *assumption) {
    if (sheet == NULL) {
        return;
    }
    memset(sheet, 0, sizeof(*sheet));
    copy_str(sheet->heading, sizeof(sheet->heading), heading);
    copy_str(sheet->assumption, sizeof(sheet->assumption), assumption);
}

RataStatus calc_sheet_add_given(RataCalcSheet *sheet, const char *symbol, const char *value_str) {
    if (sheet == NULL || symbol == NULL || value_str == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    if (sheet->given_count >= CALC_SHEET_MAX_GIVENS) {
        return RATA_ERR_OUT_OF_MEMORY;
    }
    RataCalcGiven *g = &sheet->givens[sheet->given_count++];
    copy_str(g->symbol, sizeof(g->symbol), symbol);
    copy_str(g->value_str, sizeof(g->value_str), value_str);
    return RATA_OK;
}

RataStatus calc_sheet_add_given_si(RataCalcSheet *sheet,
                                   const char *symbol,
                                   double val,
                                   const char *unit) {
    char vbuf[64];
    calc_format_si(val, unit, vbuf, sizeof(vbuf));
    return calc_sheet_add_given(sheet, symbol, vbuf);
}

RataStatus calc_sheet_add_step(RataCalcSheet *sheet,
                               const char *title,
                               const char *formula,
                               const char *subst,
                               double result_val,
                               const char *result_str,
                               const char *unit) {
    if (sheet == NULL || title == NULL || formula == NULL || subst == NULL || result_str == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    if (sheet->step_count >= CALC_SHEET_MAX_STEPS) {
        return RATA_ERR_OUT_OF_MEMORY;
    }
    RataCalcStep *s = &sheet->steps[sheet->step_count++];
    copy_str(s->title, sizeof(s->title), title);
    copy_str(s->formula, sizeof(s->formula), formula);
    copy_str(s->subst, sizeof(s->subst), subst);
    copy_str(s->result_str, sizeof(s->result_str), result_str);
    s->result_val = result_val;
    copy_str(s->unit, sizeof(s->unit), unit);
    return RATA_OK;
}

RataStatus calc_sheet_add_step_si(RataCalcSheet *sheet,
                                  const char *title,
                                  const char *formula,
                                  const char *subst,
                                  double result_val,
                                  const char *unit) {
    char rbuf[64];
    calc_format_si(result_val, unit, rbuf, sizeof(rbuf));
    return calc_sheet_add_step(sheet, title, formula, subst, result_val, rbuf, unit);
}

static bool is_valid_ident(const char *s, size_t len) {
    if (len == 0u || len >= CALC_IDENT_MAX) {
        return false;
    }
    unsigned char c0 = (unsigned char)s[0];
    if (!isalpha(c0) && c0 != '_') {
        return false;
    }
    for (size_t i = 1u; i < len; ++i) {
        unsigned char ch = (unsigned char)s[i];
        if (!isalnum(ch) && ch != '_') {
            return false;
        }
    }
    return true;
}

static bool is_reserved_constant(const char *ident) {
    return (strcmp(ident, "pi") == 0 ||
            strcmp(ident, "PI") == 0 ||
            strcmp(ident, "e") == 0);
}

static RataStatus bind_var(RataCalcNotebook *nb, const char *name, double val, bool is_user) {
    for (size_t i = 0u; i < nb->var_count; ++i) {
        if (strcmp(nb->vars[i].name, name) == 0) {
            nb->vars[i].value = val;
            nb->vars[i].is_user = is_user;
            return RATA_OK;
        }
    }
    if (nb->var_count >= CALC_NOTEBOOK_MAX_VARS) {
        return RATA_ERR_OUT_OF_MEMORY;
    }
    RataCalcVarBinding *v = &nb->vars[nb->var_count++];
    copy_str(v->name, sizeof(v->name), name);
    v->value = val;
    v->is_user = is_user;
    return RATA_OK;
}

static void trim_span(const char *s, size_t start, size_t end, size_t *out_s, size_t *out_e) {
    while (start < end && isspace((unsigned char)s[start])) {
        start++;
    }
    while (end > start && isspace((unsigned char)s[end - 1u])) {
        end--;
    }
    *out_s = start;
    *out_e = end;
}

/* Finds standalone assignment '=' (ignoring '==', '!=', '<=', '>='). Returns true if found. */
static bool find_assignment_eq(const char *s, size_t start, size_t end, size_t *eq_pos_out) {
    for (size_t i = start; i < end; ++i) {
        if (s[i] == '=') {
            char prev = (i > start) ? s[i - 1u] : '\0';
            char next = (i + 1u < end) ? s[i + 1u] : '\0';
            if (prev == '=' || prev == '!' || prev == '<' || prev == '>' || next == '=') {
                continue;
            }
            *eq_pos_out = i;
            return true;
        }
    }
    return false;
}

RataStatus calc_eval_notebook(const char *src,
                              size_t len,
                              RataCalcNotebook *out,
                              RataArena *scratch) {
    if (src == NULL || out == NULL || scratch == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    /* Pre-bind exact 2019 SI physical constants (user scripts may override e.g. c = 100e-12). */
    (void)bind_var(out, "c", CALC_SI_C, false);
    (void)bind_var(out, "k_B", CALC_SI_KB, false);
    (void)bind_var(out, "q_e", CALC_SI_QE, false);
    (void)bind_var(out, "eta0", CALC_SI_ETA0, false);
    (void)bind_var(out, "T0", CALC_SI_T0, false);

    size_t pos = 0u;
    size_t line_no = 0u;

    while (pos < len) {
        line_no++;
        size_t line_start = pos;
        while (pos < len && src[pos] != '\n') {
            pos++;
        }
        size_t line_end = pos;
        if (pos < len && src[pos] == '\n') {
            pos++;
        }
        if (line_end > line_start && src[line_end - 1u] == '\r') {
            line_end--;
        }

        /* Strip '#' and '//' line comments BEFORE splitting on ';'. */
        size_t code_end = line_end;
        for (size_t i = line_start; i < line_end; ++i) {
            if (src[i] == '#') {
                code_end = i;
                break;
            }
            if (src[i] == '/' && (i + 1u < line_end) && src[i + 1u] == '/') {
                code_end = i;
                break;
            }
        }

        /* Split remaining line on ';'. */
        size_t seg = line_start;
        while (seg < code_end) {
            size_t semi = seg;
            while (semi < code_end && src[semi] != ';') {
                semi++;
            }
            size_t st_s = 0u;
            size_t st_e = 0u;
            trim_span(src, seg, semi, &st_s, &st_e);
            seg = (semi < code_end) ? (semi + 1u) : code_end;

            if (st_s >= st_e) {
                continue;
            }

            char target_ident[CALC_IDENT_MAX];
            bool has_assign = false;
            size_t expr_s = st_s;
            size_t expr_e = st_e;
            size_t eq_idx = 0u;

            if (find_assignment_eq(src, st_s, st_e, &eq_idx)) {
                size_t lhs_s = 0u;
                size_t lhs_e = 0u;
                trim_span(src, st_s, eq_idx, &lhs_s, &lhs_e);
                size_t lhs_len = lhs_e - lhs_s;
                if (!is_valid_ident(src + lhs_s, lhs_len)) {
                    out->err_line = line_no;
                    snprintf(out->err_msg, sizeof(out->err_msg),
                             "invalid variable name before '='");
                    return RATA_ERR_PARSE;
                }
                memcpy(target_ident, src + lhs_s, lhs_len);
                target_ident[lhs_len] = '\0';

                if (is_reserved_constant(target_ident)) {
                    out->err_line = line_no;
                    snprintf(out->err_msg, sizeof(out->err_msg),
                             "cannot reassign reserved constant '%s'", target_ident);
                    return RATA_ERR_PARSE;
                }

                trim_span(src, eq_idx + 1u, st_e, &expr_s, &expr_e);
                if (expr_s >= expr_e) {
                    out->err_line = line_no;
                    snprintf(out->err_msg, sizeof(out->err_msg),
                             "missing expression after '='");
                    return RATA_ERR_PARSE;
                }
                has_assign = true;
            } else {
                copy_str(target_ident, sizeof(target_ident), "ans");
            }

            if (out->result_count >= CALC_NOTEBOOK_MAX_LINES) {
                out->err_line = line_no;
                snprintf(out->err_msg, sizeof(out->err_msg),
                         "maximum statement count (%u) exceeded",
                         (unsigned)CALC_NOTEBOOK_MAX_LINES);
                return RATA_ERR_OUT_OF_MEMORY;
            }

            size_t mark = rata_arena_mark(scratch);
            RataExpr expr;
            RataExprError eerr;
            memset(&eerr, 0, sizeof(eerr));
            RataStatus st = expr_parse(src + expr_s, expr_e - expr_s, &expr, &eerr, scratch);
            if (st != RATA_OK) {
                rata_arena_restore(scratch, mark);
                out->err_line = line_no;
                snprintf(out->err_msg, sizeof(out->err_msg), "%s", eerr.message);
                return st;
            }

            RataExprVar eval_vars[CALC_NOTEBOOK_MAX_VARS + 1u];
            size_t n_eval = 0u;
            for (size_t v = 0u; v < out->var_count; ++v) {
                eval_vars[n_eval].name = out->vars[v].name;
                eval_vars[n_eval].value = out->vars[v].value;
                n_eval++;
            }
            if (out->has_value) {
                eval_vars[n_eval].name = "ans";
                eval_vars[n_eval].value = out->last_value;
                n_eval++;
            }

            double val = 0.0;
            st = expr_eval(&expr, eval_vars, n_eval, &val);
            rata_arena_restore(scratch, mark);
            if (st != RATA_OK) {
                out->err_line = line_no;
                snprintf(out->err_msg, sizeof(out->err_msg), "%s",
                         (st == RATA_ERR_PARSE)
                             ? "unknown variable in expression"
                             : rata_status_str(st));
                return st;
            }

            if (has_assign) {
                st = bind_var(out, target_ident, val, true);
                if (st != RATA_OK) {
                    out->err_line = line_no;
                    snprintf(out->err_msg, sizeof(out->err_msg),
                             "variable limit (%u) reached",
                             (unsigned)CALC_NOTEBOOK_MAX_VARS);
                    return st;
                }
            }

            RataCalcLineResult *lr = &out->results[out->result_count++];
            lr->line_no = line_no;
            copy_str(lr->lhs, sizeof(lr->lhs), target_ident);
            size_t copy_len = expr_e - expr_s;
            if (copy_len >= sizeof(lr->expr_text)) {
                copy_len = sizeof(lr->expr_text) - 1u;
            }
            memcpy(lr->expr_text, src + expr_s, copy_len);
            lr->expr_text[copy_len] = '\0';
            lr->value = val;
            calc_format_si(val, "", lr->formatted, sizeof(lr->formatted));

            out->last_value = val;
            out->has_value = true;
        }
    }

    if (!out->has_value) {
        out->err_line = 1u;
        snprintf(out->err_msg, sizeof(out->err_msg), "notebook has no expressions");
        return RATA_ERR_PARSE;
    }
    return RATA_OK;
}

RataStatus calc_eval_notebook_cstr(const char *src,
                                   RataCalcNotebook *out,
                                   RataArena *scratch) {
    if (src == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    return calc_eval_notebook(src, strlen(src), out, scratch);
}

RataStatus calc_solve_rf_noise(const RataRfNoiseInput *in,
                               RataRfNoiseResult *out,
                               RataCalcSheet *sheet_out) {
    if (in == NULL || out == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    if (!isfinite(in->signal_level) || !isfinite(in->r_ohm) || !isfinite(in->temp_k) ||
        !isfinite(in->bw_hz) || !isfinite(in->nf_db) || !isfinite(in->bit_rate_bps)) {
        return RATA_ERR_INVALID_ARG;
    }
    if (in->r_ohm <= 0.0 || in->temp_k <= 0.0 || in->bw_hz <= 0.0 ||
        in->nf_db < 0.0 || in->bit_rate_bps <= 0.0) {
        return RATA_ERR_RANGE;
    }

    memset(out, 0, sizeof(*out));
    double p_w = 0.0;
    switch (in->power_unit) {
        case RF_UNIT_DBM:
            p_w = pow(10.0, (in->signal_level - 30.0) / 10.0);
            break;
        case RF_UNIT_DBW:
            p_w = pow(10.0, in->signal_level / 10.0);
            break;
        case RF_UNIT_WATTS:
            if (in->signal_level <= 0.0) {
                return RATA_ERR_RANGE;
            }
            p_w = in->signal_level;
            break;
        case RF_UNIT_VRMS:
            if (in->signal_level <= 0.0) {
                return RATA_ERR_RANGE;
            }
            p_w = (in->signal_level * in->signal_level) / in->r_ohm;
            break;
        case RF_UNIT_VPK:
            if (in->signal_level <= 0.0) {
                return RATA_ERR_RANGE;
            }
            p_w = (in->signal_level * in->signal_level) / (2.0 * in->r_ohm);
            break;
        default:
            return RATA_ERR_INVALID_ARG;
    }
    if (!isfinite(p_w) || p_w <= 0.0) {
        return RATA_ERR_RANGE;
    }

    out->p_watts = p_w;
    out->p_dbw = 10.0 * log10(p_w);
    out->p_dbm = out->p_dbw + 30.0;
    out->v_rms = sqrt(p_w * in->r_ohm);
    out->v_pk = out->v_rms * sqrt(2.0);

    out->noise_factor_lin = pow(10.0, in->nf_db / 10.0);
    out->te_kelvin = CALC_SI_T0 * (out->noise_factor_lin - 1.0);
    out->t_sys_kelvin = in->temp_k + out->te_kelvin;

    out->n0_source_w_hz = CALC_SI_KB * in->temp_k;
    out->n0_sys_w_hz = CALC_SI_KB * out->t_sys_kelvin;
    out->n0_sys_dbm_hz = 10.0 * log10(out->n0_sys_w_hz) + 30.0;

    out->noise_watts = out->n0_sys_w_hz * in->bw_hz;
    out->noise_dbm = 10.0 * log10(out->noise_watts) + 30.0;
    out->v_noise_rms = sqrt(out->noise_watts * in->r_ohm);

    out->snr_lin = out->p_watts / out->noise_watts;
    out->snr_db = out->p_dbm - out->noise_dbm;

    out->eb_n0_lin = out->p_watts / (out->n0_sys_w_hz * in->bit_rate_bps);
    out->eb_n0_db = 10.0 * log10(out->eb_n0_lin);

    if (!isfinite(out->snr_db) || !isfinite(out->eb_n0_db)) {
        return RATA_ERR_RANGE;
    }

    if (sheet_out != NULL) {
        calc_sheet_init(sheet_out,
                        "RF Power & Thermal Noise Derivation",
                        "Sinusoidal carrier across matched resistive load R; IEEE reference T0 = 290 K.");
        char gbuf[64];
        switch (in->power_unit) {
            case RF_UNIT_DBM:
                snprintf(gbuf, sizeof(gbuf), "%.4g dBm", in->signal_level);
                calc_sheet_add_given(sheet_out, "P_in", gbuf);
                break;
            case RF_UNIT_DBW:
                snprintf(gbuf, sizeof(gbuf), "%.4g dBW", in->signal_level);
                calc_sheet_add_given(sheet_out, "P_in", gbuf);
                break;
            case RF_UNIT_WATTS:
                calc_sheet_add_given_si(sheet_out, "P_in", in->signal_level, "W");
                break;
            case RF_UNIT_VRMS:
                calc_sheet_add_given_si(sheet_out, "V_rms", in->signal_level, "V");
                break;
            case RF_UNIT_VPK:
                calc_sheet_add_given_si(sheet_out, "V_pk", in->signal_level, "V");
                break;
        }
        calc_sheet_add_given_si(sheet_out, "R", in->r_ohm, "Ohm");
        snprintf(gbuf, sizeof(gbuf), "%.4g K", in->temp_k);
        calc_sheet_add_given(sheet_out, "T", gbuf);
        calc_sheet_add_given_si(sheet_out, "B", in->bw_hz, "Hz");
        snprintf(gbuf, sizeof(gbuf), "%.4g dB", in->nf_db);
        calc_sheet_add_given(sheet_out, "NF", gbuf);
        calc_sheet_add_given_si(sheet_out, "R_b", in->bit_rate_bps, "b/s");

        char sub[CALC_TEXT_MAX];
        char res[64];
        char pw_str[48];
        calc_format_si(out->p_watts, "W", pw_str, sizeof(pw_str));

        snprintf(sub, sizeof(sub), "%s = %.2f dBW = %.2f dBm",
                 pw_str, out->p_dbw, out->p_dbm);
        snprintf(res, sizeof(res), "%.2f dBm", out->p_dbm);
        calc_sheet_add_step(sheet_out, "Signal Power Level",
                            "P_{dBm} = 10 log_{10}(frac{P}{1 mW})",
                            sub, out->p_dbm, res, "dBm");

        char vpk_str[48];
        calc_format_si(out->v_pk, "V", vpk_str, sizeof(vpk_str));
        snprintf(sub, sizeof(sub), "sqrt(%s * %.4g Ohm), V_pk = %s",
                 pw_str, in->r_ohm, vpk_str);
        calc_sheet_add_step_si(sheet_out, "Matched RMS Voltage",
                               "V_{rms} = sqrt{P \\cdot R},   V_{pk} = sqrt{2} V_{rms}",
                               sub, out->v_rms, "V");

        snprintf(sub, sizeof(sub), "F = 10^(%.3g/10) = %.4g, Te = 290*(%.4g - 1) = %.4g K",
                 in->nf_db, out->noise_factor_lin, out->noise_factor_lin, out->te_kelvin);
        snprintf(res, sizeof(res), "%.4g K", out->t_sys_kelvin);
        calc_sheet_add_step(sheet_out, "Receiver Noise Temp (T_sys)",
                            "T_e = T_0 (F - 1),   T_{sys} = T + T_e",
                            sub, out->t_sys_kelvin, res, "K");

        snprintf(sub, sizeof(sub), "1.3806e-23 * %.4g K = %.3e W/Hz",
                 out->t_sys_kelvin, out->n0_sys_w_hz);
        snprintf(res, sizeof(res), "%.2f dBm/Hz", out->n0_sys_dbm_hz);
        calc_sheet_add_step(sheet_out, "System Noise PSD (N0)",
                            "N_0 = k_B T_{sys}",
                            sub, out->n0_sys_dbm_hz, res, "dBm/Hz");

        char bw_str[48];
        calc_format_si(in->bw_hz, "Hz", bw_str, sizeof(bw_str));
        snprintf(sub, sizeof(sub), "P_N = %.2f dBm (%s), %.2f - (%.2f) dB",
                 out->noise_dbm, bw_str, out->p_dbm, out->noise_dbm);
        snprintf(res, sizeof(res), "%.2f dB", out->snr_db);
        calc_sheet_add_step(sheet_out, "Output Signal-to-Noise Ratio",
                            "SNR = frac{P}{N_0 B}",
                            sub, out->snr_db, res, "dB");

        char rb_str[48];
        calc_format_si(in->bit_rate_bps, "b/s", rb_str, sizeof(rb_str));
        snprintf(sub, sizeof(sub), "SNR * (B / R_b) at R_b = %s (lin = %.4g)",
                 rb_str, out->eb_n0_lin);
        snprintf(res, sizeof(res), "%.2f dB", out->eb_n0_db);
        calc_sheet_add_step(sheet_out, "Bit Energy to Noise PSD",
                            "frac{E_b}{N_0} = frac{P}{N_0 R_b}",
                            sub, out->eb_n0_db, res, "dB");
    }

    return RATA_OK;
}
