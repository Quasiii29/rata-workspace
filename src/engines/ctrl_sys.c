#include "engines/ctrl_sys.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engines/dsp_lti.h"

const char *ctrl_stability_str(RataCtrlStability s) {
    switch (s) {
        case CTRL_STABLE:   return "Asymptotically Stable (All Re(p) < 0)";
        case CTRL_MARGINAL: return "Marginally Stable (Simple jw-axis poles)";
        case CTRL_UNSTABLE: return "Unstable (RHP or repeated jw-axis poles)";
        default:            return "Unknown";
    }
}

static void trim_asc(double *c, size_t *deg_io, double tol) {
    size_t d = *deg_io;
    while (d > 0u && fabs(c[d]) <= tol) {
        c[d] = 0.0;
        d--;
    }
    *deg_io = d;
}

static RataStatus finalize_tf_asc(const double *num_asc,
                                  size_t num_deg,
                                  const double *den_asc,
                                  size_t den_deg,
                                  RataCtrlTf *out) {
    if (out == NULL || num_asc == NULL || den_asc == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    if (num_deg > RATA_CTRL_MAX_ORDER || den_deg > RATA_CTRL_MAX_ORDER) {
        return RATA_ERR_RANGE;
    }

    double max_n = 0.0;
    double max_d = 0.0;
    for (size_t i = 0u; i <= num_deg; ++i) {
        if (!isfinite(num_asc[i])) {
            return RATA_ERR_RANGE;
        }
        if (fabs(num_asc[i]) > max_n) {
            max_n = fabs(num_asc[i]);
        }
    }
    for (size_t i = 0u; i <= den_deg; ++i) {
        if (!isfinite(den_asc[i])) {
            return RATA_ERR_RANGE;
        }
        if (fabs(den_asc[i]) > max_d) {
            max_d = fabs(den_asc[i]);
        }
    }

    memset(out, 0, sizeof(*out));
    memcpy(out->num, num_asc, (num_deg + 1u) * sizeof(double));
    memcpy(out->den, den_asc, (den_deg + 1u) * sizeof(double));
    out->num_deg = num_deg;
    out->den_deg = den_deg;

    trim_asc(out->num, &out->num_deg, (max_n > 0.0) ? (max_n * 1.0e-13) : 1.0e-15);
    trim_asc(out->den, &out->den_deg, (max_d > 0.0) ? (max_d * 1.0e-13) : 1.0e-15);

    double lead_d = out->den[out->den_deg];
    if (fabs(lead_d) <= 1.0e-15) {
        return RATA_ERR_DIV_ZERO;
    }

    double inv_d = 1.0 / lead_d;
    for (size_t i = 0u; i <= out->num_deg; ++i) {
        out->num[i] *= inv_d;
        if (fabs(out->num[i]) < 1.0e-16) {
            out->num[i] = 0.0;
        }
    }
    for (size_t i = 0u; i <= out->den_deg; ++i) {
        out->den[i] *= inv_d;
        if (fabs(out->den[i]) < 1.0e-16) {
            out->den[i] = 0.0;
        }
    }
    out->den[out->den_deg] = 1.0;
    trim_asc(out->num, &out->num_deg, 1.0e-15);
    return RATA_OK;
}

RataStatus ctrl_tf_from_descending(const double *num_desc,
                                   size_t num_len,
                                   const double *den_desc,
                                   size_t den_len,
                                   RataCtrlTf *out) {
    if (num_desc == NULL || den_desc == NULL || out == NULL || num_len == 0u || den_len == 0u) {
        return RATA_ERR_INVALID_ARG;
    }
    /* Skip leading zeros in descending arrays before checking order cap. */
    size_t ns = 0u;
    while (ns + 1u < num_len && fabs(num_desc[ns]) <= 1.0e-15) {
        ns++;
    }
    size_t ds = 0u;
    while (ds + 1u < den_len && fabs(den_desc[ds]) <= 1.0e-15) {
        ds++;
    }
    size_t nl = num_len - ns;
    size_t dl = den_len - ds;
    if (nl > RATA_CTRL_MAX_COEFFS || dl > RATA_CTRL_MAX_COEFFS) {
        return RATA_ERR_RANGE;
    }

    double n_asc[RATA_CTRL_MAX_COEFFS];
    double d_asc[RATA_CTRL_MAX_COEFFS];
    for (size_t i = 0u; i < nl; ++i) {
        n_asc[i] = num_desc[ns + nl - 1u - i];
    }
    for (size_t i = 0u; i < dl; ++i) {
        d_asc[i] = den_desc[ds + dl - 1u - i];
    }
    return finalize_tf_asc(n_asc, nl - 1u, d_asc, dl - 1u, out);
}

RataStatus ctrl_tf_from_polys(const RataPoly *num, const RataPoly *den, RataCtrlTf *out) {
    if (num == NULL || den == NULL || num->coeffs == NULL || den->coeffs == NULL || out == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    return finalize_tf_asc(num->coeffs, num->deg, den->coeffs, den->deg, out);
}

RataStatus ctrl_tf_to_polys(const RataCtrlTf *tf,
                            RataPoly *num_out,
                            RataPoly *den_out,
                            RataArena *arena) {
    if (tf == NULL || num_out == NULL || den_out == NULL || arena == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    RataStatus st = poly_alloc(num_out, tf->num_deg + 1u, arena);
    if (st != RATA_OK) {
        return st;
    }
    st = poly_alloc(den_out, tf->den_deg + 1u, arena);
    if (st != RATA_OK) {
        return st;
    }
    num_out->deg = tf->num_deg;
    den_out->deg = tf->den_deg;
    memcpy(num_out->coeffs, tf->num, (tf->num_deg + 1u) * sizeof(double));
    memcpy(den_out->coeffs, tf->den, (tf->den_deg + 1u) * sizeof(double));
    return RATA_OK;
}

RataStatus ctrl_tf_parse_descending(const char *num_str,
                                    const char *den_str,
                                    RataCtrlTf *out) {
    if (num_str == NULL || den_str == NULL || out == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    double nb[RATA_CTRL_MAX_COEFFS];
    double db[RATA_CTRL_MAX_COEFFS];
    size_t nn = 0u;
    size_t nd = 0u;
    RataStatus st = dsp_parse_coeff_list(num_str, nb, RATA_CTRL_MAX_COEFFS, &nn);
    if (st != RATA_OK) {
        return st;
    }
    st = dsp_parse_coeff_list(den_str, db, RATA_CTRL_MAX_COEFFS, &nd);
    if (st != RATA_OK) {
        return st;
    }
    return ctrl_tf_from_descending(nb, nn, db, nd, out);
}

void ctrl_format_poly_s(const double *asc, size_t deg, char *buf, size_t buf_cap) {
    if (buf == NULL || buf_cap == 0u) {
        return;
    }
    if (asc == NULL) {
        snprintf(buf, buf_cap, "0");
        return;
    }
    size_t pos = 0u;
    bool first = true;
    for (size_t k = deg + 1u; k > 0u; --k) {
        size_t p = k - 1u;
        double c = asc[p];
        if (fabs(c) <= 1.0e-12 && !(deg == 0u && p == 0u)) {
            continue;
        }
        double ac = fabs(c);
        const char *sep = "";
        if (!first) {
            sep = (c < 0.0) ? " - " : " + ";
        } else if (c < 0.0) {
            sep = "-";
        }
        int n = 0;
        if (p == 0u) {
            n = snprintf(buf + pos, buf_cap - pos, "%s%.4g", sep, (deg == 0u && first) ? fabs(c) : ac);
        } else if (fabs(ac - 1.0) <= 1.0e-10) {
            if (p == 1u) {
                n = snprintf(buf + pos, buf_cap - pos, "%ss", sep);
            } else {
                n = snprintf(buf + pos, buf_cap - pos, "%ss^%zu", sep, p);
            }
        } else {
            if (p == 1u) {
                n = snprintf(buf + pos, buf_cap - pos, "%s%.4g s", sep, ac);
            } else {
                n = snprintf(buf + pos, buf_cap - pos, "%s%.4g s^%zu", sep, ac, p);
            }
        }
        if (n < 0 || pos + (size_t)n >= buf_cap - 1u) {
            break;
        }
        pos += (size_t)n;
        first = false;
    }
    if (first) {
        snprintf(buf, buf_cap, "0");
    }
}

static RataStatus parse_single_cplx(const char *tok, size_t len, cplx *out) {
    /* Strip internal whitespace so "-1 + 3j" becomes "-1+3j". */
    char clean[64];
    size_t cl = 0u;
    for (size_t i = 0u; i < len; ++i) {
        if (!isspace((unsigned char)tok[i])) {
            if (cl + 1u >= sizeof(clean)) {
                return RATA_ERR_PARSE;
            }
            clean[cl++] = tok[i];
        }
    }
    clean[cl] = '\0';
    if (cl == 0u) {
        return RATA_ERR_PARSE;
    }

    char last = clean[cl - 1u];
    if (last != 'j' && last != 'J' && last != 'i' && last != 'I') {
        char *endp = NULL;
        double re = strtod(clean, &endp);
        if (endp == clean || *endp != '\0' || !isfinite(re)) {
            return RATA_ERR_PARSE;
        }
        *out = cplx_make(re, 0.0);
        return RATA_OK;
    }

    clean[cl - 1u] = '\0';
    size_t blen = cl - 1u;
    if (blen == 0u || (blen == 1u && clean[0] == '+')) {
        *out = cplx_make(0.0, 1.0);
        return RATA_OK;
    }
    if (blen == 1u && clean[0] == '-') {
        *out = cplx_make(0.0, -1.0);
        return RATA_OK;
    }

    /* Find split '+' or '-' separating real and imaginary parts (not after 'e'/'E' or index 0). */
    size_t split = 0u;
    for (size_t i = 1u; i < blen; ++i) {
        if ((clean[i] == '+' || clean[i] == '-') &&
            clean[i - 1u] != 'e' && clean[i - 1u] != 'E') {
            split = i;
        }
    }
    if (split == 0u) {
        char *endp = NULL;
        double im = strtod(clean, &endp);
        if (endp == clean || *endp != '\0' || !isfinite(im)) {
            return RATA_ERR_PARSE;
        }
        *out = cplx_make(0.0, im);
        return RATA_OK;
    }

    char re_buf[64];
    memcpy(re_buf, clean, split);
    re_buf[split] = '\0';
    char *end1 = NULL;
    double re = strtod(re_buf, &end1);
    if (end1 == re_buf || *end1 != '\0' || !isfinite(re)) {
        return RATA_ERR_PARSE;
    }

    const char *im_part = clean + split;
    double im = 0.0;
    if (strcmp(im_part, "+") == 0) {
        im = 1.0;
    } else if (strcmp(im_part, "-") == 0) {
        im = -1.0;
    } else {
        char *end2 = NULL;
        im = strtod(im_part, &end2);
        if (end2 == im_part || *end2 != '\0' || !isfinite(im)) {
            return RATA_ERR_PARSE;
        }
    }
    *out = cplx_make(re, im);
    return RATA_OK;
}

RataStatus ctrl_parse_cplx_list(const char *text,
                                cplx *roots_out,
                                size_t cap,
                                size_t *count_out) {
    if (text == NULL || roots_out == NULL || count_out == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    *count_out = 0u;
    size_t pos = 0u;
    size_t n = 0u;
    while (text[pos] != '\0') {
        while (text[pos] != '\0' && (isspace((unsigned char)text[pos]) ||
                                     text[pos] == ',' || text[pos] == ';' ||
                                     text[pos] == '[' || text[pos] == ']')) {
            pos++;
        }
        if (text[pos] == '\0') {
            break;
        }
        size_t start = pos;
        while (text[pos] != '\0' && text[pos] != ',' && text[pos] != ';' && text[pos] != ']') {
            pos++;
        }
        if (n >= cap) {
            return RATA_ERR_RANGE;
        }
        cplx val;
        RataStatus st = parse_single_cplx(text + start, pos - start, &val);
        if (st != RATA_OK) {
            return st;
        }
        roots_out[n++] = val;
    }
    *count_out = n;
    return RATA_OK;
}

RataStatus ctrl_tf_from_zpk(const cplx *zeros,
                            size_t num_zeros,
                            const cplx *poles,
                            size_t num_poles,
                            double gain,
                            RataCtrlTf *out,
                            RataArena *scratch) {
    if (out == NULL || scratch == NULL || !isfinite(gain)) {
        return RATA_ERR_INVALID_ARG;
    }
    if ((num_zeros > 0u && zeros == NULL) || (num_poles > 0u && poles == NULL)) {
        return RATA_ERR_INVALID_ARG;
    }
    if (num_zeros > RATA_CTRL_MAX_ORDER || num_poles > RATA_CTRL_MAX_ORDER) {
        return RATA_ERR_RANGE;
    }

    size_t mark = rata_arena_mark(scratch);
    RataPoly np, dp;
    RataStatus st = poly_from_roots_cplx(zeros, num_zeros, gain, &np, scratch);
    if (st != RATA_OK) {
        rata_arena_restore(scratch, mark);
        return st;
    }
    st = poly_from_roots_cplx(poles, num_poles, 1.0, &dp, scratch);
    if (st != RATA_OK) {
        rata_arena_restore(scratch, mark);
        return st;
    }
    st = ctrl_tf_from_polys(&np, &dp, out);
    rata_arena_restore(scratch, mark);
    return st;
}

RataStatus ctrl_tf_from_specs(double overshoot_pct,
                              double settling_s,
                              bool use_direct_zeta_wn,
                              double direct_zeta,
                              double direct_wn,
                              double *zeta_out,
                              double *wn_out,
                              RataCtrlTf *open_loop_out,
                              RataCtrlTf *closed_loop_out) {
    double zeta = 0.0;
    double wn = 0.0;
    if (use_direct_zeta_wn) {
        if (!isfinite(direct_zeta) || !isfinite(direct_wn) ||
            direct_zeta < 0.0 || direct_wn <= 0.0) {
            return RATA_ERR_RANGE;
        }
        zeta = direct_zeta;
        wn = direct_wn;
    } else {
        if (!isfinite(overshoot_pct) || !isfinite(settling_s) ||
            overshoot_pct <= 0.0 || overshoot_pct >= 100.0 || settling_s <= 0.0) {
            return RATA_ERR_RANGE;
        }
        double ln_os = -log(overshoot_pct / 100.0);
        zeta = ln_os / sqrt(RATA_PI * RATA_PI + ln_os * ln_os);
        wn = 4.0 / (zeta * settling_s);
    }

    if (zeta_out != NULL) {
        *zeta_out = zeta;
    }
    if (wn_out != NULL) {
        *wn_out = wn;
    }

    double wn2 = wn * wn;
    if (open_loop_out != NULL) {
        double ol_n[1] = {wn2};
        double ol_d[3] = {1.0, 2.0 * zeta * wn, 0.0};
        RataStatus st = ctrl_tf_from_descending(ol_n, 1u, ol_d, 3u, open_loop_out);
        if (st != RATA_OK) {
            return st;
        }
    }
    if (closed_loop_out != NULL) {
        double cl_n[1] = {wn2};
        double cl_d[3] = {1.0, 2.0 * zeta * wn, wn2};
        RataStatus st = ctrl_tf_from_descending(cl_n, 1u, cl_d, 3u, closed_loop_out);
        if (st != RATA_OK) {
            return st;
        }
    }
    return RATA_OK;
}

RataStatus ctrl_tf_from_ss(const RataCtrlStateSpace *ss, RataCtrlTf *out) {
    if (ss == NULL || out == NULL || ss->n > RATA_CTRL_MAX_SS_DIM || !isfinite(ss->D)) {
        return RATA_ERR_INVALID_ARG;
    }
    size_t n = ss->n;
    if (n == 0u) {
        double n0[1] = {ss->D};
        double d0[1] = {1.0};
        return ctrl_tf_from_descending(n0, 1u, d0, 1u, out);
    }

    for (size_t i = 0u; i < n; ++i) {
        if (!isfinite(ss->B[i]) || !isfinite(ss->C[i])) {
            return RATA_ERR_INVALID_ARG;
        }
        for (size_t j = 0u; j < n; ++j) {
            if (!isfinite(ss->A[i * n + j])) {
                return RATA_ERR_INVALID_ARG;
            }
        }
    }

    /* Faddeev-LeVerrier: det(sI - A) = s^n + c_{n-1}*s^{n-1} + ... + c_0
     * and C * adj(sI - A) * B = sum_{k=1..n} (C * M_k * B) * s^{n - k}. */
    double M[RATA_CTRL_MAX_SS_DIM * RATA_CTRL_MAX_SS_DIM];
    double AM[RATA_CTRL_MAX_SS_DIM * RATA_CTRL_MAX_SS_DIM];
    double d_asc[RATA_CTRL_MAX_COEFFS];
    double n_asc[RATA_CTRL_MAX_COEFFS];
    memset(M, 0, sizeof(M));
    memset(d_asc, 0, sizeof(d_asc));
    memset(n_asc, 0, sizeof(n_asc));

    for (size_t i = 0u; i < n; ++i) {
        M[i * n + i] = 1.0;
    }
    d_asc[n] = 1.0;

    for (size_t k = 1u; k <= n; ++k) {
        size_t pow_idx = n - k;
        double cmb = 0.0;
        for (size_t i = 0u; i < n; ++i) {
            double mb_i = 0.0;
            for (size_t j = 0u; j < n; ++j) {
                mb_i += M[i * n + j] * ss->B[j];
            }
            cmb += ss->C[i] * mb_i;
        }
        n_asc[pow_idx] = cmb;

        double tr = 0.0;
        for (size_t i = 0u; i < n; ++i) {
            for (size_t j = 0u; j < n; ++j) {
                double s = 0.0;
                for (size_t r = 0u; r < n; ++r) {
                    s += ss->A[i * n + r] * M[r * n + j];
                }
                AM[i * n + j] = s;
            }
            tr += AM[i * n + i];
        }
        double ck = -tr / (double)k;
        d_asc[pow_idx] = ck;

        if (k < n) {
            memcpy(M, AM, n * n * sizeof(double));
            for (size_t i = 0u; i < n; ++i) {
                M[i * n + i] += ck;
            }
        }
    }

    for (size_t i = 0u; i <= n; ++i) {
        n_asc[i] += ss->D * d_asc[i];
    }
    return finalize_tf_asc(n_asc, n, d_asc, n, out);
}

RataStatus ctrl_tf_to_ss(const RataCtrlTf *tf, RataCtrlStateSpace *ss_out) {
    if (tf == NULL || ss_out == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    if (tf->num_deg > tf->den_deg || tf->den_deg > RATA_CTRL_MAX_SS_DIM) {
        return RATA_ERR_RANGE;
    }

    memset(ss_out, 0, sizeof(*ss_out));
    size_t n = tf->den_deg;
    ss_out->n = n;

    double inv_an = 1.0 / tf->den[n];
    double bn = (tf->num_deg == n) ? (tf->num[n] * inv_an) : 0.0;
    ss_out->D = bn;

    if (n == 0u) {
        return RATA_OK;
    }

    for (size_t i = 0u; i + 1u < n; ++i) {
        ss_out->A[i * n + (i + 1u)] = 1.0;
    }
    for (size_t j = 0u; j < n; ++j) {
        double aj = tf->den[j] * inv_an;
        double bj = (j <= tf->num_deg) ? (tf->num[j] * inv_an) : 0.0;
        ss_out->A[(n - 1u) * n + j] = -aj;
        ss_out->C[j] = bj - aj * bn;
    }
    ss_out->B[n - 1u] = 1.0;
    return RATA_OK;
}

RataStatus ctrl_tf_eval(const RataCtrlTf *tf, cplx s, cplx *val_out) {
    if (tf == NULL || val_out == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    double nb[RATA_CTRL_MAX_COEFFS];
    double db[RATA_CTRL_MAX_COEFFS];
    RataPoly np, dp;
    poly_init(&np, nb, RATA_CTRL_MAX_COEFFS, tf->num, tf->num_deg + 1u);
    poly_init(&dp, db, RATA_CTRL_MAX_COEFFS, tf->den, tf->den_deg + 1u);
    cplx nv = poly_eval_cplx(&np, s);
    cplx dv = poly_eval_cplx(&dp, s);
    return cplx_div_safe(nv, dv, val_out);
}

RataStatus ctrl_poles_zeros(const RataCtrlTf *tf, RataCtrlPoleZero *pz_out, RataArena *scratch) {
    if (tf == NULL || pz_out == NULL || scratch == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    memset(pz_out, 0, sizeof(*pz_out));
    pz_out->is_proper = (tf->num_deg <= tf->den_deg);
    pz_out->is_strictly_proper = (tf->num_deg < tf->den_deg);
    pz_out->high_freq_gain = tf->num[tf->num_deg] / tf->den[tf->den_deg];

    if (fabs(tf->den[0]) > 1.0e-14) {
        pz_out->dc_gain = tf->num[0] / tf->den[0];
        pz_out->dc_gain_finite = true;
    }

    double nb[RATA_CTRL_MAX_COEFFS];
    double db[RATA_CTRL_MAX_COEFFS];
    RataPoly np, dp;
    poly_init(&np, nb, RATA_CTRL_MAX_COEFFS, tf->num, tf->num_deg + 1u);
    poly_init(&dp, db, RATA_CTRL_MAX_COEFFS, tf->den, tf->den_deg + 1u);

    if (np.deg > 0u) {
        RataStatus st = poly_roots(&np, pz_out->zeros, RATA_CTRL_MAX_ORDER,
                                   &pz_out->num_zeros, scratch);
        if (st != RATA_OK) {
            return st;
        }
    }
    if (dp.deg > 0u) {
        RataStatus st = poly_roots(&dp, pz_out->poles, RATA_CTRL_MAX_ORDER,
                                   &pz_out->num_poles, scratch);
        if (st != RATA_OK) {
            return st;
        }
    }

    const double eps = 1.0e-7;
    if (pz_out->num_poles == 0u) {
        pz_out->stability = CTRL_STABLE;
        pz_out->max_real_part = -INFINITY;
        return RATA_OK;
    }

    double max_re = -1.0e300;
    bool has_rhp = false;
    bool has_jw = false;
    bool repeated_jw = false;

    for (size_t i = 0u; i < pz_out->num_poles; ++i) {
        cplx pi = pz_out->poles[i];
        if (pi.re > max_re) {
            max_re = pi.re;
        }
        if (pi.re > eps) {
            has_rhp = true;
        } else if (fabs(pi.re) <= eps) {
            has_jw = true;
            for (size_t j = 0u; j < i; ++j) {
                if (fabs(pz_out->poles[j].re) <= eps &&
                    cplx_abs(cplx_sub(pi, pz_out->poles[j])) <= 1.0e-4) {
                    repeated_jw = true;
                }
            }
        }
    }
    pz_out->max_real_part = max_re;

    /* Dominant pole (closest to jw-axis, preferring complex pair if tied). */
    cplx dom = pz_out->poles[0];
    for (size_t i = 1u; i < pz_out->num_poles; ++i) {
        if (pz_out->poles[i].re > dom.re + 1.0e-9 ||
            (fabs(pz_out->poles[i].re - dom.re) <= 1.0e-9 &&
             fabs(pz_out->poles[i].im) > fabs(dom.im))) {
            dom = pz_out->poles[i];
        }
    }
    double wn = cplx_abs(dom);
    pz_out->dominant_wn = wn;
    pz_out->dominant_zeta = (wn > 1.0e-12) ? (-dom.re / wn) : 0.0;

    if (has_rhp || repeated_jw) {
        pz_out->stability = CTRL_UNSTABLE;
    } else if (has_jw) {
        pz_out->stability = CTRL_MARGINAL;
    } else {
        pz_out->stability = CTRL_STABLE;
    }
    return RATA_OK;
}

RataStatus ctrl_routh_table(const RataCtrlTf *tf, RataRouthTable *routh_out, RataArena *scratch) {
    if (tf == NULL || routh_out == NULL || scratch == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    memset(routh_out, 0, sizeof(*routh_out));
    size_t n = tf->den_deg;
    size_t cols = (n + 2u) / 2u;
    if (cols > RATA_ROUTH_MAX_COLS) {
        return RATA_ERR_RANGE;
    }

    routh_out->deg = n;
    routh_out->num_rows = n + 1u;
    routh_out->num_cols = cols;
    for (size_t r = 0u; r <= n; ++r) {
        routh_out->row_powers[r] = (int32_t)(n - r);
    }

    double sign_norm = (tf->den[n] < 0.0) ? -1.0 : 1.0;
    for (size_t k = 0u, j = 0u; k <= n && j < cols; k += 2u, ++j) {
        routh_out->cells[0][j] = sign_norm * tf->den[n - k];
    }
    if (n >= 1u) {
        for (size_t k = 1u, j = 0u; k <= n && j < cols; k += 2u, ++j) {
            routh_out->cells[1][j] = sign_norm * tf->den[n - k];
        }
    }

    for (size_t r = 2u; r <= n; ++r) {
        double row_max = 0.0;
        for (size_t j = 0u; j < cols; ++j) {
            double v = fabs(routh_out->cells[r - 1u][j]);
            if (v > row_max) {
                row_max = v;
            }
        }
        double prev_max = 0.0;
        for (size_t j = 0u; j < cols; ++j) {
            double v = fabs(routh_out->cells[r - 2u][j]);
            if (v > prev_max) {
                prev_max = v;
            }
        }
        double scale = (prev_max > 1.0) ? prev_max : 1.0;

        /* Case 2: Entire row r-1 is zero -> replace by derivative of auxiliary polynomial r-2. */
        if (row_max <= 1.0e-11 * scale) {
            routh_out->used_aux_deriv = true;
            int32_t p_aux = routh_out->row_powers[r - 2u];
            for (size_t j = 0u; j < cols; ++j) {
                int32_t exp_s = p_aux - 2 * (int32_t)j;
                if (exp_s > 0) {
                    routh_out->cells[r - 1u][j] = (double)exp_s * routh_out->cells[r - 2u][j];
                } else {
                    routh_out->cells[r - 1u][j] = 0.0;
                }
            }
        }

        /* Case 1: First-column pivot zero while row has non-zero entries -> +eps shift. */
        if (fabs(routh_out->cells[r - 1u][0]) <= 1.0e-11 * scale) {
            routh_out->used_eps_shift = true;
            routh_out->cells[r - 1u][0] = 1.0e-7 * scale;
        }

        double piv = routh_out->cells[r - 1u][0];
        double top0 = routh_out->cells[r - 2u][0];
        for (size_t j = 0u; j < cols; ++j) {
            double b_next = (j + 1u < cols) ? routh_out->cells[r - 2u][j + 1u] : 0.0;
            double a_next = (j + 1u < cols) ? routh_out->cells[r - 1u][j + 1u] : 0.0;
            routh_out->cells[r][j] = (piv * b_next - top0 * a_next) / piv;
        }
    }

    int32_t changes = 0;
    int prev_sign = (routh_out->cells[0][0] >= 0.0) ? 1 : -1;
    for (size_t r = 1u; r <= n; ++r) {
        double c0 = routh_out->cells[r][0];
        if (fabs(c0) <= 1.0e-13) {
            continue;
        }
        int sgn = (c0 > 0.0) ? 1 : -1;
        if (sgn != prev_sign) {
            changes++;
            prev_sign = sgn;
        }
    }
    routh_out->sign_changes = changes;

    RataCtrlPoleZero pz;
    if (ctrl_poles_zeros(tf, &pz, scratch) == RATA_OK) {
        routh_out->stability = pz.stability;
    } else {
        routh_out->stability = (changes > 0)
                                   ? CTRL_UNSTABLE
                                   : (routh_out->used_aux_deriv ? CTRL_MARGINAL : CTRL_STABLE);
    }
    return RATA_OK;
}

RataStatus ctrl_steady_state_error(const RataCtrlTf *open_loop,
                                   RataCtrlSse *sse_out,
                                   RataArena *scratch) {
    if (open_loop == NULL || sse_out == NULL || scratch == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    memset(sse_out, 0, sizeof(*sse_out));

    /* Check closed-loop characteristic polynomial D_cl(s) = D_L(s) + N_L(s). */
    size_t cl_deg = (open_loop->den_deg > open_loop->num_deg)
                        ? open_loop->den_deg
                        : open_loop->num_deg;
    double cl_asc[RATA_CTRL_MAX_COEFFS];
    double one_asc[1] = {1.0};
    memset(cl_asc, 0, sizeof(cl_asc));
    for (size_t i = 0u; i <= cl_deg; ++i) {
        double dv = (i <= open_loop->den_deg) ? open_loop->den[i] : 0.0;
        double nv = (i <= open_loop->num_deg) ? open_loop->num[i] : 0.0;
        cl_asc[i] = dv + nv;
    }
    RataCtrlTf cl_tf;
    if (finalize_tf_asc(one_asc, 0u, cl_asc, cl_deg, &cl_tf) == RATA_OK) {
        RataCtrlPoleZero cl_pz;
        if (ctrl_poles_zeros(&cl_tf, &cl_pz, scratch) == RATA_OK) {
            sse_out->cl_stable = (cl_pz.stability == CTRL_STABLE);
        }
    }

    /* Count origin zero/pole multiplicities at s = 0 in L(s). */
    size_t z0 = 0u;
    while (z0 <= open_loop->num_deg && fabs(open_loop->num[z0]) <= 1.0e-13) {
        z0++;
    }
    if (z0 > open_loop->num_deg) {
        /* Identically zero L(s) = 0 -> Type 0, Kp = 0, ess_step = 1 */
        sse_out->system_type = 0;
        sse_out->kp = 0.0;
        sse_out->kv = 0.0;
        sse_out->ka = 0.0;
        sse_out->ess_step = 1.0;
        sse_out->ess_ramp = INFINITY;
        sse_out->ess_parabola = INFINITY;
        return RATA_OK;
    }

    size_t p0 = 0u;
    while (p0 <= open_loop->den_deg && fabs(open_loop->den[p0]) <= 1.0e-13) {
        p0++;
    }

    int32_t net_type = (int32_t)p0 - (int32_t)z0;
    double low_ratio = open_loop->num[z0] / open_loop->den[p0];
    sse_out->system_type = (net_type > 0) ? net_type : 0;

    if (net_type < 0) {
        /* Differentiator at s=0: L(0) = 0 */
        sse_out->kp = 0.0;
        sse_out->kv = (net_type == -1) ? low_ratio : 0.0;
        sse_out->ka = (net_type == -2) ? low_ratio : 0.0;
    } else if (net_type == 0) {
        sse_out->kp = low_ratio;
        sse_out->kv = 0.0;
        sse_out->ka = 0.0;
    } else if (net_type == 1) {
        sse_out->kp = INFINITY;
        sse_out->kv = low_ratio;
        sse_out->ka = 0.0;
    } else if (net_type == 2) {
        sse_out->kp = INFINITY;
        sse_out->kv = INFINITY;
        sse_out->ka = low_ratio;
    } else {
        sse_out->kp = INFINITY;
        sse_out->kv = INFINITY;
        sse_out->ka = INFINITY;
    }

    sse_out->ess_step = isinf(sse_out->kp)
                            ? 0.0
                            : ((fabs(1.0 + sse_out->kp) > 1.0e-14)
                                   ? fabs(1.0 / (1.0 + sse_out->kp))
                                   : INFINITY);
    sse_out->ess_ramp = isinf(sse_out->kv)
                            ? 0.0
                            : ((fabs(sse_out->kv) > 1.0e-14) ? fabs(1.0 / sse_out->kv) : INFINITY);
    sse_out->ess_parabola = isinf(sse_out->ka)
                                ? 0.0
                                : ((fabs(sse_out->ka) > 1.0e-14) ? fabs(1.0 / sse_out->ka) : INFINITY);
    return RATA_OK;
}
