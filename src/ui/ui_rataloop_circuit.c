#include "ui/ui_rataloop_circuit.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui/ui_ratacalc.h"
#include "ui/ui_rataloop_canvas.h"
#include "ui/ui_widgets.h"

/* ---- Tab 1: Interactive RLC + Op-Amp + DC-Motor Schematic Canvas ---- */

static void draw_schematic_symbol(RataCircuitCompKind kind,
                                  Vector2 a,
                                  Vector2 b,
                                  float offset_perp,
                                  const char *label,
                                  Color col,
                                  const RataTheme *t) {
    float dx = b.x - a.x;
    float dy = b.y - a.y;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 6.0f) {
        return;
    }
    Vector2 u = {dx / len, dy / len};
    Vector2 n = {-u.y, u.x};

    /* Orthogonal parallel-branch dogleg if offset_perp != 0 */
    Vector2 p0 = {a.x + n.x * offset_perp, a.y + n.y * offset_perp};
    Vector2 p1 = {b.x + n.x * offset_perp, b.y + n.y * offset_perp};
    if (fabsf(offset_perp) > 1.0f) {
        DrawLineEx(a, p0, 1.6f, col);
        DrawLineEx(b, p1, 1.6f, col);
    }

    Vector2 mid = {(p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f};

    if (kind == CIRC_WIRE) {
        DrawLineEx(p0, p1, 1.8f, col);
        return;
    }

    if (kind == CIRC_RES) {
        float half_body = (len > 54.0f) ? 20.0f : (len * 0.34f);
        Vector2 s0 = {mid.x - u.x * half_body, mid.y - u.y * half_body};
        Vector2 s1 = {mid.x + u.x * half_body, mid.y + u.y * half_body};
        DrawLineEx(p0, s0, 1.6f, col);
        DrawLineEx(s1, p1, 1.6f, col);

        Vector2 prev = s0;
        for (int k = 1; k <= 6; ++k) {
            float f = ((float)k - 0.5f) / 6.0f;
            float side = ((k & 1) != 0) ? 6.5f : -6.5f;
            Vector2 pk = {s0.x + u.x * (2.0f * half_body * f) + n.x * side,
                          s0.y + u.y * (2.0f * half_body * f) + n.y * side};
            DrawLineEx(prev, pk, 1.7f, col);
            prev = pk;
        }
        DrawLineEx(prev, s1, 1.7f, col);
    } else if (kind == CIRC_CAP) {
        float gap = 4.5f;
        float plate = 10.5f;
        Vector2 c0 = {mid.x - u.x * gap, mid.y - u.y * gap};
        Vector2 c1 = {mid.x + u.x * gap, mid.y + u.y * gap};
        DrawLineEx(p0, c0, 1.6f, col);
        DrawLineEx(c1, p1, 1.6f, col);
        DrawLineEx((Vector2){c0.x - n.x * plate, c0.y - n.y * plate},
                   (Vector2){c0.x + n.x * plate, c0.y + n.y * plate}, 2.2f, col);
        DrawLineEx((Vector2){c1.x - n.x * plate, c1.y - n.y * plate},
                   (Vector2){c1.x + n.x * plate, c1.y + n.y * plate}, 2.2f, col);
    } else if (kind == CIRC_IND) {
        float half_body = (len > 56.0f) ? 22.0f : (len * 0.36f);
        Vector2 s0 = {mid.x - u.x * half_body, mid.y - u.y * half_body};
        Vector2 s1 = {mid.x + u.x * half_body, mid.y + u.y * half_body};
        DrawLineEx(p0, s0, 1.6f, col);
        DrawLineEx(s1, p1, 1.6f, col);
        for (int coil = 0; coil < 4; ++coil) {
            float f0 = (float)coil / 4.0f;
            float f1 = (float)(coil + 1) / 4.0f;
            Vector2 q0 = {s0.x + u.x * (2.0f * half_body * f0), s0.y + u.y * (2.0f * half_body * f0)};
            Vector2 q1 = {s0.x + u.x * (2.0f * half_body * f1), s0.y + u.y * (2.0f * half_body * f1)};
            Vector2 qm = {(q0.x + q1.x) * 0.5f - n.x * 8.5f, (q0.y + q1.y) * 0.5f - n.y * 8.5f};
            Vector2 prv = q0;
            for (int seg = 1; seg <= 6; ++seg) {
                Vector2 cur = ui_rataloop_bezier_q(q0, qm, q1, (float)seg / 6.0f);
                DrawLineEx(prv, cur, 1.7f, col);
                prv = cur;
            }
        }
    }

    if (label != NULL && label[0] != '\0') {
        float lx = mid.x + n.x * ((n.y <= 0.0f) ? 14.0f : -18.0f) - 18.0f;
        float ly = mid.y + n.y * ((n.y <= 0.0f) ? 14.0f : -18.0f) - 6.0f;
        ui_draw_text(t, label, lx, ly, 11.2f, t->text_primary);
    }
}

