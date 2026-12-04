#include "engines/ctrl_response.h"

#include <math.h>
#include <string.h>

#define MAX_AUG_DIM (RATA_CTRL_MAX_ORDER + 2u)

static void mat_mul_sq(const double *A, const double *B, double *C, size_t d) {
    double tmp[MAX_AUG_DIM * MAX_AUG_DIM];
    for (size_t i = 0u; i < d; ++i) {
        for (size_t j = 0u; j < d; ++j) {
            double s = 0.0;
            for (size_t k = 0u; k < d; ++k) {
                s += A[i * d + k] * B[k * d + j];
            }
            tmp[i * d + j] = s;
        }
    }
    memcpy(C, tmp, d * d * sizeof(double));
}

/* Matrix exponential exp(M) of d x d matrix via scaling-and-squaring 16-term Taylor series. */
static void mat_expm(const double *M, double *E_out, size_t d) {
    double norm_inf = 0.0;
    for (size_t i = 0u; i < d; ++i) {
        double rsum = 0.0;
        for (size_t j = 0u; j < d; ++j) {
            rsum += fabs(M[i * d + j]);
        }
        if (rsum > norm_inf) {
            norm_inf = rsum;
        }
    }

    int sq = 0;
    double scale = 1.0;
    while (norm_inf * scale > 0.25 && sq < 40) {
        scale *= 0.5;
        sq++;
    }

    double Ms[MAX_AUG_DIM * MAX_AUG_DIM];
    double term[MAX_AUG_DIM * MAX_AUG_DIM];
    memset(E_out, 0, d * d * sizeof(double));
    memset(term, 0, d * d * sizeof(double));

    for (size_t i = 0u; i < d * d; ++i) {
        Ms[i] = M[i] * scale;
    }
    for (size_t i = 0u; i < d; ++i) {
        E_out[i * d + i] = 1.0;
        term[i * d + i] = 1.0;
    }

    for (int m = 1; m <= 16; ++m) {
        mat_mul_sq(term, Ms, term, d);
        double inv_m = 1.0 / (double)m;
        for (size_t i = 0u; i < d * d; ++i) {
            term[i] *= inv_m;
            E_out[i] += term[i];
        }
    }

    for (int s = 0; s < sq; ++s) {
        mat_mul_sq(E_out, E_out, E_out, d);
    }
}

double ctrl_suggest_horizon(const RataCtrlTf *tf, RataArena *scratch) {
    if (tf == NULL || scratch == NULL) {
        return 10.0;
    }
    RataCtrlPoleZero pz;
    if (ctrl_poles_zeros(tf, &pz, scratch) != RATA_OK || pz.num_poles == 0u) {
        return 10.0;
    }

    double min_decay = 1.0e300;
    double min_osc = 1.0e300;
    for (size_t i = 0u; i < pz.num_poles; ++i) {
        double ar = fabs(pz.poles[i].re);
        double ai = fabs(pz.poles[i].im);
        if (ar > 1.0e-3 && ar < min_decay) {
            min_decay = ar;
        }
        if (ai > 1.0e-3 && ai < min_osc) {
            min_osc = ai;
        }
    }

    double t_est = 0.0;
    if (min_decay < 1.0e100) {
        t_est = 7.0 / min_decay;
    }
    if (min_osc < 1.0e100) {
        double t_osc = 3.5 * RATA_TWO_PI / min_osc;
        if (t_osc > t_est) {
            t_est = t_osc;
        }
    }
    if (t_est <= 0.0) {
        t_est = 10.0;
    }
    if (pz.stability == CTRL_UNSTABLE && t_est > 12.0) {
        t_est = 12.0;
    }
    if (t_est < 0.05) {
        t_est = 0.05;
    }
    if (t_est > 200.0) {
        t_est = 200.0;
    }
    return t_est;
}

