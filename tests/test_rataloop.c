#include "test_runner.h"

#include <math.h>
#include <string.h>

#include "core/arena.h"
#include "core/cplx.h"
#include "core/status.h"
#include "engines/calc_steps.h"
#include "engines/ctrl_block.h"
#include "engines/ctrl_circuit.h"
#include "engines/ctrl_diagram.h"
#include "engines/ctrl_response.h"
#include "engines/ctrl_sys.h"

#define EXPECT_TRUE(t, cond) test_expect_true((t), (cond), #cond, __LINE__)
#define EXPECT_NEAR(t, act, exp, tol) test_expect_near((t), (act), (exp), (tol), #act, __LINE__)

static void test_tf_zpk_ss_and_specs(TestContext *t) {
    uint8_t mem[131072];
    RataArena arena;
    EXPECT_TRUE(t, rata_arena_init(&arena, mem, sizeof(mem)) == RATA_OK);

    /* Descending-power polynomial parsing and leading-denominator normalization */
    RataCtrlTf tf;
    EXPECT_TRUE(t, ctrl_tf_parse_descending("2, 6", "2, 8, 50", &tf) == RATA_OK);
    EXPECT_TRUE(t, tf.num_deg == 1u && tf.den_deg == 2u);
    EXPECT_NEAR(t, tf.num[1], 1.0, 1.0e-12);
    EXPECT_NEAR(t, tf.num[0], 3.0, 1.0e-12);
    EXPECT_NEAR(t, tf.den[2], 1.0, 1.0e-12);
    EXPECT_NEAR(t, tf.den[1], 4.0, 1.0e-12);
    EXPECT_NEAR(t, tf.den[0], 25.0, 1.0e-12);

    char pbuf[96];
    ctrl_format_poly_s(tf.den, tf.den_deg, pbuf, sizeof(pbuf));
    EXPECT_TRUE(t, strcmp(pbuf, "s^2 + 4 s + 25") == 0);

    /* Complex root list parsing & ZPK -> TF reconstruction:
     * zeros = {-3}, poles = {-1, -2+4j, -2-4j}, gain = 5
     * D(s) = (s + 1)(s^2 + 4s + 20) = s^3 + 5s^2 + 24s + 20 */
    cplx zs[4], ps[4];
    size_t nz = 0u, np = 0u;
    EXPECT_TRUE(t, ctrl_parse_cplx_list("-3", zs, 4u, &nz) == RATA_OK);
    EXPECT_TRUE(t, ctrl_parse_cplx_list("-1, -2+4j, -2-4j", ps, 4u, &np) == RATA_OK);
    EXPECT_TRUE(t, nz == 1u && np == 3u);

    RataCtrlTf zpk_tf;
    EXPECT_TRUE(t, ctrl_tf_from_zpk(zs, nz, ps, np, 5.0, &zpk_tf, &arena) == RATA_OK);
    EXPECT_TRUE(t, zpk_tf.num_deg == 1u && zpk_tf.den_deg == 3u);
    EXPECT_NEAR(t, zpk_tf.num[1], 5.0, 1.0e-11);
    EXPECT_NEAR(t, zpk_tf.num[0], 15.0, 1.0e-11);
    EXPECT_NEAR(t, zpk_tf.den[3], 1.0, 1.0e-11);
    EXPECT_NEAR(t, zpk_tf.den[2], 5.0, 1.0e-11);
    EXPECT_NEAR(t, zpk_tf.den[1], 24.0, 1.0e-11);
    EXPECT_NEAR(t, zpk_tf.den[0], 20.0, 1.0e-11);

    /* Controllable canonical <-> Faddeev-LeVerrier round-trip on biproper 3rd-order system */
    RataCtrlTf bi_tf, round_tf;
    EXPECT_TRUE(t, ctrl_tf_parse_descending("2, 5, 7, 11", "1, 6, 11, 6", &bi_tf) == RATA_OK);
    RataCtrlStateSpace ss;
    EXPECT_TRUE(t, ctrl_tf_to_ss(&bi_tf, &ss) == RATA_OK);
    EXPECT_TRUE(t, ss.n == 3u);
    EXPECT_NEAR(t, ss.D, 2.0, 1.0e-12);
    EXPECT_TRUE(t, ctrl_tf_from_ss(&ss, &round_tf) == RATA_OK);
    for (size_t i = 0u; i <= 3u; ++i) {
        EXPECT_NEAR(t, round_tf.num[i], bi_tf.num[i], 1.0e-10);
        EXPECT_NEAR(t, round_tf.den[i], bi_tf.den[i], 1.0e-10);
    }

    /* Non-canonical coupled 2x2 state-space -> TF:
     * A = [[-1, 2], [-3, -4]], B = [1, 0]^T, C = [0, 1], D = 0.5
     * det(sI - A) = (s+1)(s+4) + 6 = s^2 + 5s + 10
     * C*adj(sI - A)*B = -3  =>  G(s) = -3/(s^2 + 5s + 10) + 0.5 = (0.5s^2 + 2.5s + 2)/(s^2 + 5s + 10) */
    RataCtrlStateSpace ss2;
    memset(&ss2, 0, sizeof(ss2));
    ss2.n = 2u;
    ss2.A[0] = -1.0; ss2.A[1] =  2.0;
    ss2.A[2] = -3.0; ss2.A[3] = -4.0;
    ss2.B[0] = 1.0;  ss2.B[1] =  0.0;
    ss2.C[0] = 0.0;  ss2.C[1] =  1.0;
    ss2.D = 0.5;
    RataCtrlTf ss2_tf;
    EXPECT_TRUE(t, ctrl_tf_from_ss(&ss2, &ss2_tf) == RATA_OK);
    EXPECT_NEAR(t, ss2_tf.num[2], 0.5, 1.0e-12);
    EXPECT_NEAR(t, ss2_tf.num[1], 2.5, 1.0e-12);
    EXPECT_NEAR(t, ss2_tf.num[0], 2.0, 1.0e-12);
    EXPECT_NEAR(t, ss2_tf.den[1], 5.0, 1.0e-12);
    EXPECT_NEAR(t, ss2_tf.den[0], 10.0, 1.0e-12);

    /* 2nd-order spec synthesis: zeta = 0.5 => %OS = 100*exp(-pi/sqrt(3)), Ts = 4.0 => wn = 2.0 */
    double os_target = 100.0 * exp(-RATA_PI / sqrt(3.0));
    double zeta_out = 0.0, wn_out = 0.0;
    RataCtrlTf spec_ol, spec_cl;
    EXPECT_TRUE(t, ctrl_tf_from_specs(os_target, 4.0, false, 0.0, 0.0,
                                      &zeta_out, &wn_out, &spec_ol, &spec_cl) == RATA_OK);
    EXPECT_NEAR(t, zeta_out, 0.5, 1.0e-12);
    EXPECT_NEAR(t, wn_out, 2.0, 1.0e-12);
    EXPECT_NEAR(t, spec_cl.num[0], 4.0, 1.0e-12);
    EXPECT_NEAR(t, spec_cl.den[1], 2.0, 1.0e-12);
    EXPECT_NEAR(t, spec_cl.den[0], 4.0, 1.0e-12);
}

