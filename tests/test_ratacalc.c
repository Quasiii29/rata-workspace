#include "test_runner.h"

#include <math.h>
#include <string.h>

#include "core/arena.h"
#include "core/status.h"
#include "engines/calc_steps.h"
#include "engines/comms_analog.h"
#include "engines/comms_digital.h"
#include "engines/formula_parse.h"

#define EXPECT_TRUE(t, cond) test_expect_true((t), (cond), #cond, __LINE__)
#define EXPECT_NEAR(t, act, exp, tol) test_expect_near((t), (act), (exp), (tol), #act, __LINE__)

static void test_si_and_notebook_rf(TestContext *t) {
    char buf[64];
    calc_format_si(0.0, "Hz", buf, sizeof(buf));
    EXPECT_TRUE(t, strcmp(buf, "0 Hz") == 0);
    calc_format_si(2.4e9, "Hz", buf, sizeof(buf));
    EXPECT_TRUE(t, strcmp(buf, "2.4 GHz") == 0);
    calc_format_si(100.0e-12, "F", buf, sizeof(buf));
    EXPECT_TRUE(t, strcmp(buf, "100 pF") == 0);
    calc_format_si(1.5e-15, "s", buf, sizeof(buf));
    EXPECT_TRUE(t, strcmp(buf, "1.5 fs") == 0);
    calc_format_si(2.0e12, "Hz", buf, sizeof(buf));
    EXPECT_TRUE(t, strcmp(buf, "2 THz") == 0);
    calc_format_si(999.99, "Hz", buf, sizeof(buf));
    EXPECT_TRUE(t, strcmp(buf, "1 kHz") == 0);
    calc_format_si(4.00388e-21, "W/Hz", buf, sizeof(buf));
    EXPECT_TRUE(t, strstr(buf, "e-21") != NULL);

    uint8_t mem[65536];
    RataArena arena;
    EXPECT_TRUE(t, rata_arena_init(&arena, mem, sizeof(mem)) == RATA_OK);

    /* Comments containing ';' stripped BEFORE ';' split, and c = 100e-12 overrides speed of light */
    RataCalcNotebook nb;
    const char *script =
        "# Resonant circuit; comment with semicolon\n"
        "L = 100e-6; c = 100e-12 // inline comment; with semicolon = 999\n"
        "f0 = 1 / (2 * pi * sqrt(L * c));\n"
        "ans * 2\n";
    EXPECT_TRUE(t, calc_eval_notebook_cstr(script, &nb, &arena) == RATA_OK);
    EXPECT_TRUE(t, nb.result_count == 4u);
    double expected_f0 = 1.0 / (RATA_TWO_PI * sqrt(100.0e-6 * 100.0e-12));
    EXPECT_NEAR(t, nb.results[2].value, expected_f0, 1.0e-6);
    EXPECT_NEAR(t, nb.last_value, 2.0 * expected_f0, 1.0e-5);

    /* Pre-seeded 2019 SI thermal voltage k_B * T / q_e at 300 K */
    EXPECT_TRUE(t, calc_eval_notebook_cstr("Vt = k_B * 300 / q_e", &nb, &arena) == RATA_OK);
    EXPECT_NEAR(t, nb.last_value, (CALC_SI_KB * 300.0) / CALC_SI_QE, 1.0e-12);

    /* Reserved constants pi and e cannot be reassigned */
    EXPECT_TRUE(t, calc_eval_notebook_cstr("pi = 3.0", &nb, &arena) == RATA_ERR_PARSE);
    EXPECT_TRUE(t, calc_eval_notebook_cstr("e = 2.7", &nb, &arena) == RATA_ERR_PARSE);

    /* RF noise solver textbook ground truth: 0 dBm = 1 mW across 50 Ohm, T = 290 K, NF = 3.0103 dB */
    RataRfNoiseInput rfin = {
        RF_UNIT_DBM, 0.0, 50.0, 290.0, 1.0e6, 10.0 * log10(2.0), 1.0e6
    };
    RataRfNoiseResult rfout;
    RataCalcSheet sheet;
    EXPECT_TRUE(t, calc_solve_rf_noise(&rfin, &rfout, &sheet) == RATA_OK);
    EXPECT_NEAR(t, rfout.p_watts, 1.0e-3, 1.0e-12);
    EXPECT_NEAR(t, rfout.p_dbw, -30.0, 1.0e-10);
    EXPECT_NEAR(t, rfout.v_rms, sqrt(0.05), 1.0e-12);
    EXPECT_NEAR(t, rfout.v_pk, sqrt(0.10), 1.0e-12);
    EXPECT_NEAR(t, rfout.noise_factor_lin, 2.0, 1.0e-12);
    EXPECT_NEAR(t, rfout.te_kelvin, 290.0, 1.0e-9);
    EXPECT_NEAR(t, rfout.t_sys_kelvin, 580.0, 1.0e-9);
    /* At T0=290 K alone, 10*log10(k_B*290)+30 = -173.97525 dBm/Hz; with F=2 (+3.0103 dB): */
    double n0_expected_dbm_hz = 10.0 * log10(CALC_SI_KB * 580.0) + 30.0;
    EXPECT_NEAR(t, rfout.n0_sys_dbm_hz, n0_expected_dbm_hz, 1.0e-9);
    EXPECT_NEAR(t, rfout.snr_db, 0.0 - (n0_expected_dbm_hz + 60.0), 1.0e-9);
    EXPECT_NEAR(t, rfout.eb_n0_db, rfout.snr_db, 1.0e-9);
    EXPECT_TRUE(t, sheet.step_count >= 5u);

    /* Vpk input round-trip consistency */
    rfin.power_unit = RF_UNIT_VPK;
    rfin.signal_level = sqrt(0.10);
    EXPECT_TRUE(t, calc_solve_rf_noise(&rfin, &rfout, NULL) == RATA_OK);
    EXPECT_NEAR(t, rfout.p_dbm, 0.0, 1.0e-9);

    /* varepsilon formula symbol alias */
    FormulaTree ftree;
    EXPECT_TRUE(t, formula_parse_cstr("\\varepsilon_0 + \\sigma_q^2", &ftree, &arena) == RATA_OK);
}

