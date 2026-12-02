#ifndef RATA_UI_RATACALC_H
#define RATA_UI_RATACALC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/status.h"
#include "engines/calc_steps.h"
#include "engines/comms_analog.h"
#include "engines/comms_digital.h"
#include "engines/project_file.h"
#include "raylib.h"
#include "ui/ui_plot.h"
#include "ui/ui_workspace.h"

typedef enum RataCalcTab {
    RC_TAB_WORKBENCH   = 0,
    RC_TAB_ANALOG_MOD  = 1,
    RC_TAB_LINK_BUDGET = 2,
    RC_TAB_PCM_LINE    = 3,
    RC_TAB_BER_MF      = 4,
    RC_TAB_SHANNON     = 5,
    RC_TAB_COUNT       = 6
} RataCalcTab;

/* Full RataCalc workspace state (caller-owned; zero hidden globals). */
typedef struct RataCalcState {
    int active_tab;

    /* Tab 0: EE Workbench (Scratchpad Notebook + RF Power & Thermal Noise). */
    char scratch_src[512];
    int rf_unit;              /* RataRfPowerUnit */
    double rf_sig_val;
    double rf_r_ohm;
    double rf_temp_k;
    double rf_nf_db;
    double rf_bw_mhz;
    double rf_rb_mbps;
    PlotView view_rf_noise;

    /* Tab 1: Analog Modulation (AM DSB-LC, DSB-SC, SSB-USB, FM, PM). */
    int amod_kind;            /* RataAnalogModKind */
    double amod_ac_v;
    double amod_fc_khz;
    double amod_am_v;
    double amod_fm_khz;
    double amod_kf_khz_v;
    double amod_kp_rad_v;
    double amod_r_ohm;
    PlotView view_amod_wave;
    PlotView view_amod_spec;

    /* Tab 2: RF Link Budget (Friis / Log-Distance). */
    int link_model;           /* 0 = Friis (n=2), 1 = Log-Distance */
    double link_pt_dbm;
    double link_gt_dbi;
    double link_gr_dbi;
    double link_freq_mhz;
    double link_dist_km;
    double link_path_exp;
    double link_misc_db;
    double link_nf_db;
    double link_bw_mhz;
    double link_rb_mbps;
    double link_req_ebn0_db;
    PlotView view_link_range;
    PlotView view_link_cascade;

    /* Tab 3: Quantization & TDM PCM + Baseband Line Codes. */
    int pcm_submode;          /* 0 = Quantizer & TDM PCM, 1 = Line Codes & PSD */
    int32_t pcm_bits;
    double pcm_vmax_v;
    double pcm_am_v;
    int pcm_sig_type;         /* 0 = Sinusoid, 1 = Uniform */
    bool pcm_use_mulaw;
    double pcm_mu;
    double pcm_fs_khz;
    int32_t pcm_tdm_ch;
    int line_kind;            /* RataLineCodeKind */
    char line_bits_str[64];
    double line_amp_v;
    double line_rb_kbps;
    PlotView view_pcm_top;
    PlotView view_pcm_bot;
    PlotView view_line_wave;
    PlotView view_line_psd;

    /* Tab 4: AWGN BER + Matched Filter. */
    int ber_submode;          /* 0 = AWGN BER Solver, 1 = Matched Filter */
    int ber_mod;              /* RataBerModKind */
    int ber_dir;              /* 0 = Eb/N0 -> BER, 1 = BER -> Eb/N0 (Bisection) */
    double ber_ebn0_db;
    double ber_log10_target;  /* log10(target_ber) in [-12, -1] */
    int mf_shape;             /* RataPulseShape */
    double mf_amp_v;
    double mf_dur_ms;
    double mf_n0_uw_hz;
    PlotView view_ber_curve;
    PlotView view_mf_pulses;
    PlotView view_mf_corr;

    /* Tab 5: Bidirectional Shannon-Hartley Capacity. */
    int shan_mode;            /* RataShannonSolveMode */
    double shan_bw_mhz;
    double shan_snr_db;
    double shan_cap_mbps;
    double shan_rb_mbps;
    PlotView view_shan_cap;
    PlotView view_shan_plane;
} RataCalcState;

/* Draws single-line text cleanly elided with "..." so it never exceeds `max_width` pixels. */
void ui_ratacalc_draw_elided(const RataTheme *theme,
                             const char *text,
                             float x,
                             float y,
                             float max_width,
                             float font_size,
                             Color color);

/* Renders a Given -> Formula -> Substitution -> Result derivation sheet inside `bounds`
 * with right-aligned result badges and cleanly elided step headers. */
void ui_ratacalc_draw_sheet(Rectangle bounds,
                            const RataCalcSheet *sheet,
                            const RataTheme *theme,
                            RataArena *scratch);

/* Workspace registry callbacks. */
void ui_ratacalc_init(void *state_ptr);
void ui_ratacalc_draw(void *state_ptr, Rectangle viewport, RataWorkspaceCtx *ctx);
RataStatus ui_ratacalc_save(const void *state_ptr, RataProjectDoc *doc);
RataStatus ui_ratacalc_load(void *state_ptr, const RataProjectDoc *doc);

#endif /* RATA_UI_RATACALC_H */