static void test_routh_poles_and_sse(TestContext *t) {
    uint8_t mem[131072];
    RataArena arena;
    EXPECT_TRUE(t, rata_arena_init(&arena, mem, sizeof(mem)) == RATA_OK);

    /* Hurwitz stable: (s+1)(s+2)(s+3) = s^3 + 6s^2 + 11s + 6 */
    RataCtrlTf tf_st;
    EXPECT_TRUE(t, ctrl_tf_parse_descending("12", "1, 6, 11, 6", &tf_st) == RATA_OK);
    RataCtrlPoleZero pz;
    RataRouthTable rt;
    EXPECT_TRUE(t, ctrl_poles_zeros(&tf_st, &pz, &arena) == RATA_OK);
    EXPECT_TRUE(t, pz.stability == CTRL_STABLE);
    EXPECT_TRUE(t, pz.dc_gain_finite);
    EXPECT_NEAR(t, pz.dc_gain, 2.0, 1.0e-12);
    EXPECT_TRUE(t, ctrl_routh_table(&tf_st, &rt, &arena) == RATA_OK);
    EXPECT_TRUE(t, rt.sign_changes == 0);
    EXPECT_TRUE(t, rt.stability == CTRL_STABLE);

    /* Routh Case 1 (first-column zero +eps shift): Ogata D(s) = s^4 + s^3 + 2s^2 + 2s + 3 -> 2 RHP roots */
    RataCtrlTf tf_c1;
    EXPECT_TRUE(t, ctrl_tf_parse_descending("1", "1, 1, 2, 2, 3", &tf_c1) == RATA_OK);
    EXPECT_TRUE(t, ctrl_routh_table(&tf_c1, &rt, &arena) == RATA_OK);
    EXPECT_TRUE(t, rt.used_eps_shift);
    EXPECT_TRUE(t, rt.sign_changes == 2);
    EXPECT_TRUE(t, rt.stability == CTRL_UNSTABLE);

    /* Routh Case 2 (all-zero row dA/ds): D(s) = (s+2)(s^2 + 4) = s^3 + 2s^2 + 4s + 8 -> marginal */
    RataCtrlTf tf_c2;
    EXPECT_TRUE(t, ctrl_tf_parse_descending("1", "1, 2, 4, 8", &tf_c2) == RATA_OK);
    EXPECT_TRUE(t, ctrl_routh_table(&tf_c2, &rt, &arena) == RATA_OK);
    EXPECT_TRUE(t, rt.used_aux_deriv);
    EXPECT_TRUE(t, rt.sign_changes == 0);
    EXPECT_TRUE(t, rt.stability == CTRL_MARGINAL);

    /* Repeated jw-axis poles 1/s^2 must be classified UNSTABLE (polynomial ramp t*u(t) diverges) */
    RataCtrlTf tf_s2;
    EXPECT_TRUE(t, ctrl_tf_parse_descending("1", "1, 0, 0", &tf_s2) == RATA_OK);
    EXPECT_TRUE(t, ctrl_poles_zeros(&tf_s2, &pz, &arena) == RATA_OK);
    EXPECT_TRUE(t, pz.stability == CTRL_UNSTABLE);

    /* Steady-state error: Type 0, Type 1, Type 2, and unstable closed-loop guard */
    RataCtrlTf ol0, ol1, ol2, ol_bad;
    RataCtrlSse sse;
    EXPECT_TRUE(t, ctrl_tf_parse_descending("10", "1, 3, 2", &ol0) == RATA_OK);
    EXPECT_TRUE(t, ctrl_steady_state_error(&ol0, &sse, &arena) == RATA_OK);
    EXPECT_TRUE(t, sse.cl_stable && sse.system_type == 0);
    EXPECT_NEAR(t, sse.kp, 5.0, 1.0e-12);
    EXPECT_NEAR(t, sse.ess_step, 1.0 / 6.0, 1.0e-12);
    EXPECT_TRUE(t, isinf(sse.ess_ramp) && isinf(sse.ess_parabola));

    EXPECT_TRUE(t, ctrl_tf_parse_descending("10", "1, 2, 0", &ol1) == RATA_OK);
    EXPECT_TRUE(t, ctrl_steady_state_error(&ol1, &sse, &arena) == RATA_OK);
    EXPECT_TRUE(t, sse.cl_stable && sse.system_type == 1);
    EXPECT_TRUE(t, isinf(sse.kp));
    EXPECT_NEAR(t, sse.kv, 5.0, 1.0e-12);
    EXPECT_NEAR(t, sse.ess_step, 0.0, 1.0e-12);
    EXPECT_NEAR(t, sse.ess_ramp, 0.2, 1.0e-12);
    EXPECT_TRUE(t, isinf(sse.ess_parabola));

    /* Type 2 stabilized with lead zero: L(s) = 4(s + 1) / (s^2 (s + 4)) => Ka = 1, ess_parab = 1 */
    EXPECT_TRUE(t, ctrl_tf_parse_descending("4, 4", "1, 4, 0, 0", &ol2) == RATA_OK);
    EXPECT_TRUE(t, ctrl_steady_state_error(&ol2, &sse, &arena) == RATA_OK);
    EXPECT_TRUE(t, sse.cl_stable && sse.system_type == 2);
    EXPECT_NEAR(t, sse.ka, 1.0, 1.0e-12);
    EXPECT_NEAR(t, sse.ess_step, 0.0, 1.0e-12);
    EXPECT_NEAR(t, sse.ess_ramp, 0.0, 1.0e-12);
    EXPECT_NEAR(t, sse.ess_parabola, 1.0, 1.0e-12);

    /* Closed-loop unstable for L(s) = 20 / (s(s+1)(s+2)) (K_crit = 6) */
    EXPECT_TRUE(t, ctrl_tf_parse_descending("20", "1, 3, 2, 0", &ol_bad) == RATA_OK);
    EXPECT_TRUE(t, ctrl_steady_state_error(&ol_bad, &sse, &arena) == RATA_OK);
    EXPECT_TRUE(t, !sse.cl_stable);
}