static void fit_circuit_view(RataLoopState *st, Rectangle area) {
    float xmin = 1.0e9f, xmax = -1.0e9f, ymin = 1.0e9f, ymax = -1.0e9f;
    bool any = false;
    for (size_t i = 0u; i < CTRL_CIRC_MAX_NODES; ++i) {
        if (st->circuit.nodes[i].used) {
            any = true;
            float nx = st->circuit.nodes[i].x;
            float ny = st->circuit.nodes[i].y;
            if (nx - 45.0f < xmin) { xmin = nx - 45.0f; }
            if (nx + 55.0f > xmax) { xmax = nx + 55.0f; }
            if (ny - 45.0f < ymin) { ymin = ny - 45.0f; }
            if (ny + 45.0f > ymax) { ymax = ny + 45.0f; }
        }
    }
    if (!any) {
        st->circ_pan = (Vector2){20.0f, 20.0f};
        st->circ_zoom = 1.0f;
        return;
    }
    float sx = (xmax - xmin > 100.0f) ? (xmax - xmin) : 360.0f;
    float sy = (ymax - ymin > 80.0f) ? (ymax - ymin) : 200.0f;
    float zx = (area.width - 36.0f) / sx;
    float zy = (area.height - 32.0f) / sy;
    float z = (zx < zy) ? zx : zy;
    if (z > 1.25f) { z = 1.25f; }
    if (z < 0.55f) { z = 0.55f; }
    st->circ_zoom = z;
    st->circ_pan.x = (area.width - sx * z) * 0.5f - xmin * z;
    st->circ_pan.y = (area.height - sy * z) * 0.5f - ymin * z;
}

static int32_t hit_circuit_node(const RataCtrlCircuit *circ, Rectangle area, Vector2 pan, float zoom, Vector2 m) {
    for (size_t i = 0u; i < CTRL_CIRC_MAX_NODES; ++i) {
        if (circ->nodes[i].used) {
            Vector2 p = ui_rataloop_w2s((Vector2){circ->nodes[i].x, circ->nodes[i].y}, area, pan, zoom);
            if (CheckCollisionPointCircle(m, p, 12.0f)) {
                return (int32_t)i;
            }
        }
    }
    return -1;
}

static void sync_motor_fields(RataLoopState *st, const RataCircuitComp *c) {
    snprintf(st->circ_motor_la_str, sizeof(st->circ_motor_la_str), "%.4g", c->la_h);
    snprintf(st->circ_motor_kt_str, sizeof(st->circ_motor_kt_str), "%.4g", c->kt_nm_a);
    snprintf(st->circ_motor_j_str, sizeof(st->circ_motor_j_str), "%.4g", c->j_kgm2);
    snprintf(st->circ_motor_b_str, sizeof(st->circ_motor_b_str), "%.4g", c->b_nms);
}