static void compute_step_specs(const double *t_s,
                               const double *y,
                               size_t len,
                               const RataCtrlPoleZero *pz,
                               RataCtrlStepSpecs *sp) {
    memset(sp, 0, sizeof(*sp));
    if (pz->stability != CTRL_STABLE || !pz->dc_gain_finite || len < 4u) {
        return;
    }
    double yf = pz->dc_gain;
    sp->y_final = yf;
    if (fabs(yf) <= 1.0e-12) {
        return;
    }
    sp->specs_valid = true;

    /* Normalized response u(t) = y(t) / yf -> approaches +1.0 */
    double peak_norm = -1.0e300;
    size_t peak_idx = 0u;
    for (size_t i = 0u; i < len; ++i) {
        double yn = y[i] / yf;
        if (yn > peak_norm) {
            peak_norm = yn;
            peak_idx = i;
        }
    }
    sp->peak_val = y[peak_idx];
    sp->peak_time_s = t_s[peak_idx];
    sp->overshoot_pct = (peak_norm > 1.0) ? ((peak_norm - 1.0) * 100.0) : 0.0;

    /* 10% -> 90% rise time */
    double t10 = -1.0;
    double t90 = -1.0;
    for (size_t i = 1u; i < len; ++i) {
        double y0 = y[i - 1u] / yf;
        double y1 = y[i] / yf;
        if (t10 < 0.0 && y0 < 0.10 && y1 >= 0.10 && y1 > y0) {
            t10 = t_s[i - 1u] + (t_s[i] - t_s[i - 1u]) * (0.10 - y0) / (y1 - y0);
        }
        if (t90 < 0.0 && y0 < 0.90 && y1 >= 0.90 && y1 > y0) {
            t90 = t_s[i - 1u] + (t_s[i] - t_s[i - 1u]) * (0.90 - y0) / (y1 - y0);
            break;
        }
    }
    sp->rise_time_s = (t10 >= 0.0 && t90 >= t10) ? (t90 - t10) : 0.0;

    /* 2% settling time: last excursion outside [0.98, 1.02] */
    size_t last_out = 0u;
    bool ever_out = false;
    for (size_t i = 0u; i < len; ++i) {
        if (fabs((y[i] / yf) - 1.0) > 0.02) {
            last_out = i;
            ever_out = true;
        }
    }
    sp->settling_time_2pct_s = ever_out ? t_s[last_out] : 0.0;
}

static RataStatus simulate_lti(const RataCtrlTf *tf,
                               bool is_step,
                               double t_final,
                               size_t num_points,
                               RataCtrlTimeResp *out,
                               RataArena *arena) {
    if (tf == NULL || out == NULL || arena == NULL || num_points < 4u) {
        return RATA_ERR_INVALID_ARG;
    }
    if (tf->num_deg > tf->den_deg) {
        return RATA_ERR_RANGE; /* Improper transfer function */
    }
    memset(out, 0, sizeof(*out));

    double tf_s = (t_final > 0.0 && isfinite(t_final)) ? t_final : ctrl_suggest_horizon(tf, arena);
    double *ts = (double *)rata_arena_alloc(arena, num_points * sizeof(double), 8u);
    double *ys = (double *)rata_arena_alloc(arena, num_points * sizeof(double), 8u);
    if (ts == NULL || ys == NULL) {
        return RATA_ERR_OUT_OF_MEMORY;
    }

    size_t n = tf->den_deg;
    double inv_an = 1.0 / tf->den[n];
    double d_feed = (tf->num_deg == n) ? (tf->num[n] * inv_an) : 0.0;
    double dt = tf_s / (double)(num_points - 1u);

    if (n == 0u) {
        out->direct_impulse_weight = is_step ? 0.0 : d_feed;
        for (size_t k = 0u; k < num_points; ++k) {
            ts[k] = (double)k * dt;
            ys[k] = is_step ? d_feed : 0.0;
        }
        out->len = num_points;
        out->t_s = ts;
        out->y = ys;
        return RATA_OK;
    }

    /* Controllable canonical matrices of arbitrary order n <= RATA_CTRL_MAX_ORDER */
    size_t aug_d = n + 1u;
    double M[MAX_AUG_DIM * MAX_AUG_DIM];
    double E[MAX_AUG_DIM * MAX_AUG_DIM];
    double C[RATA_CTRL_MAX_ORDER];
    memset(M, 0, sizeof(M));

    for (size_t i = 0u; i + 1u < n; ++i) {
        M[i * aug_d + (i + 1u)] = dt;
    }
    for (size_t j = 0u; j < n; ++j) {
        double aj = tf->den[j] * inv_an;
        double bj = (j <= tf->num_deg) ? (tf->num[j] * inv_an) : 0.0;
        M[(n - 1u) * aug_d + j] = -aj * dt;
        C[j] = bj - aj * d_feed;
    }
    M[(n - 1u) * aug_d + n] = dt; /* B = [0, ..., 0, 1]^T */

    mat_expm(M, E, aug_d);

    double x[RATA_CTRL_MAX_ORDER];
    double x_next[RATA_CTRL_MAX_ORDER];
    memset(x, 0, sizeof(x));
    if (!is_step) {
        /* Impulse initial state x(0+) = B = [0, ..., 0, 1]^T */
        x[n - 1u] = 1.0;
        out->direct_impulse_weight = d_feed;
    }

    for (size_t k = 0u; k < num_points; ++k) {
        ts[k] = (double)k * dt;
        if (out->diverged) {
            ys[k] = 0.0;
            continue;
        }
        double yk = is_step ? d_feed : 0.0;
        for (size_t j = 0u; j < n; ++j) {
            yk += C[j] * x[j];
        }
        if (!isfinite(yk) || fabs(yk) > 1.0e15) {
            out->diverged = true;
            ys[k] = 0.0;
            continue;
        }
        ys[k] = yk;

        for (size_t i = 0u; i < n; ++i) {
            double acc = is_step ? E[i * aug_d + n] : 0.0;
            for (size_t j = 0u; j < n; ++j) {
                acc += E[i * aug_d + j] * x[j];
            }
            x_next[i] = acc;
        }
        memcpy(x, x_next, n * sizeof(double));
    }

    out->len = num_points;
    out->t_s = ts;
    out->y = ys;

    if (is_step && !out->diverged) {
        size_t mark = rata_arena_mark(arena);
        RataCtrlPoleZero pz;
        if (ctrl_poles_zeros(tf, &pz, arena) == RATA_OK) {
            compute_step_specs(ts, ys, num_points, &pz, &out->specs);
        }
        rata_arena_restore(arena, mark);
    }
    return RATA_OK;
}