static void test_block_reduction_and_netlist(TestContext *t) {
    uint8_t mem[131072];
    RataArena arena;
    EXPECT_TRUE(t, rata_arena_init(&arena, mem, sizeof(mem)) == RATA_OK);

    /* Minimal realization cancels common real and complex-conjugate factors */
    RataCtrlTf red;
    EXPECT_TRUE(t, ctrl_tf_parse_descending("3, 6", "1, 7, 10", &red) == RATA_OK);
    EXPECT_TRUE(t, ctrl_tf_minreal(&red, 1.0e-5, &arena) == RATA_OK);
    EXPECT_TRUE(t, red.num_deg == 0u && red.den_deg == 1u);
    EXPECT_NEAR(t, red.num[0], 3.0, 1.0e-9);
    EXPECT_NEAR(t, red.den[0], 5.0, 1.0e-9);

    /* Algebraic loop 1 + G*H == 0 rejected with RATA_ERR_SINGULAR */
    RataCtrlTf g_one, h_neg_one, bad_fb;
    EXPECT_TRUE(t, ctrl_tf_parse_descending("1", "1", &g_one) == RATA_OK);
    EXPECT_TRUE(t, ctrl_tf_parse_descending("-1", "1", &h_neg_one) == RATA_OK);
    EXPECT_TRUE(t, ctrl_block_feedback(&g_one, &h_neg_one, true, &bad_fb, &arena) == RATA_ERR_SINGULAR);

    /* Multi-loop block diagram netlist verified point-by-point in frequency domain */
    const char *net =
        "# Multi-loop cascade + tachometer feedback\n"
        "C = pid(2.0, 4.0, 0.5, 0.05) // filtered PID; comment with ; inside\n"
        "G_vel = feedback(tf(10; 1, 2), 0.4);\n"
        "G_pos = series(G_vel, tf(1; 1, 0));\n"
        "T = feedback(series(C, G_pos), 1)\n";
    RataCtrlNetlistResult nres;
    RataCalcSheet sheet;
    EXPECT_TRUE(t, ctrl_eval_block_netlist_cstr(net, &nres, &sheet, &arena) == RATA_OK);
    EXPECT_TRUE(t, nres.block_count == 4u && strcmp(nres.final_name, "T") == 0);
    EXPECT_TRUE(t, sheet.step_count == 4u);

    const double test_w[3] = {0.3, 1.7, 5.2};
    for (size_t k = 0u; k < 3u; ++k) {
        cplx s = cplx_make(0.0, test_w[k]);
        /* C(s) = 2 + 4/s + 0.5*s/(0.05*s + 1) */
        cplx cs = cplx_add(cplx_make(2.0, 0.0),
                           cplx_add(cplx_div(cplx_make(4.0, 0.0), s),
                                    cplx_div(cplx_scale(s, 0.5),
                                             cplx_add(cplx_scale(s, 0.05), cplx_make(1.0, 0.0)))));
        /* G_vel(s) = (10/(s+2)) / (1 + 0.4*10/(s+2)) = 10 / (s + 6) */
        cplx gvel = cplx_div(cplx_make(10.0, 0.0), cplx_add(s, cplx_make(6.0, 0.0)));
        cplx l_s = cplx_div(cplx_mul(cs, gvel), s);
        cplx t_exact = cplx_div(l_s, cplx_add(cplx_make(1.0, 0.0), l_s));

        cplx t_got;
        EXPECT_TRUE(t, ctrl_tf_eval(&nres.final_tf, s, &t_got) == RATA_OK);
        EXPECT_NEAR(t, t_got.re, t_exact.re, 1.0e-9);
        EXPECT_NEAR(t, t_got.im, t_exact.im, 1.0e-9);
    }
}