static void test_bessel_analog_and_link(TestContext *t) {
    /* Abramowitz & Stegun reference values for J_n(x) */
    EXPECT_NEAR(t, comms_bessel_jn(0, 0.0), 1.0, 1.0e-15);
    EXPECT_NEAR(t, comms_bessel_jn(3, 0.0), 0.0, 1.0e-15);
    EXPECT_NEAR(t, comms_bessel_jn(0, 1.0), 0.7651976865579666, 1.0e-13);
    EXPECT_NEAR(t, comms_bessel_jn(1, 1.0), 0.4400505857449335, 1.0e-13);
    EXPECT_NEAR(t, comms_bessel_jn(2, 1.0), 0.1149034849319005, 1.0e-13);
    EXPECT_NEAR(t, comms_bessel_jn(0, 2.404825557695773), 0.0, 1.0e-13);
    EXPECT_NEAR(t, comms_bessel_jn(-1, 1.5), -comms_bessel_jn(1, 1.5), 1.0e-14);
    EXPECT_NEAR(t, comms_bessel_jn(-2, 1.5), comms_bessel_jn(2, 1.5), 1.0e-14);

    /* Parseval identity: J0(beta)^2 + 2 * sum_{k=1..30} Jk(beta)^2 == 1 */
    double beta = 5.0;
    double psum = comms_bessel_jn(0, beta) * comms_bessel_jn(0, beta);
    for (int k = 1; k <= 30; ++k) {
        double jk = comms_bessel_jn(k, beta);
        psum += 2.0 * jk * jk;
    }
    EXPECT_NEAR(t, psum, 1.0, 1.0e-13);

    /* AM DSB-LC: mu = 1.0 -> efficiency = 1/3, Pt = 1.5 * Pc */
    RataAnalogModInput amin = {
        ANALOG_MOD_AM_DSBLC, 10.0, 100.0e3, 10.0, 5.0e3, 15.0e3, 1.0, 50.0
    };
    RataAnalogModResult amout;
    EXPECT_TRUE(t, comms_solve_analog_mod(&amin, &amout, NULL) == RATA_OK);
    EXPECT_NEAR(t, amout.mod_index, 1.0, 1.0e-12);
    EXPECT_TRUE(t, !amout.overmodulated);
    EXPECT_NEAR(t, amout.p_carrier_w, 1.0, 1.0e-12);
    EXPECT_NEAR(t, amout.p_sideband_w, 0.5, 1.0e-12);
    EXPECT_NEAR(t, amout.p_total_w, 1.5, 1.0e-12);
    EXPECT_NEAR(t, amout.efficiency, 1.0 / 3.0, 1.0e-12);
    EXPECT_NEAR(t, amout.bw_carson_hz, 10.0e3, 1.0e-9);

    /* Overmodulation detection when Am > Ac */
    amin.am_v = 12.0;
    EXPECT_TRUE(t, comms_solve_analog_mod(&amin, &amout, NULL) == RATA_OK);
    EXPECT_TRUE(t, amout.overmodulated);

    /* SSB-USB has half the bandwidth and half the power of DSB-SC */
    amin.am_v = 4.0;
    amin.kind = ANALOG_MOD_DSB_SC;
    RataAnalogModResult dsb, ssb;
    EXPECT_TRUE(t, comms_solve_analog_mod(&amin, &dsb, NULL) == RATA_OK);
    amin.kind = ANALOG_MOD_SSB_USB;
    EXPECT_TRUE(t, comms_solve_analog_mod(&amin, &ssb, NULL) == RATA_OK);
    EXPECT_NEAR(t, dsb.efficiency, 1.0, 1.0e-12);
    EXPECT_NEAR(t, ssb.efficiency, 1.0, 1.0e-12);
    EXPECT_NEAR(t, ssb.bw_carson_hz, 0.5 * dsb.bw_carson_hz, 1.0e-9);
    EXPECT_NEAR(t, ssb.p_total_w, 0.5 * dsb.p_total_w, 1.0e-12);

    /* FM commercial broadcast: fm = 15 kHz, df = 75 kHz (beta = 5) -> Carson = 180 kHz, K99 = 6 */
    amin.kind = ANALOG_MOD_FM;
    amin.fm_hz = 15.0e3;
    amin.am_v = 5.0;
    amin.kf_hz_per_v = 15.0e3;
    EXPECT_TRUE(t, comms_solve_analog_mod(&amin, &amout, NULL) == RATA_OK);
    EXPECT_NEAR(t, amout.mod_index, 5.0, 1.0e-12);
    EXPECT_NEAR(t, amout.bw_carson_hz, 180.0e3, 1.0e-6);
    EXPECT_TRUE(t, amout.n_99_sidebands == 6);
    EXPECT_NEAR(t, amout.bw_99_hz, 180.0e3, 1.0e-6);

    /* Link budget: Friis 2.4 GHz at d = 1 km, Pt = 20 dBm, Gt = Gr = 0 dBi, Lmisc = 0 */
    RataLinkBudgetInput lbin = {
        20.0, 0.0, 0.0, 2.4e9, 1000.0, false, 2.0, 0.0, 290.0, 0.0, 1.0e6, 1.0e6, 10.0
    };
    RataLinkBudgetResult lbout;
    RataCalcSheet lsheet;
    EXPECT_TRUE(t, comms_solve_link_budget(&lbin, &lbout, &lsheet) == RATA_OK);
    double lam = CALC_SI_C / 2.4e9;
    double fspl_expected = 20.0 * log10((4.0 * RATA_PI * 1000.0) / lam);
    EXPECT_NEAR(t, lbout.wavelength_m, lam, 1.0e-12);
    EXPECT_NEAR(t, lbout.path_loss_db, fspl_expected, 1.0e-9);
    EXPECT_NEAR(t, lbout.pr_dbm, 20.0 - fspl_expected, 1.0e-9);

    /* Evaluating at d = d_max yields exact 0 dB fade margin */
    lbin.dist_m = lbout.d_max_m;
    RataLinkBudgetResult at_max;
    EXPECT_TRUE(t, comms_solve_link_budget(&lbin, &at_max, NULL) == RATA_OK);
    EXPECT_NEAR(t, at_max.fade_margin_db, 0.0, 1.0e-9);

    /* Distance >= 1 km formats in km (never Mm) */
    char dbuf[64];
    comms_format_distance(35786000.0, dbuf, sizeof(dbuf));
    EXPECT_TRUE(t, strstr(dbuf, "km") != NULL);
}