RataStatus ctrl_step_response(const RataCtrlTf *tf,
                              double t_final,
                              size_t num_points,
                              RataCtrlTimeResp *out,
                              RataArena *arena) {
    return simulate_lti(tf, true, t_final, num_points, out, arena);
}

RataStatus ctrl_impulse_response(const RataCtrlTf *tf,
                                 double t_final,
                                 size_t num_points,
                                 RataCtrlTimeResp *out,
                                 RataArena *arena) {
    return simulate_lti(tf, false, t_final, num_points, out, arena);
}

static void choose_freq_bounds(const RataCtrlTf *tf,
                               RataArena *scratch,
                               double *w_min_out,
                               double *w_max_out) {
    size_t mark = rata_arena_mark(scratch);
    RataCtrlPoleZero pz;
    double lo = 1.0e300;
    double hi = 0.0;
    if (ctrl_poles_zeros(tf, &pz, scratch) == RATA_OK) {
        for (size_t i = 0u; i < pz.num_poles; ++i) {
            double w = cplx_abs(pz.poles[i]);
            if (w > 1.0e-5) {
                if (w < lo) { lo = w; }
                if (w > hi) { hi = w; }
            }
        }
        for (size_t i = 0u; i < pz.num_zeros; ++i) {
            double w = cplx_abs(pz.zeros[i]);
            if (w > 1.0e-5) {
                if (w < lo) { lo = w; }
                if (w > hi) { hi = w; }
            }
        }
    }
    rata_arena_restore(scratch, mark);

    if (hi <= 0.0) {
        *w_min_out = 0.01;
        *w_max_out = 100.0;
        return;
    }
    *w_min_out = pow(10.0, floor(log10(lo)) - 2.0);
    *w_max_out = pow(10.0, ceil(log10(hi)) + 2.0);
    if (*w_min_out < 1.0e-5) { *w_min_out = 1.0e-5; }
    if (*w_max_out > 1.0e7)  { *w_max_out = 1.0e7; }
    if (*w_max_out <= *w_min_out * 10.0) {
        *w_max_out = *w_min_out * 1000.0;
    }
}

