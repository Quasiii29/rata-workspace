#ifndef RATA_ENGINES_COMMS_ANALOG_H
#define RATA_ENGINES_COMMS_ANALOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/status.h"
#include "engines/calc_steps.h"

typedef enum RataAnalogModKind {
    ANALOG_MOD_AM_DSBLC = 0,
    ANALOG_MOD_DSB_SC   = 1,
    ANALOG_MOD_SSB_USB  = 2,
    ANALOG_MOD_FM       = 3,
    ANALOG_MOD_PM       = 4
} RataAnalogModKind;

typedef struct RataAnalogModInput {
    RataAnalogModKind kind;
    double ac_v;        /* Carrier peak amplitude Ac > 0 (V) */
    double fc_hz;       /* Carrier frequency fc > 0 (Hz) */
    double am_v;        /* Message tone peak amplitude Am >= 0 (V) */
    double fm_hz;       /* Message tone frequency fm > 0 (Hz) */
    double kf_hz_per_v; /* FM sensitivity kf > 0 (Hz/V) */
    double kp_rad_per_v;/* PM sensitivity kp > 0 (rad/V) */
    double r_ohm;       /* Load impedance R > 0 (Ohm) */
} RataAnalogModInput;

typedef struct RataAnalogModResult {
    double mod_index;       /* mu = Am/Ac (AM) or beta (FM/PM) */
    bool overmodulated;     /* true when AM DSB-LC has mu > 1 */
    double delta_f_hz;      /* Peak frequency deviation df (FM/PM), 0 for linear AM */
    double bw_carson_hz;    /* Transmission BW: 2*fm (AM/DSB), fm (SSB), 2*(df+fm) (FM/PM) */
    double bw_99_hz;        /* 99% Bessel energy BW 2*K_99*fm for FM/PM */
    int32_t n_99_sidebands; /* Smallest K >= 0 with J0^2 + 2*sum_{k=1..K} Jk^2 >= 0.99 */
    double p_unmod_w;       /* Unmodulated carrier power Ac^2 / (2*R) */
    double p_carrier_w;     /* Transmitted carrier-line power at fc */
    double p_sideband_w;    /* Total sideband power */
    double p_total_w;       /* Total transmitted average power */
    double efficiency;      /* Sideband power fraction P_sb / P_total in [0, 1] */
} RataAnalogModResult;

typedef struct RataLinkBudgetInput {
    double pt_dbm;          /* Transmit power Pt (dBm) */
    double gt_dbi;          /* Transmit antenna gain Gt (dBi) */
    double gr_dbi;          /* Receive antenna gain Gr (dBi) */
    double freq_hz;         /* Carrier frequency f > 0 (Hz) */
    double dist_m;          /* Link distance d > 0 (m) */
    bool use_log_distance;  /* false = Friis free-space (n=2), true = log-distance (d0=1 m) */
    double path_loss_exp;   /* Path-loss exponent n > 0 (used when use_log_distance is true) */
    double misc_loss_db;    /* Implementation/cable/atmospheric losses >= 0 (dB) */
    double rx_temp_k;       /* Antenna/source noise temperature T > 0 (K) */
    double rx_nf_db;        /* Receiver noise figure NF >= 0 (dB) */
    double bw_hz;           /* Receiver noise bandwidth B > 0 (Hz) */
    double bit_rate_bps;    /* Data bit rate Rb > 0 (b/s) */
    double req_ebn0_db;     /* Required Eb/N0 for target BER (dB) */
} RataLinkBudgetInput;

typedef struct RataLinkBudgetResult {
    double wavelength_m;
    double eff_path_exp;
    double eirp_dbm;
    double eirp_watts;
    double fspl_1m_db;
    double path_loss_db;
    double pr_dbm;
    double pr_watts;
    double t_sys_k;
    double n0_dbm_hz;
    double noise_floor_dbm;
    double cn0_db_hz;
    double snr_db;
    double ebn0_db;
    double pr_min_dbm;
    double fade_margin_db;
    double d_max_m;
    bool link_closes;
} RataLinkBudgetResult;

/* Evaluates Bessel function of the first kind J_n(beta) for integer order n via
 * symmetric midpoint quadrature of Bessel's integral on [0, pi]. */
double comms_bessel_jn(int n, double beta);

/* Formats link distance in `km` when `meters >= 1000.0`, else SI `m`..`mm` into `buf`. */
void comms_format_distance(double meters, char *buf, size_t buf_cap);

/* Solves single-tone analog modulation metrics and populates optional `sheet_out` (caller-owned). */
RataStatus comms_solve_analog_mod(const RataAnalogModInput *in,
                                  RataAnalogModResult *out,
                                  RataCalcSheet *sheet_out);

/* Evaluates time-domain modulated signal s(t) (and optional +/- envelope) over [0, duration_s]
 * into caller-owned buffers of length `n_points`. */
RataStatus comms_analog_waveform(const RataAnalogModInput *in,
                                 double duration_s,
                                 size_t n_points,
                                 double *t_out,
                                 double *s_out,
                                 double *env_pos_out,
                                 double *env_neg_out);

/* Computes discrete one-sided spectral lines (frequency Hz, peak voltage amplitude V)
 * into caller-owned `freq_hz_out` and `amp_v_out` (capacity `cap`). */
RataStatus comms_analog_spectrum(const RataAnalogModInput *in,
                                 double *freq_hz_out,
                                 double *amp_v_out,
                                 size_t cap,
                                 size_t *count_out);

/* Solves Friis / log-distance RF link budget and populates optional `sheet_out` (caller-owned). */
RataStatus comms_solve_link_budget(const RataLinkBudgetInput *in,
                                   RataLinkBudgetResult *out,
                                   RataCalcSheet *sheet_out);

#endif /* RATA_ENGINES_COMMS_ANALOG_H */
