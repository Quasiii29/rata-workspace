#ifndef RATA_ENGINES_CTRL_RESPONSE_H
#define RATA_ENGINES_CTRL_RESPONSE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/cplx.h"
#include "core/status.h"
#include "engines/ctrl_sys.h"

typedef struct RataCtrlStepSpecs {
    double y_final;
    double peak_val;
    double peak_time_s;
    double overshoot_pct;
    double rise_time_s;
    double settling_time_2pct_s;
    bool specs_valid;
} RataCtrlStepSpecs;

/* Time-domain response arrays allocated in caller's `arena`. */
typedef struct RataCtrlTimeResp {
    size_t len;
    double *t_s;
    double *y;
    double direct_impulse_weight; /* Non-zero D*delta(t) weight for biproper impulse response */
    bool diverged;
    RataCtrlStepSpecs specs;
} RataCtrlTimeResp;

/* Bode response arrays allocated in caller's `arena`. */
typedef struct RataCtrlBode {
    size_t len;
    double *omega_rad_s;
    double *mag_db;
    double *phase_deg;
    bool has_jw_pole_clamped;
    bool has_gain_crossover;
    double w_gc_rad_s;
    double phase_margin_deg;
    bool has_phase_crossover;
    double w_pc_rad_s;
    double gain_margin_db; /* INFINITY when has_phase_crossover is false */
} RataCtrlBode;

/* Nyquist contour arrays allocated in caller's `arena`. */
typedef struct RataCtrlNyquist {
    size_t half_len;
    double *re_pos;        /* w: 0+ -> +inf */
    double *im_pos;
    double *re_neg;        /* w: -inf -> 0- (conjugate mirror) */
    double *im_neg;
    int32_t open_rhp_poles;    /* P */
    int32_t closed_rhp_poles;  /* Z (for unity negative feedback 1 + L(s) = 0) */
    int32_t net_encirclements; /* N = Z - P clockwise encirclements of -1 + j0 */
    bool has_jw_axis_poles;    /* True when L(s) has poles on jw-axis requiring indentation */
    bool cl_stable;
} RataCtrlNyquist;

/* Root locus branches allocated in caller's `arena`:
 * branch `b` (0 .. num_branches-1) has `num_gains` points at offset `b * num_gains`. */
typedef struct RataCtrlRootLocus {
    size_t num_branches;
    size_t num_gains;
    double *gains;
    double *branch_re;
    double *branch_im;
    size_t num_asymptotes;     /* |den_deg - num_deg| */
    double centroid_sigma;     /* (sum(poles) - sum(zeros)) / (n - m) */
    cplx active_poles[RATA_CTRL_MAX_ORDER];
    size_t num_active_poles;
    RataCtrlStability active_stability;
} RataCtrlRootLocus;

/* Suggests a representative simulation horizon T_final (seconds) for `tf`. */
double ctrl_suggest_horizon(const RataCtrlTf *tf, RataArena *scratch);

/* Exact matrix-exponential unit-step and unit-impulse time responses of proper `tf`.
 * Pass `t_final <= 0` to auto-select horizon. Allocates `t_s` and `y` in `arena`. */
RataStatus ctrl_step_response(const RataCtrlTf *tf,
                              double t_final,
                              size_t num_points,
                              RataCtrlTimeResp *out,
                              RataArena *arena);

RataStatus ctrl_impulse_response(const RataCtrlTf *tf,
                                 double t_final,
                                 size_t num_points,
                                 RataCtrlTimeResp *out,
                                 RataArena *arena);

/* Evaluates Bode magnitude (dB), continuous unwrapped phase (deg), and Gain/Phase margins.
 * Pass `w_min <= 0` or `w_max <= w_min` for automatic corner-frequency decade bounds. */
RataStatus ctrl_bode(const RataCtrlTf *open_loop,
                     double w_min,
                     double w_max,
                     size_t num_points,
                     RataCtrlBode *out,
                     RataArena *arena);

/* Evaluates Nyquist contour L(jw) + Cauchy P/Z/N stability summary. */
RataStatus ctrl_nyquist(const RataCtrlTf *open_loop,
                        double w_min,
                        double w_max,
                        size_t half_points,
                        double clamp_radius,
                        RataCtrlNyquist *out,
                        RataArena *arena);

/* Computes matched continuous root-locus branches of D(s) + K*N(s) = 0 for K in [0, k_max],
 * plus closed-loop poles at `k_active`. Allocates branch arrays in `arena`. */
RataStatus ctrl_root_locus(const RataCtrlTf *open_loop,
                           double k_max,
                           double k_active,
                           size_t num_gains,
                           RataCtrlRootLocus *out,
                           RataArena *arena);

#endif /* RATA_ENGINES_CTRL_RESPONSE_H */