/* Computes exact continuous unwrapped phase at w_target starting from analytic w -> 0+ sheet. */
static double initial_unwrapped_phase_rad(const RataCtrlTf *tf, double w_target) {
    size_t z0 = 0u;
    while (z0 <= tf->num_deg && fabs(tf->num[z0]) <= 1.0e-14) {
        z0++;
    }
    if (z0 > tf->num_deg) {
        return 0.0;
    }
    size_t p0 = 0u;
    while (p0 <= tf->den_deg && fabs(tf->den[p0]) <= 1.0e-14) {
        p0++;
    }
    double c0 = tf->num[z0] / tf->den[p0];
    double phi = (double)((int)z0 - (int)p0) * RATA_HALF_PI + ((c0 < 0.0) ? -RATA_PI : 0.0);

    double w_tiny = 1.0e-9;
    if (w_target * 1.0e-6 < w_tiny) {
        w_tiny = w_target * 1.0e-6;
    }
    const int steps = 48;
    double prev_wrap = fmod(phi + RATA_PI, RATA_TWO_PI);
    if (prev_wrap < 0.0) { prev_wrap += RATA_TWO_PI; }
    prev_wrap -= RATA_PI;
    double acc = phi;

    for (int s = 1; s <= steps; ++s) {
        double frac = (double)s / (double)steps;
        double ws = w_tiny * pow(w_target / w_tiny, frac);
        cplx val;
        if (ctrl_tf_eval(tf, cplx_make(0.0, ws), &val) == RATA_OK && cplx_abs(val) > 1.0e-30) {
            double ang = cplx_arg(val);
            double dp = ang - prev_wrap;
            while (dp > RATA_PI)  { dp -= RATA_TWO_PI; }
            while (dp < -RATA_PI) { dp += RATA_TWO_PI; }
            acc += dp;
            prev_wrap = ang;
        }
    }
    return acc;
}

