#ifndef RATA_UI_RATALOOP_H
#define RATA_UI_RATALOOP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/status.h"
#include "engines/calc_steps.h"
#include "engines/ctrl_block.h"
#include "engines/ctrl_circuit.h"
#include "engines/ctrl_diagram.h"
#include "engines/ctrl_response.h"
#include "engines/ctrl_sys.h"
#include "engines/project_file.h"
#include "raylib.h"
#include "ui/ui_plot.h"
#include "ui/ui_workspace.h"

typedef enum RataLoopTab {
    RL_TAB_DIAGRAM   = 0, /* Interactive G & H Block-Diagram Canvas (Digital-FSM style) */
    RL_TAB_CIRCUIT   = 1, /* Interactive RLC + Op-Amp + DC-Motor Circuit -> G(s) Builder */
    RL_TAB_TIME      = 2, /* Step & Impulse Responses */
    RL_TAB_BODE      = 3, /* Bode Magnitude, Phase, GM & PM */
    RL_TAB_NYQUIST   = 4, /* Polar Nyquist & Cauchy Z = N + P */
    RL_TAB_RLOCUS    = 5, /* Evan's Root Locus 1 + K*L(s) = 0 */
    RL_TAB_ROUTH_SSE = 6, /* Routh-Hurwitz Array & Steady-State Error */
    RL_TAB_COUNT     = 7
} RataLoopTab;

typedef enum RataLoopModelSource {
    RL_SRC_DIAGRAM = 0, /* Primary: Visual G & H Block Diagram (blocks can link to Circuit!) */
    RL_SRC_CIRCUIT = 1, /* Standalone Circuit G_circ(s) with unity negative feedback */
    RL_SRC_DIRECT  = 2  /* Direct Mathematical Input: TF(s), ZPK, State-Space, 2nd-Ord Specs */
} RataLoopModelSource;

typedef enum RataLoopDirectKind {
    RL_DIR_TF    = 0,
    RL_DIR_ZPK   = 1,
    RL_DIR_SS    = 2,
    RL_DIR_SPECS = 3
} RataLoopDirectKind;

/* Resolved open-loop L(s), closed-loop T(s), and active circuit G_circ(s) for the workspace. */
typedef struct RataLoopResolved {
    bool valid;
    bool circ_valid;
    RataCtrlTf circ_tf;
    char circ_err[128];
    RataCalcSheet circ_sheet;
    RataCtrlTf open_loop;
    RataCtrlTf closed_loop;
    char err_msg[128];
    RataCalcSheet sheet;
} RataLoopResolved;

/* Full RataLoop workspace state (caller-owned; zero hidden globals). */
typedef struct RataLoopState {
    int active_tab;
    int model_source;         /* RataLoopModelSource */

    /* Interactive G & H Block Diagram (Digital-FSM-style canvas state) */
    RataCtrlDiagram diagram;
    int32_t diag_sel_node;    /* Selected diagram node index, or -1 */
    int32_t diag_sel_edge;    /* Selected diagram edge index, or -1 */
    int32_t diag_drag_node;   /* Node currently being left-dragged, or -1 */
    int32_t diag_drag_edge;   /* Edge arc handle currently being dragged, or -1 */
    Vector2 diag_drag_offset;
    int32_t diag_wire_from;   /* Source node during right-drag / Shift+drag wiring, or -1 */
    Vector2 diag_wire_mouse;
    bool diag_ctx_open;       /* Right-click empty-canvas quick-create popup */
    Vector2 diag_ctx_screen;
    Vector2 diag_ctx_world;
    Vector2 diag_pan;
    float diag_zoom;
    bool diag_panning;
    Vector2 diag_pan_mouse0;
    Vector2 diag_pan_start;

    /* Interactive RLC + Op-Amp + DC-Motor Schematic Builder */
    RataCtrlCircuit circuit;
    int circ_tool_kind;       /* RataCircuitCompKind placed on node-to-node wire drag */
    int32_t circ_sel_comp;    /* Selected component index, or -1 */
    int32_t circ_sel_node;    /* Selected circuit node index, or -1 */
    int32_t circ_drag_node;   /* Circuit node currently being left-dragged, or -1 */
    Vector2 circ_drag_offset;
    int32_t circ_wire_from;   /* Source circuit node during right-drag / Shift+drag, or -1 */
    Vector2 circ_wire_mouse;
    Vector2 circ_pan;
    float circ_zoom;
    bool circ_panning;
    Vector2 circ_pan_mouse0;
    Vector2 circ_pan_start;
    char circ_motor_la_str[24];
    char circ_motor_kt_str[24];
    char circ_motor_j_str[24];
    char circ_motor_b_str[24];

    /* Direct Mathematical Fallback Mode (TF, ZPK, State-Space, 2nd-Order Specs) */
    int direct_kind;          /* RataLoopDirectKind */
    char tf_num_str[128];
    char tf_den_str[128];
    char zpk_zeros_str[128];
    char zpk_poles_str[128];
    double zpk_gain;
    int ss_dim;
    char ss_a_str[192];
    char ss_b_str[96];
    char ss_c_str[96];
    double ss_d_val;
    bool spec_direct_zeta_wn;
    double spec_os_pct;
    double spec_ts_s;
    double spec_zeta;
    double spec_wn_rad_s;

    /* Pole-Zero views */
    int pz_target;            /* 0 = Closed-Loop T(s), 1 = Open-Loop L(s) */
    PlotView view_pz;
    PlotView view_circ_pz;

    /* Tab 2: Step & Impulse responses */
    int time_target;          /* 0 = Closed-Loop T(s), 1 = Open-Loop L(s), 2 = Circuit G(s) */
    bool time_auto_horizon;
    double time_t_final_s;
    PlotView view_step;
    PlotView view_impulse;

    /* Tab 3: Bode plot */
    bool bode_auto_freq;
    double bode_log_wmin;
    double bode_log_wmax;
    PlotView view_bode_mag;
    PlotView view_bode_phase;

    /* Tab 4: Nyquist plot */
    double nyq_clamp_r;
    bool nyq_show_mirror;
    bool nyq_show_unit_circle;
    PlotView view_nyquist;

    /* Tab 5: Root locus */
    double rl_k_active;
    double rl_k_max;
    char rl_k_buf[32];
    PlotView view_rlocus;

    /* Tab 6: Routh-Hurwitz & Steady-State Error */
    int routh_target;         /* 0 = Closed-Loop D_T(s), 1 = Open-Loop D_L(s) */
} RataLoopState;

/* Resolves active `RataLoopState` circuit + block diagram / direct model into L(s) and T(s). */
RataStatus ui_rataloop_resolve_system(const RataLoopState *st,
                                      RataLoopResolved *out,
                                      RataArena *scratch);

/* Resets all RataLoop plot views so the next frame auto-fits bounds cleanly. */
void ui_rataloop_reset_views(RataLoopState *st);

/* Workspace registry callbacks. */
void ui_rataloop_init(void *state_ptr);
void ui_rataloop_draw(void *state_ptr, Rectangle viewport, RataWorkspaceCtx *ctx);
RataStatus ui_rataloop_save(const void *state_ptr, RataProjectDoc *doc);
RataStatus ui_rataloop_load(void *state_ptr, const RataProjectDoc *doc);

#endif /* RATA_UI_RATALOOP_H */
