#include "engines/ctrl_block.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static double poly_max_abs(const RataPoly *p) {
    double m = 0.0;
    for (size_t i = 0u; i <= p->deg; ++i) {
        double a = fabs(p->coeffs[i]);
        if (a > m) {
            m = a;
        }
    }
    return m;
}

RataStatus ctrl_tf_minreal(RataCtrlTf *tf, double tol, RataArena *scratch) {
    if (tf == NULL || scratch == NULL || tol < 0.0) {
        return RATA_ERR_INVALID_ARG;
    }
    if (tf->num_deg == 0u || tf->den_deg == 0u) {
        return RATA_OK;
    }

    /* 1. Cancel exact common powers of s at s = 0 */
    size_t zn = 0u;
    while (zn < tf->num_deg && fabs(tf->num[zn]) <= 1.0e-14 * fabs(tf->num[tf->num_deg])) {
        zn++;
    }
    size_t zd = 0u;
    while (zd < tf->den_deg && fabs(tf->den[zd]) <= 1.0e-14 * fabs(tf->den[tf->den_deg])) {
        zd++;
    }
    size_t zc = (zn < zd) ? zn : zd;
    if (zc > 0u) {
        for (size_t i = 0u; i <= tf->num_deg - zc; ++i) { tf->num[i] = tf->num[i + zc]; }
        for (size_t i = tf->num_deg - zc + 1u; i <= tf->num_deg; ++i) { tf->num[i] = 0.0; }
        tf->num_deg -= zc;
        for (size_t i = 0u; i <= tf->den_deg - zc; ++i) { tf->den[i] = tf->den[i + zc]; }
        for (size_t i = tf->den_deg - zc + 1u; i <= tf->den_deg; ++i) { tf->den[i] = 0.0; }
        tf->den_deg -= zc;
    }
    if (tf->num_deg == 0u || tf->den_deg == 0u) {
        return RATA_OK;
    }
    if (fabs(tf->num[tf->num_deg]) <= 1.0e-15) {
        return RATA_OK;
    }

    /* 2. Scale variable s_hat = s / w0 so characteristic root radius is O(1) */
    double w0 = 1.0;
    if (fabs(tf->den[0]) > 1.0e-30 && fabs(tf->den[tf->den_deg]) > 1.0e-30) {
        double r = pow(fabs(tf->den[0] / tf->den[tf->den_deg]), 1.0 / (double)tf->den_deg);
        if (isfinite(r) && r > 1.0e-6 && r < 1.0e9) {
            w0 = r;
        }
    }

    size_t mark = rata_arena_mark(scratch);
    RataPoly np_hat, dp_hat;
    if (poly_alloc(&np_hat, tf->num_deg + 1u, scratch) != RATA_OK ||
        poly_alloc(&dp_hat, tf->den_deg + 1u, scratch) != RATA_OK) {
        rata_arena_restore(scratch, mark);
        return RATA_ERR_OUT_OF_MEMORY;
    }
    np_hat.deg = tf->num_deg;
    dp_hat.deg = tf->den_deg;

    double hf_gain = tf->num[tf->num_deg] / tf->den[tf->den_deg];
    double inv_nl = 1.0 / tf->num[tf->num_deg];
    double inv_dl = 1.0 / tf->den[tf->den_deg];
    double wk = 1.0;
    double w_num_top = pow(w0, (double)tf->num_deg);
    double w_den_top = pow(w0, (double)tf->den_deg);
    for (size_t k = 0u; k <= tf->num_deg; ++k) {
        np_hat.coeffs[k] = (tf->num[k] * inv_nl) * (wk / w_num_top);
        wk *= w0;
    }
    wk = 1.0;
    for (size_t k = 0u; k <= tf->den_deg; ++k) {
        dp_hat.coeffs[k] = (tf->den[k] * inv_dl) * (wk / w_den_top);
        wk *= w0;
    }
    np_hat.coeffs[np_hat.deg] = 1.0;
    dp_hat.coeffs[dp_hat.deg] = 1.0;

    /* 3. Monic Euclidean polynomial GCD in normalized s_hat */
    RataPoly a = (np_hat.deg >= dp_hat.deg) ? np_hat : dp_hat;
    RataPoly b = (np_hat.deg >= dp_hat.deg) ? dp_hat : np_hat;
    bool has_gcd = false;
    RataPoly gcd_p = b;
    double eff_tol = (tol > 1.0e-10) ? tol : 1.0e-10;

    while (b.deg > 0u) {
        RataPoly q, r;
        if (poly_divmod(&a, &b, &q, &r, scratch) != RATA_OK) {
            break;
        }
        double r_cut = eff_tol * (poly_max_abs(&a) + poly_max_abs(&b));
        poly_trim(&r, r_cut);
        if (poly_is_zero(&r, r_cut)) {
            has_gcd = true;
            gcd_p = b;
            break;
        }
        double inv_rl = 1.0 / r.coeffs[r.deg];
        for (size_t i = 0u; i < r.deg; ++i) {
            r.coeffs[i] *= inv_rl;
        }
        r.coeffs[r.deg] = 1.0;
        a = b;
        b = r;
    }

    if (!has_gcd || gcd_p.deg == 0u) {
        rata_arena_restore(scratch, mark);
        return RATA_OK;
    }

    RataPoly qn, rn, qd, rd;
    if (poly_divmod(&np_hat, &gcd_p, &qn, &rn, scratch) == RATA_OK &&
        poly_divmod(&dp_hat, &gcd_p, &qd, &rd, scratch) == RATA_OK) {
        /* Unscale back to s: coeff_s[k] = coeff_hat[k] * w0^(deg - k), restoring hf_gain */
        double wn_top = pow(w0, (double)qn.deg);
        double wd_top = pow(w0, (double)qd.deg);
        double gain_scale = hf_gain * (wn_top / wd_top);
        for (size_t k = 0u; k <= qn.deg; ++k) {
            qn.coeffs[k] *= gain_scale * pow(w0, -(double)k) * wd_top;
        }
        for (size_t k = 0u; k <= qd.deg; ++k) {
            qd.coeffs[k] *= pow(w0, (double)(qd.deg - k));
        }
        RataCtrlTf reduced;
        if (ctrl_tf_from_polys(&qn, &qd, &reduced) == RATA_OK) {
            *tf = reduced;
        }
    }

    rata_arena_restore(scratch, mark);
    return RATA_OK;
}