static void draw_circuit_canvas(RataLoopState *st, Rectangle panel, RataWorkspaceCtx *ctx) {
    const RataTheme *t = ctx->theme;
    ui_draw_panel(panel, t);
    ui_draw_section_title((Rectangle){panel.x, panel.y, panel.width, 28.0f},
                          "Electrical Schematic",
                          t);

    Rectangle area = {panel.x + 2.0f, panel.y + 29.0f, panel.width - 4.0f, panel.height - 31.0f};
    if (ui_button((Rectangle){panel.x + panel.width - 66.0f, panel.y + 3.0f, 60.0f, 22.0f}, "Fit", false, t)) {
        fit_circuit_view(st, area);
    }
    if (st->circ_zoom <= 0.05f) {
        fit_circuit_view(st, area);
    }

    /* Precompute component midpoint positions for hit-testing & parallel-branch spreading */
    Vector2 comp_mid[CTRL_CIRC_MAX_COMPS];
    float comp_off[CTRL_CIRC_MAX_COMPS];
    for (size_t i = 0u; i < st->circuit.comp_count; ++i) {
        const RataCircuitComp *ci = &st->circuit.comps[i];
        comp_off[i] = 0.0f;
        if (ci->kind == CIRC_OPAMP || ci->kind == CIRC_DCMOTOR) {
            Vector2 pb = ui_rataloop_w2s((Vector2){st->circuit.nodes[ci->node_b].x, st->circuit.nodes[ci->node_b].y},
                                         area, st->circ_pan, st->circ_zoom);
            Vector2 pc = ui_rataloop_w2s((Vector2){st->circuit.nodes[ci->node_c].x, st->circuit.nodes[ci->node_c].y},
                                         area, st->circ_pan, st->circ_zoom);
            comp_mid[i] = (Vector2){(pb.x + pc.x) * 0.5f,
                                    (pb.y + pc.y) * 0.5f + ((ci->kind == CIRC_OPAMP) ? 38.0f : 0.0f)};
            continue;
        }
        int32_t lo = (ci->node_a < ci->node_b) ? ci->node_a : ci->node_b;
        int32_t hi = (ci->node_a < ci->node_b) ? ci->node_b : ci->node_a;
        int total_par = 0, my_rank = 0;
        for (size_t j = 0u; j < st->circuit.comp_count; ++j) {
            const RataCircuitComp *cj = &st->circuit.comps[j];
            if (cj->kind == CIRC_OPAMP || cj->kind == CIRC_DCMOTOR) { continue; }
            int32_t jlo = (cj->node_a < cj->node_b) ? cj->node_a : cj->node_b;
            int32_t jhi = (cj->node_a < cj->node_b) ? cj->node_b : cj->node_a;
            if (jlo == lo && jhi == hi) {
                if (j < i) { my_rank++; }
                total_par++;
            }
        }
        float off = ((float)my_rank - 0.5f * (float)(total_par - 1)) * 38.0f * st->circ_zoom;
        Vector2 p_lo = ui_rataloop_w2s((Vector2){st->circuit.nodes[lo].x, st->circuit.nodes[lo].y},
                                       area, st->circ_pan, st->circ_zoom);
        Vector2 p_hi = ui_rataloop_w2s((Vector2){st->circuit.nodes[hi].x, st->circuit.nodes[hi].y},
                                       area, st->circ_pan, st->circ_zoom);
        float dx = p_hi.x - p_lo.x, dy = p_hi.y - p_lo.y;
        float len = sqrtf(dx * dx + dy * dy);
        Vector2 n = (len > 1.0f) ? (Vector2){-dy / len, dx / len} : (Vector2){0.0f, -1.0f};
        comp_off[i] = (ci->node_a == lo) ? off : -off;
        comp_mid[i] = (Vector2){(p_lo.x + p_hi.x) * 0.5f + n.x * off,
                                (p_lo.y + p_hi.y) * 0.5f + n.y * off};
    }

    Vector2 mouse = GetMousePosition();
    bool inside = CheckCollisionPointRec(mouse, area);
    if (inside) {
        float wheel = GetMouseWheelMove();
        if (fabsf(wheel) > 0.01f) {
            Vector2 wb = ui_rataloop_s2w(mouse, area, st->circ_pan, st->circ_zoom);
            st->circ_zoom *= (wheel > 0.0f) ? 1.12f : 0.89f;
            if (st->circ_zoom < 0.45f) { st->circ_zoom = 0.45f; }
            if (st->circ_zoom > 2.20f) { st->circ_zoom = 2.20f; }
            st->circ_pan.x = mouse.x - area.x - wb.x * st->circ_zoom;
            st->circ_pan.y = mouse.y - area.y - wb.y * st->circ_zoom;
        }

        bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !shift) {
            int32_t hn = hit_circuit_node(&st->circuit, area, st->circ_pan, st->circ_zoom, mouse);
            int32_t hc = -1;
            if (hn < 0) {
                for (size_t i = 0u; i < st->circuit.comp_count; ++i) {
                    if (CheckCollisionPointCircle(mouse, comp_mid[i], 20.0f)) {
                        hc = (int32_t)i;
                        break;
                    }
                }
            }
            if (hn >= 0) {
                st->circ_sel_node = hn;
                st->circ_sel_comp = -1;
                st->circ_drag_node = hn;
                Vector2 np = ui_rataloop_w2s((Vector2){st->circuit.nodes[hn].x, st->circuit.nodes[hn].y},
                                             area, st->circ_pan, st->circ_zoom);
                st->circ_drag_offset = (Vector2){mouse.x - np.x, mouse.y - np.y};
            } else if (hc >= 0) {
                st->circ_sel_comp = hc;
                st->circ_sel_node = -1;
                if (st->circuit.comps[hc].kind == CIRC_DCMOTOR) {
                    sync_motor_fields(st, &st->circuit.comps[hc]);
                }
            } else {
                st->circ_panning = true;
                st->circ_pan_mouse0 = mouse;
                st->circ_pan_start = st->circ_pan;
            }
        } else if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) ||
                   (shift && IsMouseButtonPressed(MOUSE_BUTTON_LEFT))) {
            int32_t hn = hit_circuit_node(&st->circuit, area, st->circ_pan, st->circ_zoom, mouse);
            if (hn >= 0) {
                st->circ_wire_from = hn;
                st->circ_wire_mouse = mouse;
                st->circ_sel_node = hn;
                st->circ_sel_comp = -1;
            } else {
                Vector2 wc = ui_rataloop_s2w(mouse, area, st->circ_pan, st->circ_zoom);
                int32_t nn = ctrl_circuit_add_node(&st->circuit, NULL,
                                                   roundf(wc.x / 5.0f) * 5.0f,
                                                   roundf(wc.y / 5.0f) * 5.0f);
                if (nn >= 0) {
                    st->circ_sel_node = nn;
                    st->circ_sel_comp = -1;
                }
            }
        }
    }

    if (st->circ_drag_node >= 0) {
        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) &&
            st->circ_drag_node < (int32_t)CTRL_CIRC_MAX_NODES &&
            st->circuit.nodes[st->circ_drag_node].used) {
            Vector2 sc = {mouse.x - st->circ_drag_offset.x, mouse.y - st->circ_drag_offset.y};
            Vector2 wc = ui_rataloop_s2w(sc, area, st->circ_pan, st->circ_zoom);
            st->circuit.nodes[st->circ_drag_node].x = roundf(wc.x / 5.0f) * 5.0f;
            st->circuit.nodes[st->circ_drag_node].y = roundf(wc.y / 5.0f) * 5.0f;
        } else {
            st->circ_drag_node = -1;
        }
    }
    if (st->circ_panning) {
        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            st->circ_pan.x = st->circ_pan_start.x + (mouse.x - st->circ_pan_mouse0.x);
            st->circ_pan.y = st->circ_pan_start.y + (mouse.y - st->circ_pan_mouse0.y);
        } else {
            st->circ_panning = false;
        }
    }
    if (st->circ_wire_from >= 0) {
        st->circ_wire_mouse = mouse;
        if (IsMouseButtonReleased(MOUSE_BUTTON_RIGHT) || IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
            int32_t dst = hit_circuit_node(&st->circuit, area, st->circ_pan, st->circ_zoom, mouse);
            if (dst >= 0 && dst != st->circ_wire_from) {
                RataCircuitCompKind k = (RataCircuitCompKind)st->circ_tool_kind;
                if (k == CIRC_OPAMP || k == CIRC_DCMOTOR) { k = CIRC_RES; }
                int32_t nc = ctrl_circuit_add_comp(&st->circuit, k, st->circ_wire_from, dst, 0, NULL);
                if (nc >= 0) {
                    st->circ_sel_comp = nc;
                    st->circ_sel_node = -1;
                    ui_rataloop_reset_views(st);
                }
            }
            st->circ_wire_from = -1;
        }
    }

    if (ctx->focus != NULL && ctx->focus->active_id == 0 &&
        (IsKeyPressed(KEY_DELETE) || IsKeyPressed(KEY_BACKSPACE))) {
        if (st->circ_sel_comp >= 0 && st->circ_sel_comp < (int32_t)st->circuit.comp_count) {
            ctrl_circuit_remove_comp(&st->circuit, (size_t)st->circ_sel_comp);
            st->circ_sel_comp = -1;
            ui_rataloop_reset_views(st);
        } else if (st->circ_sel_node > 0) {
            ctrl_circuit_remove_node(&st->circuit, st->circ_sel_node);
            st->circ_sel_node = -1;
            ui_rataloop_reset_views(st);
        }
    }

    /* Render Schematic */
    DrawRectangleRec(area, t->bg_plot);
    ui_begin_scissor(t, area.x, area.y, area.width, area.height);
    ui_rataloop_draw_dot_grid(area, st->circ_pan, st->circ_zoom, t);

    /* 1. Components */
    for (size_t i = 0u; i < st->circuit.comp_count; ++i) {
        const RataCircuitComp *c = &st->circuit.comps[i];
        bool sel = ((int32_t)i == st->circ_sel_comp);
        Color col = sel ? t->accent : t->traces[0];
        Vector2 pa = ui_rataloop_w2s((Vector2){st->circuit.nodes[c->node_a].x, st->circuit.nodes[c->node_a].y},
                                     area, st->circ_pan, st->circ_zoom);
        Vector2 pb = ui_rataloop_w2s((Vector2){st->circuit.nodes[c->node_b].x, st->circuit.nodes[c->node_b].y},
                                     area, st->circ_pan, st->circ_zoom);

        if (c->kind == CIRC_OPAMP) {
            Vector2 pc = ui_rataloop_w2s((Vector2){st->circuit.nodes[c->node_c].x, st->circuit.nodes[c->node_c].y},
                                         area, st->circ_pan, st->circ_zoom);
            Vector2 om = {(pb.x + pc.x) * 0.5f, (pb.y + pc.y) * 0.5f + 38.0f};
            Vector2 v_tip = {om.x + 22.0f, om.y};
            Vector2 v_top = {om.x - 18.0f, om.y - 19.0f};
            Vector2 v_bot = {om.x - 18.0f, om.y + 19.0f};
            /* Clean orthogonal L-shaped leads from V- and to Vout */
            Vector2 pin_m = {om.x - 18.0f, om.y - 8.5f};
            Vector2 pin_p = {om.x - 18.0f, om.y + 8.5f};
            DrawLineEx(pb, (Vector2){pb.x, pin_m.y}, 1.5f, col);
            DrawLineEx((Vector2){pb.x, pin_m.y}, pin_m, 1.5f, col);
            DrawLineEx(v_tip, (Vector2){pc.x, v_tip.y}, 1.6f, col);
            DrawLineEx((Vector2){pc.x, v_tip.y}, pc, 1.6f, col);
            if (c->node_a == 0) {
                /* Local textbook GND symbol right below grounded V+ pin */
                Vector2 gp = {pin_p.x - 10.0f, pin_p.y + 12.0f};
                DrawLineEx(pin_p, (Vector2){gp.x, pin_p.y}, 1.5f, t->text_secondary);
                DrawLineEx((Vector2){gp.x, pin_p.y}, gp, 1.5f, t->text_secondary);
                DrawLineEx((Vector2){gp.x - 8.0f, gp.y}, (Vector2){gp.x + 8.0f, gp.y}, 1.8f, t->text_secondary);
                DrawLineEx((Vector2){gp.x - 5.0f, gp.y + 4.0f}, (Vector2){gp.x + 5.0f, gp.y + 4.0f}, 1.6f, t->text_secondary);
                DrawLineEx((Vector2){gp.x - 2.5f, gp.y + 8.0f}, (Vector2){gp.x + 2.5f, gp.y + 8.0f}, 1.6f, t->text_secondary);
            } else {
                DrawLineEx(pa, pin_p, 1.5f, t->text_muted);
            }
            DrawTriangle(v_top, v_bot, v_tip, t->bg_panel);
            DrawTriangle(v_top, v_tip, v_bot, t->bg_panel);
            DrawLineEx(v_top, v_bot, 1.8f, col);
            DrawLineEx(v_bot, v_tip, 1.8f, col);
            DrawLineEx(v_tip, v_top, 1.8f, col);
            ui_draw_text(t, "-", om.x - 14.0f, om.y - 16.0f, 12.0f, t->warning);
            ui_draw_text(t, "+", om.x - 14.0f, om.y + 1.0f, 12.0f, t->success);
            ui_draw_text(t, c->name, om.x - 8.0f, om.y + 21.0f, 11.0f, t->accent);
        } else if (c->kind == CIRC_DCMOTOR) {
            Vector2 pc = ui_rataloop_w2s((Vector2){st->circuit.nodes[c->node_c].x, st->circuit.nodes[c->node_c].y},
                                         area, st->circ_pan, st->circ_zoom);
            Vector2 mm = {(pa.x + pc.x) * 0.5f, pa.y};
            DrawLineEx(pa, (Vector2){mm.x - 22.0f, mm.y}, 1.8f, col);
            DrawLineEx((Vector2){mm.x, mm.y + 22.0f}, pb, 1.5f, t->text_muted);
            DrawLineEx((Vector2){mm.x + 22.0f, mm.y}, pc, 2.0f, t->traces[2]);
            DrawCircleV(mm, 22.0f, t->bg_panel);
            DrawCircleLines((int)mm.x, (int)mm.y, 22.0f, col);
            ui_draw_text(t, "M", mm.x - 5.5f, mm.y - 7.0f, 14.0f, t->accent);
            ui_draw_text(t, c->motor_pos_out ? "DC Motor (Theta)" : "DC Motor (Omega)",
                         mm.x - 44.0f, mm.y - 38.0f, 11.2f, t->text_primary);
        } else {
            char lbl[48];
            if (c->kind == CIRC_WIRE) {
                lbl[0] = '\0';
            } else {
                snprintf(lbl, sizeof(lbl), "%s=%s", c->name, c->value_str);
            }
            draw_schematic_symbol(c->kind, pa, pb, comp_off[i], lbl, col, t);
        }
    }

    if (st->circ_wire_from >= 0 && st->circ_wire_from < (int32_t)CTRL_CIRC_MAX_NODES) {
        Vector2 p0 = ui_rataloop_w2s((Vector2){st->circuit.nodes[st->circ_wire_from].x,
                                               st->circuit.nodes[st->circ_wire_from].y},
                                     area, st->circ_pan, st->circ_zoom);
        DrawLineEx(p0, st->circ_wire_mouse, 1.8f, t->accent);
    }

    /* 2. Circuit Nodes (GND, Vin, Vout, internal nodes) */
    for (size_t i = 0u; i < CTRL_CIRC_MAX_NODES; ++i) {
        if (!st->circuit.nodes[i].used) {
            continue;
        }
        /* Hide standalone global GND dot when all GND connections are local op-amp grounds */
        if (i == 0u) {
            bool non_oa_gnd = false;
            for (size_t k = 0u; k < st->circuit.comp_count; ++k) {
                const RataCircuitComp *ck = &st->circuit.comps[k];
                if (ck->kind != CIRC_OPAMP && (ck->node_a == 0 || ck->node_b == 0)) {
                    non_oa_gnd = true;
                    break;
                }
            }
            if (!non_oa_gnd && st->circ_sel_node != 0) {
                continue;
            }
        }
        Vector2 p = ui_rataloop_w2s((Vector2){st->circuit.nodes[i].x, st->circuit.nodes[i].y},
                                    area, st->circ_pan, st->circ_zoom);
        bool sel = ((int32_t)i == st->circ_sel_node);
        if (i == 0u) {
            DrawLineEx(p, (Vector2){p.x, p.y + 10.0f}, 1.8f, t->text_secondary);
            DrawLineEx((Vector2){p.x - 12.0f, p.y + 10.0f}, (Vector2){p.x + 12.0f, p.y + 10.0f}, 2.0f, t->text_secondary);
            DrawLineEx((Vector2){p.x - 8.0f, p.y + 15.0f},  (Vector2){p.x + 8.0f, p.y + 15.0f}, 1.8f, t->text_secondary);
            DrawLineEx((Vector2){p.x - 4.0f, p.y + 20.0f},  (Vector2){p.x + 4.0f, p.y + 20.0f}, 1.8f, t->text_secondary);
            DrawCircleV(p, 4.5f, sel ? t->accent : t->text_secondary);
            ui_draw_text(t, "GND", p.x + 14.0f, p.y + 6.0f, 11.0f, t->text_muted);
        } else {
            bool is_in = ((int32_t)i == st->circuit.in_node);
            bool is_out = ((int32_t)i == st->circuit.out_node);
            Color nc = is_in ? t->accent : (is_out ? t->success : t->text_primary);
            DrawCircleV(p, (is_in || is_out) ? 6.5f : 5.0f, nc);
            if (sel) {
                DrawCircleLines((int)p.x, (int)p.y, 10.0f, t->accent);
            }
            const char *lbl = st->circuit.nodes[i].label;
            char ntag[36];
            if (is_in && strcmp(lbl, "Vin") != 0) {
                snprintf(ntag, sizeof(ntag), "%s [Vin]", lbl);
            } else if (is_out && strcmp(lbl, "Vout") != 0) {
                snprintf(ntag, sizeof(ntag), "%s [Vout]", lbl);
            } else {
                snprintf(ntag, sizeof(ntag), "%s", lbl);
            }
            ui_draw_text(t, ntag, p.x - 14.0f, p.y - 21.0f, 11.4f, nc);
        }
    }

    ui_ratacalc_draw_elided(t,
                            "Drag: move node  |  R-Drag / Shift-Drag: place R/C/L  |  R-Click empty: +Node  |  Del: remove",
                            area.x + 8.0f, area.y + area.height - 17.0f, area.width - 16.0f,
                            11.0f, t->text_muted);
    EndScissorMode();
}

