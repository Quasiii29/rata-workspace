#ifndef RATA_ENGINES_CTRL_SYS_H
#define RATA_ENGINES_CTRL_SYS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/cplx.h"
#include "core/poly.h"
#include "core/status.h"

#define RATA_CTRL_MAX_ORDER  24u
#define RATA_CTRL_MAX_COEFFS 25u
#define RATA_CTRL_MAX_SS_DIM 8u
#define RATA_ROUTH_MAX_COLS  14u

/* Continuous-time rational transfer function G(s) = N(s) / D(s).
 * Stored in ascending powers of s (num[0] + num[1]*s + ... + num[num_deg]*s^num_deg)
 * for direct interoperability with RataPoly, while parsing/formatting uses textbook
 * descending powers of s (e.g. "1, 4, 25" -> s^2 + 4*s + 25). */
typedef struct RataCtrlTf {
    double num[RATA_CTRL_MAX_COEFFS];
    size_t num_deg;
    double den[RATA_CTRL_MAX_COEFFS];
    size_t den_deg;
} RataCtrlTf;

/* SISO continuous-time state-space x_dot = A*x + B*u, y = C*x + D*u (n in [0, 8]). */
typedef struct RataCtrlStateSpace {
    size_t n;
    double A[RATA_CTRL_MAX_SS_DIM * RATA_CTRL_MAX_SS_DIM];
    double B[RATA_CTRL_MAX_SS_DIM];
    double C[RATA_CTRL_MAX_SS_DIM];
    double D;
} RataCtrlStateSpace;

typedef enum RataCtrlStability {
    CTRL_STABLE   = 0, /* All poles strictly in open LHP (Re(p) < 0) */
    CTRL_MARGINAL = 1, /* Max Re(p) == 0 and all jw-axis poles are simple */
    CTRL_UNSTABLE = 2  /* Any RHP pole (Re(p) > 0) or repeated jw-axis pole */
} RataCtrlStability;

typedef struct RataCtrlPoleZero {
    cplx zeros[RATA_CTRL_MAX_ORDER];
    size_t num_zeros;
    cplx poles[RATA_CTRL_MAX_ORDER];
    size_t num_poles;
    double high_freq_gain;      /* Leading coeff ratio num[num_deg] / den[den_deg] */
    double dc_gain;             /* G(0) when finite */
    bool dc_gain_finite;
    bool is_proper;             /* num_deg <= den_deg */
    bool is_strictly_proper;    /* num_deg < den_deg */
    double max_real_part;
    double dominant_wn;         /* Natural frequency |p| of least-damped pole (rad/s) */
    double dominant_zeta;       /* Damping ratio -Re(p)/|p| of least-damped pole */
    RataCtrlStability stability;
} RataCtrlPoleZero;

/* Routh-Hurwitz stability table for D(s) = a_n*s^n + ... + a_0. */
typedef struct RataRouthTable {
    size_t deg;
    size_t num_rows;                        /* deg + 1 */
    size_t num_cols;                        /* (deg + 2) / 2 */
    double cells[RATA_CTRL_MAX_COEFFS][RATA_ROUTH_MAX_COLS];
    int32_t row_powers[RATA_CTRL_MAX_COEFFS]; /* n, n-1, ..., 0 */
    int32_t sign_changes;                   /* Number of RHP roots */
    bool used_eps_shift;                    /* First-column zero replaced by +eps */
    bool used_aux_deriv;                    /* Entire zero row replaced by dA(s)/ds */
    RataCtrlStability stability;
} RataRouthTable;

/* Unity-feedback steady-state error & static error constants for open-loop L(s). */
typedef struct RataCtrlSse {
    bool cl_stable;             /* Final Value Theorem valid iff closed-loop 1+L(s) is stable */
    int32_t system_type;        /* Net pole multiplicity at s = 0 in L(s) */
    double kp;                  /* Position constant lim_{s->0} L(s) (INFINITY if type >= 1) */
    double kv;                  /* Velocity constant lim_{s->0} s*L(s) */
    double ka;                  /* Acceleration constant lim_{s->0} s^2*L(s) */
    double ess_step;            /* Unit step steady-state error 1 / (1 + Kp) */
    double ess_ramp;            /* Unit ramp steady-state error 1 / Kv */
    double ess_parabola;        /* Unit parabola (0.5*t^2) steady-state error 1 / Ka */
} RataCtrlSse;

