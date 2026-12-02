#ifndef RATA_ENGINES_COMMS_DIGITAL_H
#define RATA_ENGINES_COMMS_DIGITAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/status.h"
#include "engines/calc_steps.h"

typedef struct RataPcmInput {
    int32_t bits_per_sample; /* b in [1, 24] */
    double v_max;            /* Full-scale quantizer limit Vmax > 0 (V) */
    double sig_peak_v;       /* Input peak amplitude Am > 0 (V) */
    bool sig_is_sinusoid;    /* true = sinusoid (Am^2/2), false = uniform [-Am, Am] (Am^2/3) */
    bool use_mulaw;          /* true = mu-law companded quantizer */
    double mu_param;         /* Companding parameter mu > 0 (typically 255) */
    double fs_hz;            /* Sampling frequency per channel fs > 0 (Hz) */
    int32_t tdm_channels;    /* Number of TDM channels M >= 1 */
} RataPcmInput;

typedef struct RataPcmResult {
    uint64_t levels;         /* L = 2^b */
    double delta_v;          /* Uniform step size 2*Vmax / L (V) */
    double q_noise_var_v2;   /* Granular uniform variance Delta^2 / 12 (V^2) */
    double sig_power_v2;     /* Mean-square signal power Ps (V^2) */
    double sqnr_uniform_db;  /* Granular uniform quantizer SQNR (dB) */
    double sqnr_active_lin;  /* Active (uniform or mu-law) SQNR (linear) */
    double sqnr_active_db;   /* Active (uniform or mu-law) SQNR (dB) */
    bool overloaded;         /* true when sig_peak_v > v_max */
    double rb_channel_bps;   /* Single-channel bit rate fs * b (b/s) */
    double rb_tdm_bps;       /* Multiplexed TDM bit rate M * fs * b (b/s) */
    double bw_nyquist_hz;    /* Minimum baseband Nyquist bandwidth Rb_tdm / 2 (Hz) */
} RataPcmResult;

typedef enum RataLineCodeKind {
    LINE_UNIPOLAR_NRZ = 0,
    LINE_POLAR_NRZ    = 1,
    LINE_UNIPOLAR_RZ  = 2,
    LINE_BIPOLAR_AMI  = 3,
    LINE_MANCHESTER   = 4
} RataLineCodeKind;

typedef struct RataLineCodeInfo {
    double first_null_hz;
    double psd_dc_norm;      /* Continuous S(0) / (A^2 * Tb) */
    double avg_power_v2;     /* Mean-square waveform power for equiprobable bits */
    bool has_dc_wander;
    bool self_clocking;
} RataLineCodeInfo;

typedef enum RataBerModKind {
    BER_MOD_BPSK        = 0,
    BER_MOD_QPSK        = 1,
    BER_MOD_BFSK_COH    = 2,
    BER_MOD_BFSK_NONCOH = 3,
    BER_MOD_DBPSK       = 4,
    BER_MOD_QAM16       = 5,
    BER_MOD_QAM64       = 6
} RataBerModKind;

typedef struct RataBerInput {
    RataBerModKind mod;
    bool solve_ebn0;         /* false: given ebn0_db -> BER; true: given target_ber -> ebn0_db */
    double ebn0_db;          /* Given Eb/N0 in dB (when solve_ebn0 == false) */
    double target_ber;       /* Target Pb in (0, Pb_max) (when solve_ebn0 == true) */
} RataBerInput;

typedef struct RataBerResult {
    int32_t m_order;         /* Constellation order M (2, 4, 16, 64) */
    int32_t bits_per_sym;    /* k = log2(M) */
    double ebn0_lin;
    double ebn0_db;
    double esn0_db;          /* Symbol SNR Es/N0 = k * Eb/N0 (dB) */
    double ber;
} RataBerResult;

typedef enum RataPulseShape {
    PULSE_RECT          = 0,
    PULSE_HALF_SINE     = 1,
    PULSE_TRIANGULAR    = 2,
    PULSE_RAISED_COSINE = 3
} RataPulseShape;

typedef struct RataMatchedFilterInput {
    RataPulseShape shape;
    double amp_v;            /* Peak pulse amplitude A > 0 (V) */
    double duration_s;       /* Symbol/pulse width T > 0 (s) */
    double n0_w_hz;          /* One-sided AWGN PSD N0 > 0 (W/Hz, two-sided N0/2) */
} RataMatchedFilterInput;

typedef struct RataMatchedFilterResult {
    double energy_es;        /* Pulse energy Es = int_0^T s^2(t) dt (V^2*s) */
    double peak_sample_y;    /* Matched filter output peak at t = T: y(T) = Es */
    double noise_var_y;      /* Output noise variance N0 * Es / 2 */
    double snr_max_lin;      /* Peak output SNR = 2 * Es / N0 */
    double snr_max_db;       /* 10 * log10(2 * Es / N0) (dB) */
} RataMatchedFilterResult;

