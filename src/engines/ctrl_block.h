#ifndef RATA_ENGINES_CTRL_BLOCK_H
#define RATA_ENGINES_CTRL_BLOCK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/status.h"
#include "engines/calc_steps.h"
#include "engines/ctrl_sys.h"

#define CTRL_NETLIST_MAX_BLOCKS 32u
#define CTRL_BLOCK_NAME_MAX     32u

typedef struct RataCtrlNamedBlock {
    char name[CTRL_BLOCK_NAME_MAX];
    RataCtrlTf tf;
} RataCtrlNamedBlock;

/* Caller-owned result of evaluating a rational-polynomial block-diagram netlist. */
typedef struct RataCtrlNetlistResult {
    RataCtrlNamedBlock blocks[CTRL_NETLIST_MAX_BLOCKS];
    size_t block_count;
    RataCtrlTf final_tf;
    char final_name[CTRL_BLOCK_NAME_MAX];
    size_t err_line;
    char err_msg[128];
} RataCtrlNetlistResult;

/* Cancels common real or complex-conjugate pole-zero pairs within `tol` (e.g. 1e-6). */
RataStatus ctrl_tf_minreal(RataCtrlTf *tf, double tol, RataArena *scratch);

/* Builds continuous-time PID transfer function C(s) = Kp + Ki/s + Kd*s/(tau_d*s + 1). */
RataStatus ctrl_pid_tf(double kp, double ki, double kd, double tau_d, RataCtrlTf *out);

/* Rational-polynomial block-diagram interconnections (writes reduced TF to `out`). */
RataStatus ctrl_block_series(const RataCtrlTf *g1,
                             const RataCtrlTf *g2,
                             RataCtrlTf *out,
                             RataArena *scratch);

RataStatus ctrl_block_parallel(const RataCtrlTf *g1,
                               const RataCtrlTf *g2,
                               double sign_g2,
                               RataCtrlTf *out,
                               RataArena *scratch);

RataStatus ctrl_block_feedback(const RataCtrlTf *g,
                               const RataCtrlTf *h,
                               bool negative_feedback,
                               RataCtrlTf *out,
                               RataArena *scratch);

/* Evaluates a multi-statement block-diagram reduction netlist (`#` and `//` comments,
 * `;` / `\n` statements, supporting `tf(num; den)`, `pid(Kp, Ki, Kd[, tau])`, `series(A, B)`,
 * `parallel(A, B)`, `diff(A, B)`, `feedback(G, H)`, `posfeedback(G, H)`, scalar gains like `1`,
 * and nested block expressions). Uses `scratch` (restoring mark) and writes `out`. */
RataStatus ctrl_eval_block_netlist(const char *src,
                                   size_t len,
                                   RataCtrlNetlistResult *out,
                                   RataCalcSheet *sheet_out,
                                   RataArena *scratch);
RataStatus ctrl_eval_block_netlist_cstr(const char *src,
                                        RataCtrlNetlistResult *out,
                                        RataCalcSheet *sheet_out,
                                        RataArena *scratch);

/* Solves an `n x (n + 1)` augmented linear system over rational transfer functions `aug`
 * (modified in place) via minimum-degree-pivot Gaussian elimination, storing `n` rational
 * solutions in caller-owned `sol_out`. Returns `RATA_ERR_SINGULAR` on algebraic singularity. */
RataStatus ctrl_tf_solve_linear(RataCtrlTf *aug,
                                size_t n,
                                RataCtrlTf *sol_out,
                                RataArena *scratch);

#endif /* RATA_ENGINES_CTRL_BLOCK_H */