RataStatus ctrl_pid_tf(double kp, double ki, double kd, double tau_d, RataCtrlTf *out) {
    if (out == NULL || !isfinite(kp) || !isfinite(ki) || !isfinite(kd) || !isfinite(tau_d)) {
        return RATA_ERR_INVALID_ARG;
    }
    if (tau_d < 0.0) {
        return RATA_ERR_RANGE;
    }

    bool has_i = (fabs(ki) > 1.0e-15);
    bool has_d = (fabs(kd) > 1.0e-15);

    if (!has_i && !has_d) {
        double n[1] = {kp};
        double d[1] = {1.0};
        return ctrl_tf_from_descending(n, 1u, d, 1u, out);
    }
    if (has_i && !has_d) {
        double n[2] = {kp, ki};
        double d[2] = {1.0, 0.0};
        return ctrl_tf_from_descending(n, 2u, d, 2u, out);
    }
    if (!has_i && has_d) {
        if (tau_d <= 1.0e-15) {
            double n[2] = {kd, kp};
            double d[1] = {1.0};
            return ctrl_tf_from_descending(n, 2u, d, 1u, out);
        }
        double n[2] = {kp * tau_d + kd, kp};
        double d[2] = {tau_d, 1.0};
        return ctrl_tf_from_descending(n, 2u, d, 2u, out);
    }

    /* Full PID */
    if (tau_d <= 1.0e-15) {
        double n[3] = {kd, kp, ki};
        double d[2] = {1.0, 0.0};
        return ctrl_tf_from_descending(n, 3u, d, 2u, out);
    }
    double n[3] = {kp * tau_d + kd, kp + ki * tau_d, ki};
    double d[3] = {tau_d, 1.0, 0.0};
    return ctrl_tf_from_descending(n, 3u, d, 3u, out);
}