void ui_rataloop_draw_circuit_tab(RataLoopState *st,
                                  const RataLoopResolved *sys,
                                  Rectangle body,
                                  RataWorkspaceCtx *ctx) {
    const RataTheme *t = ctx->theme;
    float left_w = 342.0f;
    Rectangle left = {body.x, body.y, left_w, body.height};
    Rectangle right = {body.x + left_w + 8.0f, body.y, body.width - left_w - 8.0f, body.height};

    ui_draw_panel(left, t);
    ui_draw_section_title((Rectangle){left.x, left.y, left.width, 28.0f},
                          "Circuit Builder -> Exact G(s)", t);

    float x = left.x + 8.0f;
    float w = left.width - 16.0f;
    float y = left.y + 34.0f;

    /* 6 EE Circuit Presets (2 rows x 3 buttons) */
    ui_draw_text(t, "EE Control Circuit Presets:", x, y, 11.5f, t->text_secondary);
    y += 16.0f;
    float pw = (w - 6.0f) / 3.0f;
    bool changed = false;
    for (int p = 0; p < CIRC_PRESET_COUNT; ++p) {
        int col = p % 3;
        int row = p / 3;
        Rectangle pb = {x + (float)col * (pw + 3.0f), y + (float)row * 25.0f, pw, 22.0f};
        if (ui_button(pb, ctrl_circuit_preset_name((RataCircuitPreset)p), false, t)) {
            ctrl_circuit_load_preset(&st->circuit, (RataCircuitPreset)p);
            st->circ_sel_comp = 0;
            st->circ_sel_node = -1;
            st->circ_zoom = 0.0f;
            if (st->circuit.comp_count > 0u && st->circuit.comps[0].kind == CIRC_DCMOTOR) {
                sync_motor_fields(st, &st->circuit.comps[0]);
            }
            changed = true;
        }
    }
    y += 54.0f;

    /* Wire-drag component tool selector */
    ui_draw_text(t, "Right-Drag / Shift-Drag Component:", x, y, 11.5f, t->text_secondary);
    y += 16.0f;
    static const char *const tool_lbl[4] = {"R", "C", "L", "Wire"};
    (void)ui_segmented_tabs((Rectangle){x, y, w, 23.0f}, tool_lbl, 4, &st->circ_tool_kind, t);
    y += 28.0f;

    float hw = (w - 6.0f) * 0.5f;
    if (ui_button((Rectangle){x, y, hw, 23.0f}, "+ Add Node", false, t)) {
        int32_t nn = ctrl_circuit_add_node(&st->circuit, NULL, 260.0f, 175.0f);
        if (nn >= 0) { st->circ_sel_node = nn; st->circ_sel_comp = -1; }
    }
    if (ui_button((Rectangle){x + hw + 6.0f, y, hw, 23.0f}, "+ Ideal Op-Amp", false, t)) {
        int32_t no = ctrl_circuit_add_node(&st->circuit, NULL, 510.0f, 140.0f);
        int32_t vminus = (st->circ_sel_node > 0) ? st->circ_sel_node : st->circuit.in_node;
        int32_t vout = (no > 0) ? no : st->circuit.out_node;
        int32_t oc = ctrl_circuit_add_comp(&st->circuit, CIRC_OPAMP, 0, vminus, vout, "1");
        if (oc >= 0) {
            st->circ_sel_comp = oc;
            st->circ_sel_node = -1;
            changed = true;
        }
    }
    y += 29.0f;
    DrawLine((int)x, (int)y, (int)(x + w), (int)y, t->border);
    y += 6.0f;

    /* Selected Component or Node Inspector */
    if (st->circ_sel_comp >= 0 && st->circ_sel_comp < (int32_t)st->circuit.comp_count) {
        RataCircuitComp *c = &st->circuit.comps[st->circ_sel_comp];
        char hdr[80];
        snprintf(hdr, sizeof(hdr), "%s (%s): %s <-> %s",
                 c->name, ctrl_circuit_comp_kind_str(c->kind),
                 st->circuit.nodes[c->node_a].label, st->circuit.nodes[c->node_b].label);
        ui_ratacalc_draw_elided(t, hdr, x, y, w, 12.0f, t->accent);
        y += 19.0f;

        if (c->kind == CIRC_RES || c->kind == CIRC_CAP || c->kind == CIRC_IND) {
            const char *ulbl = (c->kind == CIRC_RES)
                                   ? "Resistance R (e.g. 10k, 470, 1M)"
                                   : ((c->kind == CIRC_CAP) ? "Capacitance C (e.g. 100n, 10u)"
                                                            : "Inductance L (e.g. 10m, 0.5)");
            if (ui_text_field((Rectangle){x, y, w, 40.0f}, ulbl,
                              c->value_str, (int)sizeof(c->value_str), 3201, ctx->focus, t)) {
                double nv = 0.0;
                if (ctrl_parse_si_value(c->value_str, &nv) == RATA_OK && nv > 0.0) {
                    c->value = nv;
                    changed = true;
                }
            }
            y += 45.0f;

            /* Quick x0.5 / x2 / x0.1 / x10 value scalers */
            static const char *const mul_lbl[4] = {"x0.1", "x0.5", "x2", "x10"};
            static const double mul_val[4] = {0.1, 0.5, 2.0, 10.0};
            float mw = (w - 9.0f) / 4.0f;
            for (int m = 0; m < 4; ++m) {
                if (ui_button((Rectangle){x + (float)m * (mw + 3.0f), y, mw, 22.0f}, mul_lbl[m], false, t)) {
                    c->value *= mul_val[m];
                    calc_format_si(c->value, "", c->value_str, sizeof(c->value_str));
                    size_t r = 0u, wr = 0u;
                    while (c->value_str[r] != '\0') {
                        if (c->value_str[r] != ' ') { c->value_str[wr++] = c->value_str[r]; }
                        r++;
                    }
                    c->value_str[wr] = '\0';
                    changed = true;
                }
            }
            y += 28.0f;
        } else if (c->kind == CIRC_DCMOTOR) {
            if (ui_text_field((Rectangle){x, y, hw, 38.0f}, "Ra (Ohm)",
                              c->value_str, (int)sizeof(c->value_str), 3202, ctx->focus, t)) {
                double nv = 0.0;
                if (ctrl_parse_si_value(c->value_str, &nv) == RATA_OK && nv > 0.0) { c->value = nv; changed = true; }
            }
            if (ui_text_field((Rectangle){x + hw + 6.0f, y, hw, 38.0f}, "La (H)",
                              st->circ_motor_la_str, (int)sizeof(st->circ_motor_la_str), 3203, ctx->focus, t)) {
                double nv = 0.0;
                if (ctrl_parse_si_value(st->circ_motor_la_str, &nv) == RATA_OK && nv >= 0.0) { c->la_h = nv; changed = true; }
            }
            y += 42.0f;
            if (ui_text_field((Rectangle){x, y, hw, 38.0f}, "Kt = Ke",
                              st->circ_motor_kt_str, (int)sizeof(st->circ_motor_kt_str), 3204, ctx->focus, t)) {
                double nv = 0.0;
                if (ctrl_parse_si_value(st->circ_motor_kt_str, &nv) == RATA_OK && nv > 0.0) { c->kt_nm_a = nv; changed = true; }
            }
            if (ui_text_field((Rectangle){x + hw + 6.0f, y, hw, 38.0f}, "Inertia J",
                              st->circ_motor_j_str, (int)sizeof(st->circ_motor_j_str), 3205, ctx->focus, t)) {
                double nv = 0.0;
                if (ctrl_parse_si_value(st->circ_motor_j_str, &nv) == RATA_OK && nv > 0.0) { c->j_kgm2 = nv; changed = true; }
            }
            y += 42.0f;
            int out_m = c->motor_pos_out ? 1 : 0;
            static const char *const m_outs[2] = {"Speed Omega(s)", "Angle Theta(s)"};
            if (ui_segmented_tabs((Rectangle){x, y, w, 22.0f}, m_outs, 2, &out_m, t)) {
                c->motor_pos_out = (out_m == 1);
                changed = true;
            }
            y += 26.0f;
        }

        if (ui_button((Rectangle){x, y, w, 23.0f}, "Delete Component", false, t)) {
            ctrl_circuit_remove_comp(&st->circuit, (size_t)st->circ_sel_comp);
            st->circ_sel_comp = -1;
            changed = true;
        }
        y += 28.0f;
    } else if (st->circ_sel_node >= 0 && st->circuit.nodes[st->circ_sel_node].used) {
        RataCircuitNode *nd = &st->circuit.nodes[st->circ_sel_node];
        if (st->circ_sel_node > 0) {
            changed |= ui_text_field((Rectangle){x, y, w, 40.0f}, "Selected Node Label",
                                     nd->label, (int)sizeof(nd->label), 3206, ctx->focus, t);
            y += 44.0f;
            if (ui_button((Rectangle){x, y, hw, 24.0f}, "Set as Vin", st->circuit.in_node == st->circ_sel_node, t)) {
                st->circuit.in_node = st->circ_sel_node;
                changed = true;
            }
            if (ui_button((Rectangle){x + hw + 6.0f, y, hw, 24.0f}, "Set as Vout", st->circuit.out_node == st->circ_sel_node, t)) {
                st->circuit.out_node = st->circ_sel_node;
                changed = true;
            }
            y += 29.0f;
            if (ui_button((Rectangle){x, y, w, 23.0f}, "Delete Node", false, t)) {
                ctrl_circuit_remove_node(&st->circuit, st->circ_sel_node);
                st->circ_sel_node = -1;
                changed = true;
            }
            y += 28.0f;
        } else {
            ui_draw_text(t, "Reference Ground Node (V = 0 V).", x, y, 12.0f, t->text_secondary);
            y += 22.0f;
        }
    }

    /* Bridge buttons: link circuit into G & H block diagram OR analyze standalone circuit */
    if (y + 56.0f < left.y + left.height) {
        DrawLine((int)x, (int)y, (int)(x + w), (int)y, t->border);
        y += 6.0f;
        if (ui_button((Rectangle){x, y, w, 25.0f}, "Assign Circuit to Block in G & H Diagram", false, t)) {
            int32_t target = st->diag_sel_node;
            if (target < 0 || target >= (int32_t)st->diagram.node_count ||
                st->diagram.nodes[target].kind != CTRL_NODE_BLOCK) {
                for (size_t i = 0u; i < st->diagram.node_count; ++i) {
                    if (st->diagram.nodes[i].kind == CTRL_NODE_BLOCK) {
                        target = (int32_t)i;
                        break;
                    }
                }
            }
            if (target >= 0) {
                st->diagram.nodes[target].def_kind = CTRL_BLK_CIRCUIT;
                st->diag_sel_node = target;
                st->model_source = RL_SRC_DIAGRAM;
                st->active_tab = RL_TAB_DIAGRAM;
                changed = true;
            }
        }
        y += 29.0f;
        bool is_ckt_loop = (st->model_source == RL_SRC_CIRCUIT);
        if (ui_button((Rectangle){x, y, w, 24.0f},
                      "Analyze Circuit Standalone (Unity Feedback)", is_ckt_loop, t)) {
            st->model_source = RL_SRC_CIRCUIT;
            changed = true;
        }
    }

    if (changed) {
        ui_plot_view_reset(&st->view_circ_pz);
        ui_rataloop_reset_views(st);
    }

    /* Right side: top schematic canvas + bottom MNA derivation sheet & circuit PZ plot */
    float top_h = right.height * 0.54f;
    if (top_h < 230.0f) { top_h = 230.0f; }
    draw_circuit_canvas(st, (Rectangle){right.x, right.y, right.width, top_h}, ctx);

    float bot_y = right.y + top_h + 8.0f;
    float bot_h = right.height - top_h - 8.0f;
    float sh_w = right.width * 0.57f;
    Rectangle sh_box = {right.x, bot_y, sh_w, bot_h};
    Rectangle pz_box = {right.x + sh_w + 8.0f, bot_y, right.width - sh_w - 8.0f, bot_h};

    if (sys->circ_valid) {
        ui_ratacalc_draw_sheet(sh_box, &sys->circ_sheet, t, ctx->frame_arena);
        ui_rataloop_draw_compact_pz(pz_box, &sys->circ_tf, "s-Plane",
                                    &st->view_circ_pz, t, ctx->frame_arena);
    } else {
        ui_draw_panel(sh_box, t);
        ui_draw_banner((Rectangle){sh_box.x + 12.0f, sh_box.y + 16.0f, sh_box.width - 24.0f, 34.0f},
                       sys->circ_err, BANNER_ERROR, t);
    }
}