static void test_time_bode_nyquist_and_rlocus(TestContext *t) {
    uint8_t mem[524288];
    RataArena arena;
    EXPECT_TRUE(t, rata_arena_init(&arena, mem, sizeof(mem)) == RATA_OK);

    /* 1st-order exact step & impulse: G(s) = 2 / (s + 2) => y_step(0.5) = 1 - e^-1, y_imp(0.5) = 2*e^-1 */
    RataCtrlTf tf1;
    EXPECT_TRUE(t, ctrl_tf_parse_descending("2", "1, 2", &tf1) == RATA_OK);
    RataCtrlTimeResp step1, imp1;
    EXPECT_TRUE(t, ctrl_step_response(&tf1, 4.0, 401u, &step1, &arena) == RATA_OK);
    EXPECT_TRUE(t, ctrl_impulse_response(&tf1, 4.0, 401u, &imp1, &arena) == RATA_OK);
    /* Index 50 corresponds to t = 50 * 0.01 = 0.50 s */
    EXPECT_NEAR(t, step1.t_s[50], 0.5, 1.0e-12);
    EXPECT_NEAR(t, step1.y[50], 1.0 - exp(-1.0), 1.0e-12);
    EXPECT_NEAR(t, imp1.y[50], 2.0 * exp(-1.0), 1.0e-12);
    EXPECT_NEAR(t, step1.specs.rise_time_s, 0.5 * log(9.0), 5.0e-3);

    /* 2nd-order underdamped T(s) = 25 / (s^2 + 4s + 25): wn = 5, zeta = 0.4, wd = sqrt(21) */
    RataCtrlTf tf2;
    EXPECT_TRUE(t, ctrl_tf_parse_descending("25", "1, 4, 25", &tf2) == RATA_OK);
    RataCtrlTimeResp step2;
    EXPECT_TRUE(t, ctrl_step_response(&tf2, 5.0, 1001u, &step2, &arena) == RATA_OK);
    EXPECT_TRUE(t, step2.specs.specs_valid);
    double exp_os = 100.0 * exp(-0.4 * RATA_PI / sqrt(1.0 - 0.16));
    double exp_tp = RATA_PI / sqrt(21.0);
    EXPECT_NEAR(t, step2.specs.overshoot_pct, exp_os, 0.05);
    EXPECT_NEAR(t, step2.specs.peak_time_s, exp_tp, 5.0e-3);

    /* Bode margins: L(s) = 2 / (s(s+1)(s+2)) = 2 / (s^3 + 3s^2 + 2s)
     * Exact w_pc = sqrt(2), |L(jw_pc)| = 1/3 => GM = 20*log10(3) = 9.542425 dB */
    RataCtrlTf ol_bode;
    EXPECT_TRUE(t, ctrl_tf_parse_descending("2", "1, 3, 2, 0", &ol_bode) == RATA_OK);
    RataCtrlBode bode;
    EXPECT_TRUE(t, ctrl_bode(&ol_bode, 0.05, 50.0, 800u, &bode, &arena) == RATA_OK);
    EXPECT_TRUE(t, bode.has_phase_crossover && bode.has_gain_crossover);
    EXPECT_NEAR(t, bode.w_pc_rad_s, sqrt(2.0), 5.0e-3);
    EXPECT_NEAR(t, bode.gain_margin_db, 20.0 * log10(3.0), 0.05);
    EXPECT_TRUE(t, bode.phase_margin_deg > 32.0 && bode.phase_margin_deg < 33.0);

    /* Nyquist Cauchy principle: open-loop unstable L(s) = 4(s + 1) / (s - 1) stabilized by unity feedback:
     * P = 1 (s = +1), 1 + L(s) = (5s + 3)/(s - 1) => Z = 0, N = Z - P = -1, cl_stable = true */
    RataCtrlTf ol_nyq;
    EXPECT_TRUE(t, ctrl_tf_parse_descending("4, 4", "1, -1", &ol_nyq) == RATA_OK);
    RataCtrlNyquist nyq;
    EXPECT_TRUE(t, ctrl_nyquist(&ol_nyq, 0.01, 100.0, 256u, 50.0, &nyq, &arena) == RATA_OK);
    EXPECT_TRUE(t, nyq.open_rhp_poles == 1 && nyq.closed_rhp_poles == 0);
    EXPECT_TRUE(t, nyq.net_encirclements == -1 && nyq.cl_stable);

    /* Root locus: L(s) = 1 / (s(s+1)(s+2)), centroid = -1, K_crit = 6 */
    RataCtrlTf ol_rl;
    EXPECT_TRUE(t, ctrl_tf_parse_descending("1", "1, 3, 2, 0", &ol_rl) == RATA_OK);
    RataCtrlRootLocus rl_st, rl_cr, rl_un;
    EXPECT_TRUE(t, ctrl_root_locus(&ol_rl, 20.0, 2.0, 64u, &rl_st, &arena) == RATA_OK);
    EXPECT_TRUE(t, rl_st.num_branches == 3u && rl_st.num_asymptotes == 3u);
    EXPECT_NEAR(t, rl_st.centroid_sigma, -1.0, 1.0e-12);
    EXPECT_TRUE(t, rl_st.active_stability == CTRL_STABLE);

    EXPECT_TRUE(t, ctrl_root_locus(&ol_rl, 20.0, 6.0, 64u, &rl_cr, &arena) == RATA_OK);
    EXPECT_TRUE(t, rl_cr.active_stability == CTRL_MARGINAL);

    EXPECT_TRUE(t, ctrl_root_locus(&ol_rl, 20.0, 10.0, 64u, &rl_un, &arena) == RATA_OK);
    EXPECT_TRUE(t, rl_un.active_stability == CTRL_UNSTABLE);
}