/* Initializes transfer function from descending-power s coefficients.
 * Normalizes leading denominator coefficient to +1.0 when possible. */
RataStatus ctrl_tf_from_descending(const double *num_desc,
                                   size_t num_len,
                                   const double *den_desc,
                                   size_t den_len,
                                   RataCtrlTf *out);

/* Initializes transfer function from ascending-power RataPoly numerator and denominator. */
RataStatus ctrl_tf_from_polys(const RataPoly *num, const RataPoly *den, RataCtrlTf *out);

/* Copies numerator and denominator into RataPoly structs allocated in `arena`. */
RataStatus ctrl_tf_to_polys(const RataCtrlTf *tf,
                            RataPoly *num_out,
                            RataPoly *den_out,
                            RataArena *arena);

/* Parses descending-power polynomial strings (e.g. "1, 4, 25") into `out`. */
RataStatus ctrl_tf_parse_descending(const char *num_str,
                                    const char *den_str,
                                    RataCtrlTf *out);

/* Formats a descending-power s polynomial (e.g. "s^2 + 4 s + 25") into caller-owned `buf`. */
void ctrl_format_poly_s(const double *asc, size_t deg, char *buf, size_t buf_cap);

/* Parses comma/semicolon-separated real or complex roots (e.g. "-2, -1+3j, -1-3j"). */
RataStatus ctrl_parse_cplx_list(const char *text,
                                cplx *roots_out,
                                size_t cap,
                                size_t *count_out);

/* Builds G(s) = gain * prod(s - zeros[i]) / prod(s - poles[k]). Uses `scratch` (restores mark). */
RataStatus ctrl_tf_from_zpk(const cplx *zeros,
                            size_t num_zeros,
                            const cplx *poles,
                            size_t num_poles,
                            double gain,
                            RataCtrlTf *out,
                            RataArena *scratch);

/* Synthesizes prototype 2nd-order system from percent overshoot (%OS in (0,100)) and
 * 2% settling time Ts > 0 (or direct zeta >= 0, wn > 0).
 * Stores open-loop L(s) = wn^2 / (s*(s + 2*zeta*wn)) and closed-loop T(s) = wn^2 / (s^2 + 2*zeta*wn*s + wn^2). */
RataStatus ctrl_tf_from_specs(double overshoot_pct,
                              double settling_s,
                              bool use_direct_zeta_wn,
                              double direct_zeta,
                              double direct_wn,
                              double *zeta_out,
                              double *wn_out,
                              RataCtrlTf *open_loop_out,
                              RataCtrlTf *closed_loop_out);

/* Converts SISO state-space (A, B, C, D) -> G(s) = C*(sI - A)^-1*B + D via Faddeev-LeVerrier. */
RataStatus ctrl_tf_from_ss(const RataCtrlStateSpace *ss, RataCtrlTf *out);

/* Converts proper G(s) (num_deg <= den_deg) into controllable canonical state-space (A, B, C, D). */
RataStatus ctrl_tf_to_ss(const RataCtrlTf *tf, RataCtrlStateSpace *ss_out);

/* Evaluates G(s) at complex frequency s. */
RataStatus ctrl_tf_eval(const RataCtrlTf *tf, cplx s, cplx *val_out);

/* Computes continuous-time poles, zeros, DC gain, properness, and OLHP stability. */
RataStatus ctrl_poles_zeros(const RataCtrlTf *tf, RataCtrlPoleZero *pz_out, RataArena *scratch);

/* Builds the Routh-Hurwitz table for characteristic polynomial D(s) of `tf`. */
RataStatus ctrl_routh_table(const RataCtrlTf *tf, RataRouthTable *routh_out, RataArena *scratch);

/* Computes unity-feedback closed-loop stability, system type, Kp/Kv/Ka, and steady-state errors. */
RataStatus ctrl_steady_state_error(const RataCtrlTf *open_loop,
                                   RataCtrlSse *sse_out,
                                   RataArena *scratch);

const char *ctrl_stability_str(RataCtrlStability s);

#endif /* RATA_ENGINES_CTRL_SYS_H */