RataStatus ctrl_block_series(const RataCtrlTf *g1,
                             const RataCtrlTf *g2,
                             RataCtrlTf *out,
                             RataArena *scratch) {
    if (g1 == NULL || g2 == NULL || out == NULL || scratch == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    size_t mark = rata_arena_mark(scratch);
    RataPoly n1, d1, n2, d2, nr, dr;
    RataStatus st = ctrl_tf_to_polys(g1, &n1, &d1, scratch);
    if (st == RATA_OK) { st = ctrl_tf_to_polys(g2, &n2, &d2, scratch); }
    if (st == RATA_OK) { st = poly_mul(&n1, &n2, &nr, scratch); }
    if (st == RATA_OK) { st = poly_mul(&d1, &d2, &dr, scratch); }
    if (st == RATA_OK) { st = ctrl_tf_from_polys(&nr, &dr, out); }
    if (st == RATA_OK) { (void)ctrl_tf_minreal(out, 1.0e-6, scratch); }
    rata_arena_restore(scratch, mark);
    return st;
}

RataStatus ctrl_block_parallel(const RataCtrlTf *g1,
                               const RataCtrlTf *g2,
                               double sign_g2,
                               RataCtrlTf *out,
                               RataArena *scratch) {
    if (g1 == NULL || g2 == NULL || out == NULL || scratch == NULL || !isfinite(sign_g2)) {
        return RATA_ERR_INVALID_ARG;
    }
    size_t mark = rata_arena_mark(scratch);
    RataPoly n1, d1, n2, d2, t1, t2, t2s, nr, dr;
    RataStatus st = ctrl_tf_to_polys(g1, &n1, &d1, scratch);
    if (st == RATA_OK) { st = ctrl_tf_to_polys(g2, &n2, &d2, scratch); }
    if (st == RATA_OK) { st = poly_mul(&n1, &d2, &t1, scratch); }
    if (st == RATA_OK) { st = poly_mul(&n2, &d1, &t2, scratch); }
    if (st == RATA_OK) { st = poly_scale(&t2, sign_g2, &t2s, scratch); }
    if (st == RATA_OK) { st = poly_add(&t1, &t2s, &nr, scratch); }
    if (st == RATA_OK) { st = poly_mul(&d1, &d2, &dr, scratch); }
    if (st == RATA_OK) { st = ctrl_tf_from_polys(&nr, &dr, out); }
    if (st == RATA_OK) { (void)ctrl_tf_minreal(out, 1.0e-6, scratch); }
    rata_arena_restore(scratch, mark);
    return st;
}

RataStatus ctrl_block_feedback(const RataCtrlTf *g,
                               const RataCtrlTf *h,
                               bool negative_feedback,
                               RataCtrlTf *out,
                               RataArena *scratch) {
    if (g == NULL || h == NULL || out == NULL || scratch == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    size_t mark = rata_arena_mark(scratch);
    RataPoly ng, dg, nh, dh, nr, d_prod, n_prod, dr;
    RataStatus st = ctrl_tf_to_polys(g, &ng, &dg, scratch);
    if (st == RATA_OK) { st = ctrl_tf_to_polys(h, &nh, &dh, scratch); }
    if (st == RATA_OK) { st = poly_mul(&ng, &dh, &nr, scratch); }
    if (st == RATA_OK) { st = poly_mul(&dg, &dh, &d_prod, scratch); }
    if (st == RATA_OK) { st = poly_mul(&ng, &nh, &n_prod, scratch); }
    if (st == RATA_OK) {
        st = negative_feedback
                 ? poly_add(&d_prod, &n_prod, &dr, scratch)
                 : poly_sub(&d_prod, &n_prod, &dr, scratch);
    }
    if (st == RATA_OK && poly_is_zero(&dr, 1.0e-14)) {
        rata_arena_restore(scratch, mark);
        return RATA_ERR_SINGULAR;
    }
    if (st == RATA_OK) {
        st = ctrl_tf_from_polys(&nr, &dr, out);
    }
    if (st == RATA_OK) {
        (void)ctrl_tf_minreal(out, 1.0e-6, scratch);
    }
    rata_arena_restore(scratch, mark);
    return st;
}

/* ---- Block-Diagram Netlist Parser ---- */

typedef struct BlockParser {
    const char *src;
    size_t end;
    size_t pos;
    size_t depth;
    RataCtrlNetlistResult *res;
    RataArena *scratch;
} BlockParser;

static void bp_skip_ws(BlockParser *p) {
    while (p->pos < p->end && isspace((unsigned char)p->src[p->pos])) {
        p->pos++;
    }
}

static bool bp_valid_ident(const char *s, size_t len) {
    if (len == 0u || len >= CTRL_BLOCK_NAME_MAX) {
        return false;
    }
    if (!isalpha((unsigned char)s[0]) && s[0] != '_') {
        return false;
    }
    for (size_t i = 1u; i < len; ++i) {
        if (!isalnum((unsigned char)s[i]) && s[i] != '_') {
            return false;
        }
    }
    return true;
}

static const RataCtrlTf *bp_lookup_block(const RataCtrlNetlistResult *res, const char *name) {
    for (size_t i = 0u; i < res->block_count; ++i) {
        if (strcmp(res->blocks[i].name, name) == 0) {
            return &res->blocks[i].tf;
        }
    }
    return NULL;
}

static RataStatus bp_store_block(RataCtrlNetlistResult *res,
                                 const char *name,
                                 const RataCtrlTf *tf) {
    for (size_t i = 0u; i < res->block_count; ++i) {
        if (strcmp(res->blocks[i].name, name) == 0) {
            res->blocks[i].tf = *tf;
            return RATA_OK;
        }
    }
    if (res->block_count >= CTRL_NETLIST_MAX_BLOCKS) {
        return RATA_ERR_OUT_OF_MEMORY;
    }
    RataCtrlNamedBlock *b = &res->blocks[res->block_count++];
    snprintf(b->name, sizeof(b->name), "%s", name);
    b->tf = *tf;
    return RATA_OK;
}

static RataStatus bp_parse_expr(BlockParser *p, RataCtrlTf *out);

static RataStatus bp_parse_tf_literal(BlockParser *p, RataCtrlTf *out) {
    /* Inside tf(...): either "num_csv ; den_csv" or "gain_csv" */
    size_t start = p->pos;
    int paren = 1;
    size_t semi_pos = (size_t)-1;
    while (p->pos < p->end && paren > 0) {
        char ch = p->src[p->pos];
        if (ch == '(') {
            paren++;
        } else if (ch == ')') {
            paren--;
            if (paren == 0) {
                break;
            }
        } else if (ch == ';' && paren == 1 && semi_pos == (size_t)-1) {
            semi_pos = p->pos;
        }
        p->pos++;
    }
    if (paren != 0 || p->pos >= p->end || p->src[p->pos] != ')') {
        snprintf(p->res->err_msg, sizeof(p->res->err_msg), "unterminated tf(...)");
        return RATA_ERR_PARSE;
    }
    size_t close_pos = p->pos;
    p->pos++; /* consume ')' */

    char nbuf[256];
    char dbuf[256];
    if (semi_pos == (size_t)-1) {
        size_t nl = close_pos - start;
        if (nl == 0u || nl >= sizeof(nbuf)) {
            snprintf(p->res->err_msg, sizeof(p->res->err_msg), "invalid tf(...) numerator");
            return RATA_ERR_PARSE;
        }
        memcpy(nbuf, p->src + start, nl);
        nbuf[nl] = '\0';
        snprintf(dbuf, sizeof(dbuf), "1");
    } else {
        size_t nl = semi_pos - start;
        size_t dl = close_pos - (semi_pos + 1u);
        if (nl == 0u || dl == 0u || nl >= sizeof(nbuf) || dl >= sizeof(dbuf)) {
            snprintf(p->res->err_msg, sizeof(p->res->err_msg), "invalid tf(num; den) syntax");
            return RATA_ERR_PARSE;
        }
        memcpy(nbuf, p->src + start, nl);
        nbuf[nl] = '\0';
        memcpy(dbuf, p->src + semi_pos + 1u, dl);
        dbuf[dl] = '\0';
    }
    RataStatus st = ctrl_tf_parse_descending(nbuf, dbuf, out);
    if (st != RATA_OK) {
        snprintf(p->res->err_msg, sizeof(p->res->err_msg), "invalid polynomial in tf(...)");
    }
    return st;
}

static RataStatus bp_parse_pid_literal(BlockParser *p, RataCtrlTf *out) {
    size_t start = p->pos;
    while (p->pos < p->end && p->src[p->pos] != ')') {
        p->pos++;
    }
    if (p->pos >= p->end || p->src[p->pos] != ')') {
        snprintf(p->res->err_msg, sizeof(p->res->err_msg), "unterminated pid(...)");
        return RATA_ERR_PARSE;
    }
    size_t len = p->pos - start;
    p->pos++;
    if (len == 0u || len >= 192u) {
        snprintf(p->res->err_msg, sizeof(p->res->err_msg), "invalid pid(...) arguments");
        return RATA_ERR_PARSE;
    }
    char abuf[192];
    memcpy(abuf, p->src + start, len);
    abuf[len] = '\0';

    double vals[4] = {0.0, 0.0, 0.0, 0.0};
    size_t cnt = 0u;
    const char *s = abuf;
    while (*s != '\0') {
        while (*s != '\0' && (isspace((unsigned char)*s) || *s == ',')) {
            s++;
        }
        if (*s == '\0') {
            break;
        }
        if (cnt >= 4u) {
            snprintf(p->res->err_msg, sizeof(p->res->err_msg), "pid(...) takes 3 or 4 numbers");
            return RATA_ERR_PARSE;
        }
        char *ep = NULL;
        double v = strtod(s, &ep);
        if (ep == s || !isfinite(v)) {
            snprintf(p->res->err_msg, sizeof(p->res->err_msg), "invalid number in pid(...)");
            return RATA_ERR_PARSE;
        }
        vals[cnt++] = v;
        s = ep;
        while (*s != '\0' && isspace((unsigned char)*s)) {
            s++;
        }
        if (*s != '\0' && *s != ',') {
            snprintf(p->res->err_msg, sizeof(p->res->err_msg), "expected ',' in pid(...)");
            return RATA_ERR_PARSE;
        }
    }
    if (cnt < 3u) {
        snprintf(p->res->err_msg, sizeof(p->res->err_msg), "pid(Kp, Ki, Kd[, tau]) needs >= 3 args");
        return RATA_ERR_PARSE;
    }
    return ctrl_pid_tf(vals[0], vals[1], vals[2], (cnt == 4u) ? vals[3] : 0.0, out);
}

static RataStatus bp_parse_expr(BlockParser *p, RataCtrlTf *out) {
    if (p->depth >= 16u) {
        snprintf(p->res->err_msg, sizeof(p->res->err_msg), "block nesting depth exceeded");
        return RATA_ERR_PARSE;
    }
    bp_skip_ws(p);
    if (p->pos >= p->end) {
        snprintf(p->res->err_msg, sizeof(p->res->err_msg), "unexpected end of block expression");
        return RATA_ERR_PARSE;
    }

    char c0 = p->src[p->pos];
    /* Scalar constant gain (e.g. `1`, `-2.5`, `+0.5`) */
    if (isdigit((unsigned char)c0) || c0 == '+' || c0 == '-' || c0 == '.') {
        char nbuf[64];
        size_t s0 = p->pos;
        if (c0 == '+' || c0 == '-') {
            p->pos++;
        }
        while (p->pos < p->end &&
               (isalnum((unsigned char)p->src[p->pos]) || p->src[p->pos] == '.' ||
                p->src[p->pos] == '+' || p->src[p->pos] == '-')) {
            if ((p->src[p->pos] == '+' || p->src[p->pos] == '-') &&
                p->src[p->pos - 1u] != 'e' && p->src[p->pos - 1u] != 'E') {
                break;
            }
            p->pos++;
        }
        size_t nl = p->pos - s0;
        if (nl == 0u || nl >= sizeof(nbuf)) {
            snprintf(p->res->err_msg, sizeof(p->res->err_msg), "malformed scalar gain");
            return RATA_ERR_PARSE;
        }
        memcpy(nbuf, p->src + s0, nl);
        nbuf[nl] = '\0';
        char *ep = NULL;
        double gval = strtod(nbuf, &ep);
        if (ep == nbuf || *ep != '\0' || !isfinite(gval)) {
            snprintf(p->res->err_msg, sizeof(p->res->err_msg), "invalid scalar gain '%s'", nbuf);
            return RATA_ERR_PARSE;
        }
        double n[1] = {gval};
        double d[1] = {1.0};
        return ctrl_tf_from_descending(n, 1u, d, 1u, out);
    }

    if (!isalpha((unsigned char)c0) && c0 != '_') {
        snprintf(p->res->err_msg, sizeof(p->res->err_msg), "unexpected character in block netlist");
        return RATA_ERR_PARSE;
    }

    size_t id_s = p->pos;
    while (p->pos < p->end &&
           (isalnum((unsigned char)p->src[p->pos]) || p->src[p->pos] == '_')) {
        p->pos++;
    }
    size_t id_len = p->pos - id_s;
    if (id_len >= CTRL_BLOCK_NAME_MAX) {
        snprintf(p->res->err_msg, sizeof(p->res->err_msg), "block identifier too long");
        return RATA_ERR_PARSE;
    }
    char ident[CTRL_BLOCK_NAME_MAX];
    memcpy(ident, p->src + id_s, id_len);
    ident[id_len] = '\0';

    bp_skip_ws(p);
    if (p->pos >= p->end || p->src[p->pos] != '(') {
        const RataCtrlTf *found = bp_lookup_block(p->res, ident);
        if (found == NULL) {
            snprintf(p->res->err_msg, sizeof(p->res->err_msg), "unknown block '%s'", ident);
            return RATA_ERR_PARSE;
        }
        *out = *found;
        return RATA_OK;
    }

    p->pos++; /* consume '(' */
    if (strcmp(ident, "tf") == 0) {
        return bp_parse_tf_literal(p, out);
    }
    if (strcmp(ident, "pid") == 0) {
        return bp_parse_pid_literal(p, out);
    }

    /* Binary block combinators: series, parallel, diff, feedback, posfeedback */
    p->depth++;
    RataCtrlTf a, b;
    RataStatus st = bp_parse_expr(p, &a);
    if (st != RATA_OK) {
        p->depth--;
        return st;
    }
    bp_skip_ws(p);
    if (p->pos >= p->end || p->src[p->pos] != ',') {
        p->depth--;
        snprintf(p->res->err_msg, sizeof(p->res->err_msg), "expected ',' in %s(A, B)", ident);
        return RATA_ERR_PARSE;
    }
    p->pos++;
    st = bp_parse_expr(p, &b);
    p->depth--;
    if (st != RATA_OK) {
        return st;
    }
    bp_skip_ws(p);
    if (p->pos >= p->end || p->src[p->pos] != ')') {
        snprintf(p->res->err_msg, sizeof(p->res->err_msg), "missing ')' after %s(A, B)", ident);
        return RATA_ERR_PARSE;
    }
    p->pos++;

    if (strcmp(ident, "series") == 0 || strcmp(ident, "cascade") == 0) {
        return ctrl_block_series(&a, &b, out, p->scratch);
    }
    if (strcmp(ident, "parallel") == 0) {
        return ctrl_block_parallel(&a, &b, 1.0, out, p->scratch);
    }
    if (strcmp(ident, "diff") == 0) {
        return ctrl_block_parallel(&a, &b, -1.0, out, p->scratch);
    }
    if (strcmp(ident, "feedback") == 0) {
        st = ctrl_block_feedback(&a, &b, true, out, p->scratch);
        if (st == RATA_ERR_SINGULAR) {
            snprintf(p->res->err_msg, sizeof(p->res->err_msg), "ill-posed algebraic loop (1 + G*H == 0)");
        }
        return st;
    }
    if (strcmp(ident, "posfeedback") == 0) {
        st = ctrl_block_feedback(&a, &b, false, out, p->scratch);
        if (st == RATA_ERR_SINGULAR) {
            snprintf(p->res->err_msg, sizeof(p->res->err_msg), "ill-posed algebraic loop (1 - G*H == 0)");
        }
        return st;
    }

    snprintf(p->res->err_msg, sizeof(p->res->err_msg), "unknown block operator '%s'", ident);
    return RATA_ERR_PARSE;
}

static size_t find_top_level_semi(const char *s, size_t start, size_t end) {
    int paren = 0;
    for (size_t i = start; i < end; ++i) {
        if (s[i] == '(') {
            paren++;
        } else if (s[i] == ')' && paren > 0) {
            paren--;
        } else if (s[i] == ';' && paren == 0) {
            return i;
        }
    }
    return end;
}

RataStatus ctrl_eval_block_netlist(const char *src,
                                   size_t len,
                                   RataCtrlNetlistResult *out,
                                   RataCalcSheet *sheet_out,
                                   RataArena *scratch) {
    if (src == NULL || out == NULL || scratch == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    if (sheet_out != NULL) {
        calc_sheet_init(sheet_out,
                        "Rational-Polynomial Block Reduction",
                        "Exact polynomial algebra in s with minimal common pole-zero cancellation.");
    }

    size_t pos = 0u;
    size_t line_no = 0u;
    bool has_any = false;

    while (pos < len) {
        line_no++;
        size_t ls = pos;
        while (pos < len && src[pos] != '\n') {
            pos++;
        }
        size_t le = pos;
        if (pos < len && src[pos] == '\n') {
            pos++;
        }
        if (le > ls && src[le - 1u] == '\r') {
            le--;
        }

        /* Strip '#' and '//' comments before splitting top-level ';'. */
        size_t ce = le;
        for (size_t i = ls; i < le; ++i) {
            if (src[i] == '#') {
                ce = i;
                break;
            }
            if (src[i] == '/' && (i + 1u < le) && src[i + 1u] == '/') {
                ce = i;
                break;
            }
        }

        size_t seg = ls;
        while (seg < ce) {
            size_t semi = find_top_level_semi(src, seg, ce);
            size_t s0 = seg;
            size_t s1 = semi;
            seg = (semi < ce) ? (semi + 1u) : ce;

            while (s0 < s1 && isspace((unsigned char)src[s0])) { s0++; }
            while (s1 > s0 && isspace((unsigned char)src[s1 - 1u])) { s1--; }
            if (s0 >= s1) {
                continue;
            }

            /* Optional "Name = expr" assignment */
            size_t eq = (size_t)-1;
            int paren = 0;
            for (size_t i = s0; i < s1; ++i) {
                if (src[i] == '(') { paren++; }
                else if (src[i] == ')' && paren > 0) { paren--; }
                else if (src[i] == '=' && paren == 0) { eq = i; break; }
            }

            char bname[CTRL_BLOCK_NAME_MAX];
            size_t expr_s = s0;
            if (eq != (size_t)-1) {
                size_t ls_id = s0;
                size_t le_id = eq;
                while (le_id > ls_id && isspace((unsigned char)src[le_id - 1u])) { le_id--; }
                if (!bp_valid_ident(src + ls_id, le_id - ls_id)) {
                    out->err_line = line_no;
                    snprintf(out->err_msg, sizeof(out->err_msg), "invalid block name before '='");
                    return RATA_ERR_PARSE;
                }
                memcpy(bname, src + ls_id, le_id - ls_id);
                bname[le_id - ls_id] = '\0';
                expr_s = eq + 1u;
            } else {
                snprintf(bname, sizeof(bname), "T");
            }

            BlockParser bp;
            bp.src = src;
            bp.end = s1;
            bp.pos = expr_s;
            bp.depth = 0u;
            bp.res = out;
            bp.scratch = scratch;

            RataCtrlTf tf;
            RataStatus st = bp_parse_expr(&bp, &tf);
            if (st != RATA_OK) {
                out->err_line = line_no;
                if (out->err_msg[0] == '\0') {
                    snprintf(out->err_msg, sizeof(out->err_msg), "%s", rata_status_str(st));
                }
                return st;
            }
            bp_skip_ws(&bp);
            if (bp.pos != bp.end) {
                out->err_line = line_no;
                snprintf(out->err_msg, sizeof(out->err_msg), "unexpected trailing tokens");
                return RATA_ERR_PARSE;
            }

            st = bp_store_block(out, bname, &tf);
            if (st != RATA_OK) {
                out->err_line = line_no;
                snprintf(out->err_msg, sizeof(out->err_msg), "block limit reached");
                return st;
            }
            out->final_tf = tf;
            snprintf(out->final_name, sizeof(out->final_name), "%s", bname);
            has_any = true;

            if (sheet_out != NULL && sheet_out->step_count < CALC_SHEET_MAX_STEPS) {
                char ns[72], ds[72], fml[CALC_MARKUP_MAX], sub[CALC_TEXT_MAX], badge[64];
                ctrl_format_poly_s(tf.num, tf.num_deg, ns, sizeof(ns));
                ctrl_format_poly_s(tf.den, tf.den_deg, ds, sizeof(ds));
                snprintf(fml, sizeof(fml), "%.28s(s) = frac{%.68s}{%.68s}", bname, ns, ds);
                size_t elen = s1 - expr_s;
                while (elen > 0u && isspace((unsigned char)src[expr_s])) {
                    expr_s++;
                    elen--;
                }
                if (elen >= sizeof(sub)) {
                    elen = sizeof(sub) - 1u;
                }
                memcpy(sub, src + expr_s, elen);
                sub[elen] = '\0';
                snprintf(badge, sizeof(badge), "deg %zu/%zu", tf.num_deg, tf.den_deg);
                calc_sheet_add_step(sheet_out, bname, fml, sub, (double)tf.den_deg, badge, "");
            }
        }
    }

    if (!has_any) {
        out->err_line = 1u;
        snprintf(out->err_msg, sizeof(out->err_msg), "block netlist is empty");
        return RATA_ERR_PARSE;
    }
    return RATA_OK;
}

RataStatus ctrl_eval_block_netlist_cstr(const char *src,
                                        RataCtrlNetlistResult *out,
                                        RataCalcSheet *sheet_out,
                                        RataArena *scratch) {
    if (src == NULL) {
        return RATA_ERR_INVALID_ARG;
    }
    return ctrl_eval_block_netlist(src, strlen(src), out, sheet_out, scratch);
}

static bool tf_is_zero_entry(const RataCtrlTf *tf) {
    for (size_t i = 0u; i <= tf->num_deg; ++i) {
        if (fabs(tf->num[i]) > 1.0e-13) {
            return false;
        }
    }
    return true;
}

static RataStatus tf_invert(const RataCtrlTf *in, RataCtrlTf *out) {
    RataPoly np, dp;
    double nb[RATA_CTRL_MAX_COEFFS];
    double db[RATA_CTRL_MAX_COEFFS];
    poly_init(&np, nb, RATA_CTRL_MAX_COEFFS, in->den, in->den_deg + 1u);
    poly_init(&dp, db, RATA_CTRL_MAX_COEFFS, in->num, in->num_deg + 1u);
    return ctrl_tf_from_polys(&np, &dp, out);
}

RataStatus ctrl_tf_solve_linear(RataCtrlTf *aug,
                                size_t n,
                                RataCtrlTf *sol_out,
                                RataArena *scratch) {
    if (aug == NULL || sol_out == NULL || scratch == NULL || n == 0u || n > 28u) {
        return RATA_ERR_INVALID_ARG;
    }
    size_t stride = n + 1u;

    for (size_t col = 0u; col < n; ++col) {
        /* Choose non-zero pivot row >= col with lowest polynomial complexity, largest |lead| tiebreak */
        size_t best_r = n;
        size_t best_deg = (size_t)-1;
        double best_mag = 0.0;
        for (size_t r = col; r < n; ++r) {
            const RataCtrlTf *cand = &aug[r * stride + col];
            if (tf_is_zero_entry(cand)) {
                continue;
            }
            size_t dsum = cand->num_deg + cand->den_deg;
            double mag = fabs(cand->num[cand->num_deg]);
            if (best_r == n || dsum < best_deg || (dsum == best_deg && mag > best_mag)) {
                best_r = r;
                best_deg = dsum;
                best_mag = mag;
            }
        }
        if (best_r == n) {
            return RATA_ERR_SINGULAR;
        }
        if (best_r != col) {
            for (size_t c = col; c <= n; ++c) {
                RataCtrlTf tmp = aug[col * stride + c];
                aug[col * stride + c] = aug[best_r * stride + c];
                aug[best_r * stride + c] = tmp;
            }
        }

        RataCtrlTf inv_piv;
        RataStatus st = tf_invert(&aug[col * stride + col], &inv_piv);
        if (st != RATA_OK) {
            return RATA_ERR_SINGULAR;
        }
        double one_c[1] = {1.0};
        (void)ctrl_tf_from_descending(one_c, 1u, one_c, 1u, &aug[col * stride + col]);
        for (size_t c = col + 1u; c <= n; ++c) {
            if (!tf_is_zero_entry(&aug[col * stride + c])) {
                RataCtrlTf scaled;
                st = ctrl_block_series(&aug[col * stride + c], &inv_piv, &scaled, scratch);
                if (st != RATA_OK) {
                    return st;
                }
                aug[col * stride + c] = scaled;
            }
        }

        /* Gauss-Jordan elimination on all other rows */
        for (size_t r = 0u; r < n; ++r) {
            if (r == col) {
                continue;
            }
            RataCtrlTf factor = aug[r * stride + col];
            if (tf_is_zero_entry(&factor)) {
                continue;
            }
            double z_c[1] = {0.0};
            (void)ctrl_tf_from_descending(z_c, 1u, one_c, 1u, &aug[r * stride + col]);
            for (size_t c = col + 1u; c <= n; ++c) {
                if (tf_is_zero_entry(&aug[col * stride + c])) {
                    continue;
                }
                RataCtrlTf prod, updated;
                st = ctrl_block_series(&factor, &aug[col * stride + c], &prod, scratch);
                if (st != RATA_OK) {
                    return st;
                }
                st = ctrl_block_parallel(&aug[r * stride + c], &prod, -1.0, &updated, scratch);
                if (st != RATA_OK) {
                    return st;
                }
                aug[r * stride + c] = updated;
            }
        }
    }

    for (size_t i = 0u; i < n; ++i) {
        sol_out[i] = aug[i * stride + n];
        (void)ctrl_tf_minreal(&sol_out[i], 1.0e-5, scratch);
    }
    return RATA_OK;
}