typedef enum RataShannonSolveMode {
    SHANNON_SOLVE_C   = 0,   /* Given B (Hz) & SNR (dB) -> Solve C (b/s) */
    SHANNON_SOLVE_SNR = 1,   /* Given B (Hz) & C (b/s)  -> Solve SNR (dB) */
    SHANNON_SOLVE_BW  = 2    /* Given C (b/s) & SNR (dB)-> Solve B (Hz) */
} RataShannonSolveMode;

typedef struct RataShannonInput {
    RataShannonSolveMode mode;
    double bw_hz;            /* Channel bandwidth B > 0 (Hz) */
    double snr_db;           /* Channel SNR (dB) */
    double capacity_bps;     /* Channel capacity C > 0 (b/s) */
    double rb_bps;           /* Operating bit rate Rb > 0 (b/s) */
} RataShannonInput;

typedef struct RataShannonResult {
    double bw_hz;
    double snr_lin;
    double snr_db;
    double capacity_bps;
    double eta_max_bps_hz;       /* Capacity spectral efficiency C / B (b/s/Hz) */
    double eta_op_bps_hz;        /* Operating spectral efficiency Rb / B (b/s/Hz) */
    double ebn0_min_lin;         /* Minimum Shannon Eb/N0 = (2^eta_op - 1) / eta_op */
    double ebn0_min_db;
    double ebn0_actual_db;       /* Actual operating Eb/N0 = SNR / eta_op (dB) */
    double shannon_limit_db;     /* Wideband limit 10*log10(ln 2) = -1.591745 dB */
    bool reliable;               /* true when Rb <= C */
} RataShannonResult;

/* Uniform mid-riser scalar quantizer (L = 2^bits even levels on [-v_max, +v_max]).
 * Stores quantized level in `*xq_out` and error `x - xq` in `*err_out` (if non-NULL). */
RataStatus comms_quantize_midriser(double x,
                                   int32_t bits,
                                   double v_max,
                                   double *xq_out,
                                   double *err_out);

/* Solves uniform / mu-law quantization SQNR and TDM PCM rates; writes caller-owned `out`. */
RataStatus comms_solve_pcm(const RataPcmInput *in,
                           RataPcmResult *out,
                           RataCalcSheet *sheet_out);

/* Evaluates normalized continuous line-code PSD S_cont(f) / (A^2 * Tb) for equiprobable bits. */
double comms_line_code_psd(RataLineCodeKind kind, double f_hz, double bit_rate_bps);

/* Generates baseband line-code waveform v(t) into caller-owned `t_out`, `v_out` (cap `out_cap`). */
RataStatus comms_line_code_waveform(RataLineCodeKind kind,
                                    const uint8_t *bits,
                                    size_t n_bits,
                                    double amp_v,
                                    double bit_rate_bps,
                                    size_t samples_per_bit,
                                    double *t_out,
                                    double *v_out,
                                    size_t out_cap,
                                    size_t *out_len);

/* Summarizes line-code spectral/clocking metrics and populates optional `sheet_out`. */
RataStatus comms_solve_line_code(RataLineCodeKind kind,
                                 double amp_v,
                                 double bit_rate_bps,
                                 RataLineCodeInfo *info_out,
                                 RataCalcSheet *sheet_out);

/* Gaussian tail function Q(x) = 0.5 * erfc(x / sqrt(2)). */
double comms_qfunc(double x);

/* Evaluates theoretical AWGN bit error probability Pb at linear Eb/N0 = `ebn0_lin` >= 0. */
double comms_ber_eval(RataBerModKind mod, double ebn0_lin);

/* Bidirectional AWGN BER solver (`Eb/N0 -> BER` or `BER -> Eb/N0` via bracketed bisection). */
RataStatus comms_solve_ber(const RataBerInput *in,
                           RataBerResult *out,
                           RataCalcSheet *sheet_out);

/* Solves optimal AWGN matched filter metrics and generates s(t), h_opt(t), y(t) on [0, 2*T]. */
RataStatus comms_solve_matched_filter(const RataMatchedFilterInput *in,
                                      RataMatchedFilterResult *out,
                                      RataCalcSheet *sheet_out);
RataStatus comms_matched_filter_curves(const RataMatchedFilterInput *in,
                                       size_t n_points,
                                       double *t_out,
                                       double *s_out,
                                       double *h_out,
                                       double *y_out);

/* Bidirectional Shannon-Hartley capacity & spectral-efficiency plane solver. */
RataStatus comms_solve_shannon(const RataShannonInput *in,
                               RataShannonResult *out,
                               RataCalcSheet *sheet_out);

#endif /* RATA_ENGINES_COMMS_DIGITAL_H */