static void test_pcm_linecodes_ber_mf_shannon(TestContext *t) {
    /* 8-bit full-scale sinusoid uniform quantizer: SQNR = 20*log10(2^8) + 10*log10(1.5) = 49.9257 dB */
    RataPcmInput pin = {8, 2.0, 2.0, true, false, 255.0, 8000.0, 24};
    RataPcmResult pout;
    EXPECT_TRUE(t, comms_solve_pcm(&pin, &pout, NULL) == RATA_OK);
    EXPECT_TRUE(t, pout.levels == 256ULL);
    EXPECT_NEAR(t, pout.sqnr_active_db, 10.0 * log10(1.5 * 65536.0), 1.0e-9);
    EXPECT_NEAR(t, pout.rb_tdm_bps, 1.536e6, 1.0e-6);
    EXPECT_NEAR(t, pout.bw_nyquist_hz, 768.0e3, 1.0e-6);
    EXPECT_TRUE(t, !pout.overloaded);

    /* G.711 mu-255 companding preserves >35 dB SQNR across -20 dB and -30 dB input backoff */
    pin.sig_peak_v = 0.2; /* -20 dB backoff */
    pin.use_mulaw = true;
    EXPECT_TRUE(t, comms_solve_pcm(&pin, &pout, NULL) == RATA_OK);
    EXPECT_TRUE(t, pout.sqnr_active_db > 35.0);
    EXPECT_TRUE(t, pout.sqnr_active_db > pout.sqnr_uniform_db + 7.5);
    pin.sig_peak_v = 0.06324555; /* -30 dB backoff */
    EXPECT_TRUE(t, comms_solve_pcm(&pin, &pout, NULL) == RATA_OK);
    EXPECT_TRUE(t, pout.sqnr_active_db > 35.0);
    EXPECT_TRUE(t, pout.sqnr_active_db > pout.sqnr_uniform_db + 15.0);

    /* Mid-riser quantizer error bounded by Delta/2 in granular range */
    double xq = 0.0, eq = 0.0;
    EXPECT_TRUE(t, comms_quantize_midriser(0.37, 2, 2.0, &xq, &eq) == RATA_OK);
    EXPECT_NEAR(t, xq, 0.5, 1.0e-12);
    EXPECT_TRUE(t, fabs(eq) <= 0.5 + 1.0e-12);

    /* Line codes PSD properties at DC and first spectral null */
    EXPECT_NEAR(t, comms_line_code_psd(LINE_POLAR_NRZ, 0.0, 1000.0), 1.0, 1.0e-12);
    EXPECT_NEAR(t, comms_line_code_psd(LINE_POLAR_NRZ, 1000.0, 1000.0), 0.0, 1.0e-12);
    EXPECT_NEAR(t, comms_line_code_psd(LINE_BIPOLAR_AMI, 0.0, 1000.0), 0.0, 1.0e-12);
    EXPECT_NEAR(t, comms_line_code_psd(LINE_MANCHESTER, 0.0, 1000.0), 0.0, 1.0e-12);
    EXPECT_NEAR(t, comms_line_code_psd(LINE_MANCHESTER, 2000.0, 1000.0), 0.0, 1.0e-12);

    uint8_t bits[4] = {1u, 1u, 0u, 1u};
    double tw[16], vw[16];
    size_t wlen = 0u;
    EXPECT_TRUE(t, comms_line_code_waveform(LINE_BIPOLAR_AMI, bits, 4u, 2.0, 1000.0,
                                            4u, tw, vw, 16u, &wlen) == RATA_OK);
    EXPECT_NEAR(t, vw[0], 2.0, 1.0e-12);
    EXPECT_NEAR(t, vw[4], -2.0, 1.0e-12); /* Alternating mark */
    EXPECT_NEAR(t, vw[8], 0.0, 1.0e-12);
    EXPECT_NEAR(t, vw[12], 2.0, 1.0e-12);

    /* Q-function & bidirectional BER bisection */
    EXPECT_NEAR(t, comms_qfunc(0.0), 0.5, 1.0e-15);
    EXPECT_NEAR(t, comms_qfunc(2.0) + comms_qfunc(-2.0), 1.0, 1.0e-15);

    /* BPSK Pb = 1e-5 occurs near Eb/N0 = 9.5879 dB */
    RataBerInput bin = {BER_MOD_BPSK, true, 0.0, 1.0e-5};
    RataBerResult bout;
    EXPECT_TRUE(t, comms_solve_ber(&bin, &bout, NULL) == RATA_OK);
    EXPECT_NEAR(t, bout.ber, 1.0e-5, 1.0e-12);
    EXPECT_NEAR(t, bout.ebn0_db, 9.5879, 2.0e-3);

    /* Round-trip Eb/N0 -> BER -> Eb/N0 across all 7 modulations */
    for (int m = 0; m <= (int)BER_MOD_QAM64; ++m) {
        RataBerInput fwd = {(RataBerModKind)m, false, 11.5, 0.0};
        RataBerResult r_fwd, r_inv;
        EXPECT_TRUE(t, comms_solve_ber(&fwd, &r_fwd, NULL) == RATA_OK);
        RataBerInput inv = {(RataBerModKind)m, true, 0.0, r_fwd.ber};
        EXPECT_TRUE(t, comms_solve_ber(&inv, &r_inv, NULL) == RATA_OK);
        EXPECT_NEAR(t, r_inv.ebn0_db, 11.5, 1.0e-10);
    }

    /* Matched filter exact energies & correlator peak y(T) == Es */
    const double expected_es_mult[4] = {1.0, 0.5, 1.0 / 3.0, 0.375};
    for (int sh = 0; sh < 4; ++sh) {
        RataMatchedFilterInput mfin = {(RataPulseShape)sh, 2.0, 0.01, 1.0e-3};
        RataMatchedFilterResult mfout;
        EXPECT_TRUE(t, comms_solve_matched_filter(&mfin, &mfout, NULL) == RATA_OK);
        double es_true = expected_es_mult[sh] * 4.0 * 0.01;
        EXPECT_NEAR(t, mfout.energy_es, es_true, 1.0e-14);
        EXPECT_NEAR(t, mfout.snr_max_lin, 2.0 * es_true / 1.0e-3, 1.0e-10);

        double tm[101], sm[101], hm[101], ym[101];
        EXPECT_TRUE(t, comms_matched_filter_curves(&mfin, 101u, tm, sm, hm, ym) == RATA_OK);
        /* Index 50 corresponds to exact sampling instant t = T */
        EXPECT_NEAR(t, ym[50], es_true, 1.0e-6);
    }

    /* Shannon bidirectional solver: B = 1 MHz, SNR = 0 dB -> C = 1 Mb/s, Eb/N0_min = 0 dB */
    RataShannonInput sc = {SHANNON_SOLVE_C, 1.0e6, 0.0, 0.0, 1.0e6};
    RataShannonResult sr;
    EXPECT_TRUE(t, comms_solve_shannon(&sc, &sr, NULL) == RATA_OK);
    EXPECT_NEAR(t, sr.capacity_bps, 1.0e6, 1.0e-6);
    EXPECT_NEAR(t, sr.ebn0_min_db, 0.0, 1.0e-9);
    EXPECT_NEAR(t, sr.shannon_limit_db, 10.0 * log10(RATA_LN2), 1.0e-12);
    EXPECT_TRUE(t, sr.reliable);

    RataShannonInput s_snr = {SHANNON_SOLVE_SNR, 20.0e6, 0.0, 100.0e6, 120.0e6};
    EXPECT_TRUE(t, comms_solve_shannon(&s_snr, &sr, NULL) == RATA_OK);
    EXPECT_NEAR(t, sr.snr_lin, 31.0, 1.0e-10);
    EXPECT_TRUE(t, !sr.reliable); /* Rb = 120 Mb/s > C = 100 Mb/s */

    RataShannonInput s_bw = {SHANNON_SOLVE_BW, 0.0, 10.0 * log10(31.0), 100.0e6, 50.0e6};
    EXPECT_TRUE(t, comms_solve_shannon(&s_bw, &sr, NULL) == RATA_OK);
    EXPECT_NEAR(t, sr.bw_hz, 20.0e6, 1.0e-5);
}

void run_ratacalc_tests(TestContext *t) {
    printf("=== RataCalc Comms & EE Suite ===\n");
    test_run(t, "si_prefixes_notebook_and_rf_noise", test_si_and_notebook_rf);
    test_run(t, "bessel_analog_mod_and_link_budget", test_bessel_analog_and_link);
    test_run(t, "pcm_linecodes_ber_matched_filter_and_shannon", test_pcm_linecodes_ber_mf_shannon);
}
