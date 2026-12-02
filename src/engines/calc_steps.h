#ifndef RATA_ENGINES_CALC_STEPS_H
#define RATA_ENGINES_CALC_STEPS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/status.h"

/* Exact 2019 SI / CODATA physical constants and IEEE reference noise temperature. */
#define CALC_SI_C    299792458.0        /* Speed of light in vacuum (m/s, exact) */
#define CALC_SI_KB   1.380649e-23       /* Boltzmann constant k_B (J/K, exact) */
#define CALC_SI_QE   1.602176634e-19    /* Elementary charge q_e (C, exact) */
#define CALC_SI_ETA0 376.730313668      /* Free-space wave impedance eta_0 (Ohm) */
#define CALC_SI_T0   290.0              /* Standard IEEE noise reference temperature (K) */

#define CALC_SHEET_MAX_GIVENS  10u
#define CALC_SHEET_MAX_STEPS   8u
#define CALC_TEXT_MAX          160u
#define CALC_MARKUP_MAX        192u
#define CALC_UNIT_MAX          24u

#define CALC_NOTEBOOK_MAX_VARS  64u
#define CALC_NOTEBOOK_MAX_LINES 64u
#define CALC_IDENT_MAX          32u

typedef struct RataCalcGiven {
    char symbol[32];
    char value_str[64];
} RataCalcGiven;

typedef struct RataCalcStep {
    char title[96];
    char formula[CALC_MARKUP_MAX];
    char subst[CALC_TEXT_MAX];
    char result_str[64];
    double result_val;
    char unit[CALC_UNIT_MAX];
} RataCalcStep;

/* Caller-owned Given -> Formula -> Substitution -> Result derivation sheet. */
typedef struct RataCalcSheet {
    char heading[96];
    char assumption[CALC_TEXT_MAX];
    RataCalcGiven givens[CALC_SHEET_MAX_GIVENS];
    size_t given_count;
    RataCalcStep steps[CALC_SHEET_MAX_STEPS];
    size_t step_count;
} RataCalcSheet;

typedef struct RataCalcVarBinding {
    char name[CALC_IDENT_MAX];
    double value;
    bool is_user;
} RataCalcVarBinding;

typedef struct RataCalcLineResult {
    size_t line_no;
    char lhs[CALC_IDENT_MAX];
    char expr_text[128];
    double value;
    char formatted[64];
} RataCalcLineResult;

/* Caller-owned evaluation output for multi-statement EE scratchpad notebook. */
typedef struct RataCalcNotebook {
    RataCalcVarBinding vars[CALC_NOTEBOOK_MAX_VARS];
    size_t var_count;
    RataCalcLineResult results[CALC_NOTEBOOK_MAX_LINES];
    size_t result_count;
    double last_value;
    bool has_value;
    size_t err_line;
    char err_msg[128];
} RataCalcNotebook;

typedef enum RataRfPowerUnit {
    RF_UNIT_DBM   = 0,
    RF_UNIT_DBW   = 1,
    RF_UNIT_WATTS = 2,
    RF_UNIT_VRMS  = 3,
    RF_UNIT_VPK   = 4
} RataRfPowerUnit;

typedef struct RataRfNoiseInput {
    RataRfPowerUnit power_unit;
    double signal_level;
    double r_ohm;
    double temp_k;
    double bw_hz;
    double nf_db;
    double bit_rate_bps;
} RataRfNoiseInput;

typedef struct RataRfNoiseResult {
    double p_watts;
    double p_dbw;
    double p_dbm;
    double v_rms;
    double v_pk;
    double noise_factor_lin;
    double te_kelvin;
    double t_sys_kelvin;
    double n0_source_w_hz;
    double n0_sys_w_hz;
    double n0_sys_dbm_hz;
    double noise_watts;
    double noise_dbm;
    double v_noise_rms;
    double snr_lin;
    double snr_db;
    double eb_n0_lin;
    double eb_n0_db;
} RataRfNoiseResult;

/* Formats `val` using engineering SI prefixes (`f`, `p`, `n`, `u`, `m`, ``, `k`, `M`, `G`, `T`)
 * into caller-owned `buf` of size `buf_cap` (falling back to scientific notation outside f..T). */
void calc_format_si(double val, const char *unit, char *buf, size_t buf_cap);

/* Derivation sheet construction helpers (caller owns `sheet`). */
void calc_sheet_init(RataCalcSheet *sheet, const char *heading, const char *assumption);
RataStatus calc_sheet_add_given(RataCalcSheet *sheet, const char *symbol, const char *value_str);
RataStatus calc_sheet_add_given_si(RataCalcSheet *sheet,
                                   const char *symbol,
                                   double val,
                                   const char *unit);
RataStatus calc_sheet_add_step(RataCalcSheet *sheet,
                               const char *title,
                               const char *formula,
                               const char *subst,
                               double result_val,
                               const char *result_str,
                               const char *unit);
RataStatus calc_sheet_add_step_si(RataCalcSheet *sheet,
                                  const char *title,
                                  const char *formula,
                                  const char *subst,
                                  double result_val,
                                  const char *unit);

/* Evaluates a multi-statement EE scratchpad script (`;` and `\n` separators, `#` and `//` line
 * comments stripped before `;` split). Pre-binds SI constants (`c`, `k_B`, `q_e`, `eta0`, `T0`),
 * protects reserved mathematical constants (`pi`, `PI`, `e`) from reassignment, and allows user
 * circuit variables (including `c = 100e-12`). Uses `scratch` for temporary ASTs (restoring mark)
 * and writes all outputs into caller-owned `out`. */
RataStatus calc_eval_notebook(const char *src,
                              size_t len,
                              RataCalcNotebook *out,
                              RataArena *scratch);
RataStatus calc_eval_notebook_cstr(const char *src,
                                   RataCalcNotebook *out,
                                   RataArena *scratch);

/* Solves RF power/voltage conversions, Johnson-Nyquist thermal noise density N0 = k_B*T,
 * receiver Noise Figure F & effective temperature Te = T0*(F - 1), SNR, and Eb/N0.
 * Writes results to caller-owned `out` and optional derivation steps to `sheet_out`. */
RataStatus calc_solve_rf_noise(const RataRfNoiseInput *in,
                               RataRfNoiseResult *out,
                               RataCalcSheet *sheet_out);

#endif /* RATA_ENGINES_CALC_STEPS_H */