RataStatus ctrl_bode(const RataCtrlTf *open_loop,
                     double w_min,
                     double w_max,
                     size_t num_points,
                     RataCtrlBode *out,
                     RataArena *arena) {
    if (open_loop == NULL || out == NULL || arena == NULL || num_points < 8u) {
        return RATA_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    out->gain_margin_db = INFINITY;

    double w0 = w_min;
    double w1 = w_max;
    if (w0 <= 0.0 || w1 <= w0 || !isfinite(w0) || !isfinite(w1)) {
        choose_freq_bounds(open_loop, arena, &w0, &w1);
    }

    double *ws = (double *)rata_arena_alloc(arena, num_points * sizeof(double), 8u);
    double *mdb = (double *)rata_arena_alloc(arena, num_points * sizeof(double), 8u);
    double *pdeg = (double *)rata_arena_alloc(arena, num_points * sizeof(double), 8u);
    if (ws == NULL || mdb == NULL || pdeg == NULL) {
        return RATA_ERR_OUT_OF_MEMORY;
    }

    double log_ratio = log(w1 / w0);
    double prev_wrap = 0.0;
    double unwrap_rad = 0.0;

    for (size_t i = 0u; i < num_points; ++i) {
        double w = w0 * exp(log_ratio * (double)i / (double)(num_points - 1u));
        ws[i] = w;

        cplx val;
        RataStatus st = ctrl_tf_eval(open_loop, cplx_make(0.0, w), &val);
        if (st == RATA_ERR_DIV_ZERO || !cplx_is_finite(val) || cplx_abs(val) > 1.0e12) {
            out->has_jw_pole_clamped = true;
            (void)ctrl_tf_eval(open_loop, cplx_make(1.0e-6 * w, w * (1.0 + 1.0e-6)), &val);
        }

        double mag = cplx_abs(val);
        mdb[i] = (mag > 1.0e-10) ? (20.0 * log10(mag)) : -200.0;
        if (mdb[i] > 200.0) {
            mdb[i] = 200.0;
            out->has_jw_pole_clamped = true;
        }

        double ang = (mag > 1.0e-15) ? cplx_arg(val) : prev_wrap;
        if (i == 0u) {
            unwrap_rad = initial_unwrapped_phase_rad(open_loop, w);
            prev_wrap = ang;
        } else {
            double dp = ang - prev_wrap;
            while (dp > RATA_PI)  { dp -= RATA_TWO_PI; }
            while (dp < -RATA_PI) { dp += RATA_TWO_PI; }
            unwrap_rad += dp;
            prev_wrap = ang;
        }
        pdeg[i] = unwrap_rad * (180.0 / RATA_PI);
    }

    /* Gain crossover (0 dB) -> worst-case Phase Margin; Phase crossover (-180 deg) -> worst-case Gain Margin */
    for (size_t i = 1u; i < num_points; ++i) {
        if ((mdb[i - 1u] >= 0.0 && mdb[i] < 0.0) || (mdb[i - 1u] < 0.0 && mdb[i] >= 0.0)) {
            double f = (0.0 - mdb[i - 1u]) / (mdb[i] - mdb[i - 1u]);
            double w_gc = ws[i - 1u] * pow(ws[i] / ws[i - 1u], f);
            double ph_gc = pdeg[i - 1u] + f * (pdeg[i] - pdeg[i - 1u]);
            double pm = 180.0 + ph_gc;
            if (!out->has_gain_crossover || pm < out->phase_margin_deg) {
                out->w_gc_rad_s = w_gc;
                out->phase_margin_deg = pm;
                out->has_gain_crossover = true;
            }
        }
        if ((pdeg[i - 1u] > -180.0 && pdeg[i] <= -180.0) ||
            (pdeg[i - 1u] < -180.0 && pdeg[i] >= -180.0)) {
            double f = (-180.0 - pdeg[i - 1u]) / (pdeg[i] - pdeg[i - 1u]);
            double w_pc = ws[i - 1u] * pow(ws[i] / ws[i - 1u], f);
            double m_pc = mdb[i - 1u] + f * (mdb[i] - mdb[i - 1u]);
            double gm = -m_pc;
            if (!out->has_phase_crossover || gm < out->gain_margin_db) {
                out->w_pc_rad_s = w_pc;
                out->gain_margin_db = gm;
                out->has_phase_crossover = true;
            }
        }
    }

    out->len = num_points;
    out->omega_rad_s = ws;
    out->mag_db = mdb;
    out->phase_deg = pdeg;
    return RATA_OK;
}

RataStatus ctrl_nyquist(const RataCtrlTf *open_loop,
                        double w_min,
                        double w_max,
                        size_t half_points,
                        double clamp_radius,
                        RataCtrlNyquist *out,
                        RataArena *arena) {
    if (open_loop == NULL || out == NULL || arena == NULL || half_points < 8u) {
        return RATA_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    double r_max = (clamp_radius > 1.0) ? clamp_radius : 50.0;

    double w0 = w_min;
    double w1 = w_max;
    if (w0 <= 0.0 || w1 <= w0 || !isfinite(w0) || !isfinite(w1)) {
        choose_freq_bounds(open_loop, arena, &w0, &w1);
        w0 *= 0.1;
        w1 *= 10.0;
    }

    double *rp = (double *)rata_arena_alloc(arena, half_points * sizeof(double), 8u);
    double *ip = (double *)rata_arena_alloc(arena, half_points * sizeof(double), 8u);
    double *rn = (double *)rata_arena_alloc(arena, half_points * sizeof(double), 8u);
    double *in = (double *)rata_arena_alloc(arena, half_points * sizeof(double), 8u);
    if (rp == NULL || ip == NULL || rn == NULL || in == NULL) {
        return RATA_ERR_OUT_OF_MEMORY;
    }

    size_t mark = rata_arena_mark(arena);
    RataCtrlPoleZero ol_pz;
    if (ctrl_poles_zeros(open_loop, &ol_pz, arena) == RATA_OK) {
        for (size_t i = 0u; i < ol_pz.num_poles; ++i) {
            if (ol_pz.poles[i].re > 1.0e-7) {
                out->open_rhp_poles++;
            } else if (fabs(ol_pz.poles[i].re) <= 1.0e-7) {
                out->has_jw_axis_poles = true;
            }
        }
    }

    /* Closed-loop 1 + L(s) = 0 RHP poles */
    size_t cl_deg = (open_loop->den_deg > open_loop->num_deg)
                        ? open_loop->den_deg
                        : open_loop->num_deg;
    double cl_asc[RATA_CTRL_MAX_COEFFS];
    for (size_t i = 0u; i <= cl_deg; ++i) {
        double dv = (i <= open_loop->den_deg) ? open_loop->den[i] : 0.0;
        double nv = (i <= open_loop->num_deg) ? open_loop->num[i] : 0.0;
        cl_asc[i] = dv + nv;
    }
    RataPoly cl_p;
    double cl_buf[RATA_CTRL_MAX_COEFFS];
    poly_init(&cl_p, cl_buf, RATA_CTRL_MAX_COEFFS, cl_asc, cl_deg + 1u);
    poly_trim(&cl_p, 1.0e-13);
    if (cl_p.deg > 0u) {
        cplx cl_roots[RATA_CTRL_MAX_ORDER];
        size_t n_cl = 0u;
        if (poly_roots(&cl_p, cl_roots, RATA_CTRL_MAX_ORDER, &n_cl, arena) == RATA_OK) {
            bool any_non_lhp = false;
            for (size_t i = 0u; i < n_cl; ++i) {
                if (cl_roots[i].re > 1.0e-7) {
                    out->closed_rhp_poles++;
                    any_non_lhp = true;
                } else if (fabs(cl_roots[i].re) <= 1.0e-7) {
                    any_non_lhp = true;
                }
            }
            out->cl_stable = !any_non_lhp;
        }
    } else {
        out->cl_stable = !poly_is_zero(&cl_p, 1.0e-13);
    }
    out->net_encirclements = out->closed_rhp_poles - out->open_rhp_poles;
    rata_arena_restore(arena, mark);

    double log_ratio = log(w1 / w0);
    for (size_t i = 0u; i < half_points; ++i) {
        double w = w0 * exp(log_ratio * (double)i / (double)(half_points - 1u));
        /* Small RHP indentation sigma = 1e-5 * w if jw-axis poles exist */
        double sigma = out->has_jw_axis_poles ? (1.0e-4 * (w + 1.0e-3)) : 0.0;
        cplx val;
        if (ctrl_tf_eval(open_loop, cplx_make(sigma, w), &val) != RATA_OK || !cplx_is_finite(val)) {
            val = cplx_make(r_max, 0.0);
        }
        double m = cplx_abs(val);
        if (m > r_max) {
            val = cplx_scale(val, r_max / m);
        }
        rp[i] = val.re;
        ip[i] = val.im;

        size_t rev = half_points - 1u - i;
        rn[rev] = val.re;
        in[rev] = -val.im;
    }

    out->half_len = half_points;
    out->re_pos = rp;
    out->im_pos = ip;
    out->re_neg = rn;
    out->im_neg = in;
    return RATA_OK;
}

static void solve_char_roots_at_k(const RataCtrlTf *ol,
                                  double k_gain,
                                  size_t max_deg,
                                  cplx *roots_out,
                                  size_t *count_out,
                                  RataArena *scratch) {
    double c_asc[RATA_CTRL_MAX_COEFFS];
    for (size_t i = 0u; i <= max_deg; ++i) {
        double dv = (i <= ol->den_deg) ? ol->den[i] : 0.0;
        double nv = (i <= ol->num_deg) ? ol->num[i] : 0.0;
        c_asc[i] = dv + k_gain * nv;
    }
    double pbuf[RATA_CTRL_MAX_COEFFS];
    RataPoly p;
    poly_init(&p, pbuf, RATA_CTRL_MAX_COEFFS, c_asc, max_deg + 1u);
    poly_trim(&p, 1.0e-13);
    *count_out = 0u;
    if (p.deg > 0u) {
        (void)poly_roots(&p, roots_out, RATA_CTRL_MAX_ORDER, count_out, scratch);
    }
}

RataStatus ctrl_root_locus(const RataCtrlTf *open_loop,
                           double k_max,
                           double k_active,
                           size_t num_gains,
                           RataCtrlRootLocus *out,
                           RataArena *arena) {
    if (open_loop == NULL || out == NULL || arena == NULL || num_gains < 4u) {
        return RATA_ERR_INVALID_ARG;
    }
    size_t nb = (open_loop->den_deg > open_loop->num_deg)
                    ? open_loop->den_deg
                    : open_loop->num_deg;
    if (nb == 0u) {
        return RATA_ERR_INVALID_ARG;
    }
    if (!isfinite(k_max) || k_max <= 0.0) {
        k_max = 50.0;
    }
    if (!isfinite(k_active) || k_active < 0.0) {
        k_active = 1.0;
    }

    memset(out, 0, sizeof(*out));
    double *gs = (double *)rata_arena_alloc(arena, num_gains * sizeof(double), 8u);
    double *bre = (double *)rata_arena_alloc(arena, nb * num_gains * sizeof(double), 8u);
    double *bim = (double *)rata_arena_alloc(arena, nb * num_gains * sizeof(double), 8u);
    if (gs == NULL || bre == NULL || bim == NULL) {
        return RATA_ERR_OUT_OF_MEMORY;
    }

    /* Asymptote centroid sigma_a = (sum(poles) - sum(zeros)) / (n - m) */
    size_t mark = rata_arena_mark(arena);
    RataCtrlPoleZero pz;
    if (ctrl_poles_zeros(open_loop, &pz, arena) == RATA_OK) {
        if (open_loop->den_deg > open_loop->num_deg) {
            out->num_asymptotes = open_loop->den_deg - open_loop->num_deg;
            double sp_sum = 0.0;
            double sz_sum = 0.0;
            for (size_t i = 0u; i < pz.num_poles; ++i) { sp_sum += pz.poles[i].re; }
            for (size_t i = 0u; i < pz.num_zeros; ++i) { sz_sum += pz.zeros[i].re; }
            out->centroid_sigma = (sp_sum - sz_sum) / (double)out->num_asymptotes;
        }
    }

    cplx prev_roots[RATA_CTRL_MAX_ORDER];
    memset(prev_roots, 0, sizeof(prev_roots));

    for (size_t g = 0u; g < num_gains; ++g) {
        /* Quadratic/smooth ramp from 0 to k_max gives dense resolution near K=0 breakaways */
        double u = (double)g / (double)(num_gains - 1u);
        double kg = k_max * (0.25 * u + 0.75 * u * u);
        gs[g] = kg;

        cplx cur[RATA_CTRL_MAX_ORDER];
        size_t n_cur = 0u;
        solve_char_roots_at_k(open_loop, kg, nb, cur, &n_cur, arena);
        while (n_cur < nb) {
            cur[n_cur] = (g > 0u) ? prev_roots[n_cur] : cplx_zero();
            n_cur++;
        }

        if (g == 0u) {
            for (size_t b = 0u; b < nb; ++b) {
                prev_roots[b] = cur[b];
                bre[b * num_gains + g] = cur[b].re;
                bim[b * num_gains + g] = cur[b].im;
            }
        } else {
            bool used[RATA_CTRL_MAX_ORDER];
            memset(used, 0, sizeof(used));
            for (size_t b = 0u; b < nb; ++b) {
                size_t best_j = 0u;
                double best_d = 1.0e300;
                for (size_t j = 0u; j < nb; ++j) {
                    if (!used[j]) {
                        double d = cplx_abs2(cplx_sub(cur[j], prev_roots[b]));
                        if (d < best_d) {
                            best_d = d;
                            best_j = j;
                        }
                    }
                }
                used[best_j] = true;
                prev_roots[b] = cur[best_j];
                bre[b * num_gains + g] = cur[best_j].re;
                bim[b * num_gains + g] = cur[best_j].im;
            }
        }
    }

    /* Solve closed-loop poles at active gain K */
    solve_char_roots_at_k(open_loop, k_active, nb, out->active_poles, &out->num_active_poles, arena);
    bool has_rhp = false;
    bool has_jw = false;
    bool repeated_jw = false;
    for (size_t i = 0u; i < out->num_active_poles; ++i) {
        if (out->active_poles[i].re > 1.0e-7) {
            has_rhp = true;
        } else if (fabs(out->active_poles[i].re) <= 1.0e-7) {
            has_jw = true;
            for (size_t j = 0u; j < i; ++j) {
                if (fabs(out->active_poles[j].re) <= 1.0e-7 &&
                    cplx_abs(cplx_sub(out->active_poles[i], out->active_poles[j])) <= 1.0e-4) {
                    repeated_jw = true;
                }
            }
        }
    }
    out->active_stability = (has_rhp || repeated_jw)
                                ? CTRL_UNSTABLE
                                : (has_jw ? CTRL_MARGINAL : CTRL_STABLE);
    rata_arena_restore(arena, mark);

    out->num_branches = nb;
    out->num_gains = num_gains;
    out->gains = gs;
    out->branch_re = bre;
    out->branch_im = bim;
    return RATA_OK;
}