static void test_circuit_mna_and_gh_diagram(TestContext *t) {
    uint8_t mem[524288];
    RataArena arena;
    EXPECT_TRUE(t, rata_arena_init(&arena, mem, sizeof(mem)) == RATA_OK);

    /* SI value parser */
    double sv = 0.0;
    EXPECT_TRUE(t, ctrl_parse_si_value("10k", &sv) == RATA_OK);
    EXPECT_NEAR(t, sv, 10000.0, 1.0e-9);
    EXPECT_TRUE(t, ctrl_parse_si_value("100nF", &sv) == RATA_OK);
    EXPECT_NEAR(t, sv, 100.0e-9, 1.0e-18);
    EXPECT_TRUE(t, ctrl_parse_si_value("4.7u", &sv) == RATA_OK);
    EXPECT_NEAR(t, sv, 4.7e-6, 1.0e-15);

    /* 1. RC Low-Pass: R = 1 kOhm, C = 1 uF => G(s) = 1000 / (s + 1000) (even at high freq 1e6 rad/s!) */
    RataCtrlCircuit circ;
    ctrl_circuit_load_preset(&circ, CIRC_PRESET_RC_LPF);
    snprintf(circ.comps[1].value_str, sizeof(circ.comps[1].value_str), "1n");
    circ.comps[1].value = 1.0e-9; /* R=1k, C=1n => wc = 1e6 rad/s */
    RataCtrlTf c_tf;
    RataCalcSheet sheet;
    char err[128];
    EXPECT_TRUE(t, ctrl_circuit_solve_tf(&circ, &c_tf, &sheet, err, sizeof(err), &arena) == RATA_OK);
    EXPECT_TRUE(t, c_tf.num_deg == 0u && c_tf.den_deg == 1u);
    EXPECT_NEAR(t, c_tf.num[0], 1.0e6, 1.0e-4);
    EXPECT_NEAR(t, c_tf.den[0], 1.0e6, 1.0e-4);

    /* 2. Series RLC: R = 4, L = 1, C = 0.04 => G(s) = 25 / (s^2 + 4s + 25) */
    ctrl_circuit_load_preset(&circ, CIRC_PRESET_RLC_2ND);
    EXPECT_TRUE(t, ctrl_circuit_solve_tf(&circ, &c_tf, &sheet, err, sizeof(err), &arena) == RATA_OK);
    EXPECT_TRUE(t, c_tf.num_deg == 0u && c_tf.den_deg == 2u);
    EXPECT_NEAR(t, c_tf.num[0], 25.0, 1.0e-8);
    EXPECT_NEAR(t, c_tf.den[1], 4.0, 1.0e-8);
    EXPECT_NEAR(t, c_tf.den[0], 25.0, 1.0e-8);

    /* 3. Passive Phase-Lead: R1 = 20k || C1 = 10u into R2 = 5k:
     * z = -1/(R1*C1) = -5, p = -(R1+R2)/(R1*R2*C1) = -25 => G(s) = (s + 5)/(s + 25) */
    ctrl_circuit_load_preset(&circ, CIRC_PRESET_PASSIVE_LEAD);
    EXPECT_TRUE(t, ctrl_circuit_solve_tf(&circ, &c_tf, NULL, err, sizeof(err), &arena) == RATA_OK);
    EXPECT_TRUE(t, c_tf.num_deg == 1u && c_tf.den_deg == 1u);
    EXPECT_NEAR(t, c_tf.num[1], 1.0, 1.0e-8);
    EXPECT_NEAR(t, c_tf.num[0], 5.0, 1.0e-8);
    EXPECT_NEAR(t, c_tf.den[0], 25.0, 1.0e-8);

    /* 4. Active Op-Amp PID (Ogata): R1=20k, C1=10u (T1=0.2), R2=10k, C2=50u (T2=0.5), R4/R3=1
     * C(s) = (1 + 0.2s)(1 + 0.5s) / (s * 20k * 50u) = (0.1 s^2 + 0.7 s + 1) / s */
    ctrl_circuit_load_preset(&circ, CIRC_PRESET_OPAMP_PID);
    EXPECT_TRUE(t, ctrl_circuit_solve_tf(&circ, &c_tf, NULL, err, sizeof(err), &arena) == RATA_OK);
    EXPECT_TRUE(t, c_tf.num_deg == 2u && c_tf.den_deg == 1u);
    EXPECT_NEAR(t, c_tf.num[2], 0.1, 1.0e-7);
    EXPECT_NEAR(t, c_tf.num[1], 0.7, 1.0e-7);
    EXPECT_NEAR(t, c_tf.num[0], 1.0, 1.0e-7);
    EXPECT_NEAR(t, c_tf.den[1], 1.0, 1.0e-7);
    EXPECT_NEAR(t, c_tf.den[0], 0.0, 1.0e-9);

    /* 5. Sallen-Key Unity-Gain Active Low-Pass (Op-Amp follower V- == Vout!):
     * Vin(1) --R1(1k)--> N2 --R2(1k)--> N3(V+) --OA1--> N4(Vout = V-),
     * C1(1u) from N2 -> N4(Vout), C2(1u) from N3 -> GND(0)
     * Exact: G(s) = 1 / (R1*R2*C1*C2*s^2 + (R1 + R2)*C2*s + 1) = 1e6 / (s^2 + 2000s + 1e6) */
    memset(&circ, 0, sizeof(circ));
    (void)ctrl_circuit_add_node(&circ, "GND", 0.0f, 0.0f);
    int32_t sk_in = ctrl_circuit_add_node(&circ, "Vin", 0.0f, 0.0f);
    int32_t sk_n2 = ctrl_circuit_add_node(&circ, "N2", 0.0f, 0.0f);
    int32_t sk_vp = ctrl_circuit_add_node(&circ, "Vp", 0.0f, 0.0f);
    int32_t sk_vo = ctrl_circuit_add_node(&circ, "Vout", 0.0f, 0.0f);
    circ.in_node = sk_in;
    circ.out_node = sk_vo;
    (void)ctrl_circuit_add_comp(&circ, CIRC_RES, sk_in, sk_n2, 0, "1k");
    (void)ctrl_circuit_add_comp(&circ, CIRC_RES, sk_n2, sk_vp, 0, "1k");
    (void)ctrl_circuit_add_comp(&circ, CIRC_CAP, sk_n2, sk_vo, 0, "1u");
    (void)ctrl_circuit_add_comp(&circ, CIRC_CAP, sk_vp, 0, 0, "1u");
    (void)ctrl_circuit_add_comp(&circ, CIRC_OPAMP, sk_vp, sk_vo, sk_vo, "1");
    EXPECT_TRUE(t, ctrl_circuit_solve_tf(&circ, &c_tf, NULL, err, sizeof(err), &arena) == RATA_OK);
    EXPECT_TRUE(t, c_tf.num_deg == 0u && c_tf.den_deg == 2u);
    EXPECT_NEAR(t, c_tf.num[0], 1.0e6, 1.0e-2);
    EXPECT_NEAR(t, c_tf.den[1], 2000.0, 1.0e-5);
    EXPECT_NEAR(t, c_tf.den[0], 1.0e6, 1.0e-2);

    /* 6. Armature DC Motor position plant: Ra=2, La=0.05, Kt=Ke=0.5, J=0.02, B=0.1
     * G(s) = 0.5 / (s * ((0.05s + 2)(0.02s + 0.1) + 0.25)) = 500 / (s^3 + 45s^2 + 450s) */
    ctrl_circuit_load_preset(&circ, CIRC_PRESET_DC_MOTOR);
    EXPECT_TRUE(t, ctrl_circuit_solve_tf(&circ, &c_tf, NULL, err, sizeof(err), &arena) == RATA_OK);
    EXPECT_TRUE(t, c_tf.num_deg == 0u && c_tf.den_deg == 3u);
    EXPECT_NEAR(t, c_tf.num[0], 500.0, 1.0e-6);
    EXPECT_NEAR(t, c_tf.den[2], 45.0, 1.0e-6);
    EXPECT_NEAR(t, c_tf.den[1], 450.0, 1.0e-6);
    EXPECT_NEAR(t, c_tf.den[0], 0.0, 1.0e-9);

    /* 7. G & H Block-Diagram Graph Reduction: Inner + Outer loop AND Circuit-in-the-Loop */
    RataCtrlDiagram diag;
    RataDiagramSolveResult dres;
    ctrl_diagram_load_preset(&diag, DIAG_PRESET_INNER_OUTER);
    EXPECT_TRUE(t, ctrl_diagram_solve(&diag, NULL, &dres, &sheet, err, sizeof(err), &arena) == RATA_OK);
    EXPECT_TRUE(t, dres.has_feedback_loop);
    /* Inner loop G1/(1 + G1*H1) = (10/(s+2)) / (1 + 4/(s+2)) = 10/(s+6)
     * Outer L(s) = C * (10/(s+6)) * (1/s) * H2 = 30 / (s^2 + 6s)
     * Closed-loop T(s) = 30 / (s^2 + 6s + 30) */
    EXPECT_TRUE(t, dres.open_loop.num_deg == 0u && dres.open_loop.den_deg == 2u);
    EXPECT_NEAR(t, dres.open_loop.num[0], 30.0, 1.0e-8);
    EXPECT_NEAR(t, dres.open_loop.den[1], 6.0, 1.0e-8);
    EXPECT_NEAR(t, dres.open_loop.den[0], 0.0, 1.0e-9);
    EXPECT_NEAR(t, dres.closed_loop.num[0], 30.0, 1.0e-8);
    EXPECT_NEAR(t, dres.closed_loop.den[1], 6.0, 1.0e-8);
    EXPECT_NEAR(t, dres.closed_loop.den[0], 30.0, 1.0e-8);

    /* Feedforward + Feedback diagram verified against analytic formula */
    ctrl_diagram_load_preset(&diag, DIAG_PRESET_FEEDFORWARD);
    EXPECT_TRUE(t, ctrl_diagram_solve(&diag, NULL, &dres, NULL, err, sizeof(err), &arena) == RATA_OK);
    EXPECT_TRUE(t, dres.has_feedback_loop);
    cplx jw = cplx_make(0.0, 2.5);
    /* T(s) = G(s)*(C(s) + Gff(s)) / (1 + C(s)*G(s)) */
    cplx cs = cplx_div(cplx_make(6.0, 0.0), cplx_add(jw, cplx_make(4.0, 0.0)));
    cplx gs = cplx_div(cplx_make(4.0, 0.0), cplx_mul(jw, cplx_add(jw, cplx_make(2.0, 0.0))));
    cplx gff = cplx_div(cplx_scale(jw, 0.5), cplx_add(jw, cplx_make(5.0, 0.0)));
    cplx t_exp = cplx_div(cplx_mul(gs, cplx_add(cs, gff)),
                          cplx_add(cplx_make(1.0, 0.0), cplx_mul(cs, gs)));
    cplx t_got;
    EXPECT_TRUE(t, ctrl_tf_eval(&dres.closed_loop, jw, &t_got) == RATA_OK);
    EXPECT_NEAR(t, t_got.re, t_exp.re, 1.0e-9);
    EXPECT_NEAR(t, t_got.im, t_exp.im, 1.0e-9);

    /* Circuit-linked Op-Amp Lead compensator inside closed-loop G & H diagram! */
    ctrl_circuit_load_preset(&circ, CIRC_PRESET_OPAMP_LEAD);
    EXPECT_TRUE(t, ctrl_circuit_solve_tf(&circ, &c_tf, NULL, err, sizeof(err), &arena) == RATA_OK);
    ctrl_diagram_load_preset(&diag, DIAG_PRESET_CIRCUIT_LOOP);
    EXPECT_TRUE(t, ctrl_diagram_solve(&diag, &c_tf, &dres, NULL, err, sizeof(err), &arena) == RATA_OK);
    RataCtrlPoleZero cl_pz;
    EXPECT_TRUE(t, ctrl_poles_zeros(&dres.closed_loop, &cl_pz, &arena) == RATA_OK);
    EXPECT_TRUE(t, cl_pz.stability == CTRL_STABLE);
}

void run_rataloop_tests(TestContext *t) {
    printf("=== RataLoop Control Systems Suite ===\n");
    test_run(t, "tf_zpk_ss_and_specs", test_tf_zpk_ss_and_specs);
    test_run(t, "routh_poles_and_sse", test_routh_poles_and_sse);
    test_run(t, "block_reduction_and_netlist", test_block_reduction_and_netlist);
    test_run(t, "time_bode_nyquist_and_rlocus", test_time_bode_nyquist_and_rlocus);
    test_run(t, "circuit_mna_and_gh_diagram", test_circuit_mna_and_gh_diagram);
}
