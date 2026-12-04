#ifndef RATA_ENGINES_CTRL_DIAGRAM_H
#define RATA_ENGINES_CTRL_DIAGRAM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/status.h"
#include "engines/calc_steps.h"
#include "engines/ctrl_sys.h"

#define CTRL_DIAG_MAX_NODES 20u
#define CTRL_DIAG_MAX_EDGES 36u
#define CTRL_DIAG_NAME_MAX  20u

typedef enum RataCtrlNodeKind {
    CTRL_NODE_INPUT   = 0, /* Reference input source R(s) */
    CTRL_NODE_SUM     = 1, /* Summing junction Sigma (+/- incoming edges) */
    CTRL_NODE_PICKOFF = 2, /* Signal pickoff / branch node */
    CTRL_NODE_BLOCK   = 3, /* Transfer-function block [G(s)] / [H(s)] / [C(s)] */
    CTRL_NODE_OUTPUT  = 4  /* Controlled output sink Y(s) */
} RataCtrlNodeKind;

typedef enum RataCtrlBlockDefKind {
    CTRL_BLK_TF      = 0, /* Rational polynomial N(s) / D(s) in descending powers of s */
    CTRL_BLK_ZPK     = 1, /* Zero-Pole-Gain K * prod(s - z_i) / prod(s - p_k) */
    CTRL_BLK_PID     = 2, /* Filtered PID Kp + Ki/s + Kd*s/(tau_d*s + 1) */
    CTRL_BLK_CIRCUIT = 3  /* Gain * G_circ(s) live-linked from the Circuit Builder */
} RataCtrlBlockDefKind;

typedef enum RataDiagramPreset {
    DIAG_PRESET_GH_LOOP       = 0, /* Classic R -> Sigma -> G(s) -> Y with -H(s) feedback */
    DIAG_PRESET_PID_SERVO     = 1, /* R -> Sigma -> C_PID(s) -> G(s) -> Y unity feedback */
    DIAG_PRESET_INNER_OUTER   = 2, /* Multi-loop inner velocity H1 + outer position loop */
    DIAG_PRESET_FEEDFORWARD   = 3, /* Parallel feedforward G_ff(s) + feedback loop */
    DIAG_PRESET_CIRCUIT_LOOP  = 4, /* Circuit-derived compensator/plant in closed loop */
    DIAG_PRESET_COUNT         = 5
} RataDiagramPreset;

typedef struct RataDiagramNode {
    RataCtrlNodeKind kind;
    char name[CTRL_DIAG_NAME_MAX];
    float x;
    float y;
    /* Block transfer-function parameters (used when kind == CTRL_NODE_BLOCK): */
    RataCtrlBlockDefKind def_kind;
    char num_str[96];
    char den_str[96];
    char zeros_str[96];
    char poles_str[96];
    double gain;
    double kp;
    double ki;
    double kd;
    double tau_d;
} RataDiagramNode;

typedef struct RataDiagramEdge {
    int32_t from_idx;
    int32_t to_idx;
    int32_t sign;       /* +1 or -1 */
    float arc_offset;   /* 0 = straight; >0 curves down (feedback); <0 curves up (feedforward) */
} RataDiagramEdge;

/* Caller-owned visual G & H block-diagram graph (Digital-FSM-inspired node & edge model). */
typedef struct RataCtrlDiagram {
    RataDiagramNode nodes[CTRL_DIAG_MAX_NODES];
    size_t node_count;
    RataDiagramEdge edges[CTRL_DIAG_MAX_EDGES];
    size_t edge_count;
} RataCtrlDiagram;

typedef struct RataDiagramSolveResult {
    RataCtrlTf open_loop;          /* Loop-break return ratio L(s) (or T(s) if no feedback loop) */
    RataCtrlTf closed_loop;        /* Exact overall transfer function T(s) = Y(s) / R(s) */
    RataCtrlTf block_tfs[CTRL_DIAG_MAX_NODES];
    bool has_feedback_loop;
} RataDiagramSolveResult;

const char *ctrl_diagram_preset_name(RataDiagramPreset p);

void ctrl_diagram_load_preset(RataCtrlDiagram *diag, RataDiagramPreset preset);

int32_t ctrl_diagram_add_node(RataCtrlDiagram *diag,
                              RataCtrlNodeKind kind,
                              const char *name,
                              float x,
                              float y);
int32_t ctrl_diagram_add_edge(RataCtrlDiagram *diag,
                              int32_t from_idx,
                              int32_t to_idx,
                              int32_t sign,
                              float arc_offset);
void ctrl_diagram_remove_edge(RataCtrlDiagram *diag, size_t edge_idx);
void ctrl_diagram_remove_node(RataCtrlDiagram *diag, size_t node_idx);

/* Resolves a single `CTRL_NODE_BLOCK` into its transfer function `tf_out`.
 * `circuit_tf` may be NULL if `node->def_kind != CTRL_BLK_CIRCUIT`. */
RataStatus ctrl_diagram_eval_block(const RataDiagramNode *node,
                                   const RataCtrlTf *circuit_tf,
                                   RataCtrlTf *tf_out,
                                   RataArena *scratch);

/* Reduces an arbitrary directed G & H block diagram with summing junctions, pickoffs,
 * inner/outer feedback loops, and feedforward paths to exact minimal L(s) and T(s) = Y(s)/R(s). */
RataStatus ctrl_diagram_solve(const RataCtrlDiagram *diag,
                              const RataCtrlTf *circuit_tf,
                              RataDiagramSolveResult *out,
                              RataCalcSheet *sheet_out,
                              char *err_buf,
                              size_t err_cap,
                              RataArena *scratch);

#endif /* RATA_ENGINES_CTRL_DIAGRAM_H */
