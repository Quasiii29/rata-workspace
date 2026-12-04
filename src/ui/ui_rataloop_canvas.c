#include "ui/ui_rataloop_canvas.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui/ui_ratacalc.h"
#include "ui/ui_widgets.h"

/* ---- Shared 2D Geometry Helpers ---- */

Vector2 ui_rataloop_w2s(Vector2 w, Rectangle box, Vector2 pan, float zoom) {
    return (Vector2){
        box.x + pan.x + w.x * zoom,
        box.y + pan.y + w.y * zoom
    };
}

Vector2 ui_rataloop_s2w(Vector2 s, Rectangle box, Vector2 pan, float zoom) {
    float z = (zoom > 0.1f) ? zoom : 1.0f;
    return (Vector2){
        (s.x - box.x - pan.x) / z,
        (s.y - box.y - pan.y) / z
    };
}

void ui_rataloop_draw_dot_grid(Rectangle area, Vector2 pan, float zoom, const RataTheme *t) {
    float step = 26.0f * zoom;
    if (step < 14.0f) { step *= 2.0f; }
    float ox = fmodf(pan.x, step);
    if (ox < 0.0f) { ox += step; }
    float oy = fmodf(pan.y, step);
    if (oy < 0.0f) { oy += step; }

    for (float y = area.y + oy; y < area.y + area.height; y += step) {
        for (float x = area.x + ox; x < area.x + area.width; x += step) {
            DrawPixel((int)x, (int)y, t->grid_minor);
        }
    }
}

static Vector2 w2s(Vector2 w, Rectangle box, Vector2 pan, float zoom) {
    return ui_rataloop_w2s(w, box, pan, zoom);
}

static Vector2 s2w(Vector2 s, Rectangle box, Vector2 pan, float zoom) {
    return ui_rataloop_s2w(s, box, pan, zoom);
}

static void draw_dot_grid(Rectangle area, Vector2 pan, float zoom, const RataTheme *t) {
    ui_rataloop_draw_dot_grid(area, pan, zoom, t);
}

static void draw_arrow_tip(Vector2 tip, Vector2 dir, float len, Color col) {
    float d = sqrtf(dir.x * dir.x + dir.y * dir.y);
    if (d < 1.0e-4f) {
        dir = (Vector2){1.0f, 0.0f};
    } else {
        dir.x /= d;
        dir.y /= d;
    }
    Vector2 n = {-dir.y, dir.x};
    Vector2 b1 = {tip.x - dir.x * len + n.x * (len * 0.48f),
                  tip.y - dir.y * len + n.y * (len * 0.48f)};
    Vector2 b2 = {tip.x - dir.x * len - n.x * (len * 0.48f),
                  tip.y - dir.y * len - n.y * (len * 0.48f)};
    /* Ensure counter-clockwise winding for DrawTriangle */
    DrawTriangle(tip, b2, b1, col);
    DrawTriangle(tip, b1, b2, col);
}

static Vector2 clip_node_boundary(const RataDiagramNode *nd, Vector2 center, Vector2 toward, float zoom) {
    float dx = toward.x - center.x;
    float dy = toward.y - center.y;
    float dist = sqrtf(dx * dx + dy * dy);
    if (dist < 1.0e-3f) {
        return center;
    }
    float ux = dx / dist;
    float uy = dy / dist;

    if (nd->kind == CTRL_NODE_BLOCK) {
        float hw = 52.0f * zoom;
        float hh = 23.0f * zoom;
        float tx = (fabsf(ux) > 1.0e-4f) ? (hw / fabsf(ux)) : 1.0e9f;
        float ty = (fabsf(uy) > 1.0e-4f) ? (hh / fabsf(uy)) : 1.0e9f;
        float tmin = (tx < ty) ? tx : ty;
        return (Vector2){center.x + ux * tmin, center.y + uy * tmin};
    }
    float r = 19.0f * zoom;
    if (nd->kind == CTRL_NODE_PICKOFF) {
        r = 6.5f * zoom;
    }
    return (Vector2){center.x + ux * r, center.y + uy * r};
}

Vector2 ui_rataloop_bezier_q(Vector2 p0, Vector2 c, Vector2 p1, float u) {
    float v = 1.0f - u;
    return (Vector2){
        v * v * p0.x + 2.0f * v * u * c.x + u * u * p1.x,
        v * v * p0.y + 2.0f * v * u * c.y + u * u * p1.y
    };
}

static Vector2 bezier_q(Vector2 p0, Vector2 c, Vector2 p1, float u) {
    return ui_rataloop_bezier_q(p0, c, p1, u);
}

static void edge_control_pt(Vector2 a, Vector2 b, float arc_offset, float zoom, Vector2 *ctrl_out, Vector2 *mid_out) {
    Vector2 mid = {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
    /* Offset strictly along screen Y when mostly horizontal so feedback loops bow cleanly below/above */
    float dx = b.x - a.x;
    float dy = b.y - a.y;
    float len = sqrtf(dx * dx + dy * dy);
    Vector2 n = {0.0f, 1.0f};
    if (len > 1.0f && fabsf(dy) > fabsf(dx) * 1.2f) {
        n = (Vector2){-dy / len, dx / len};
    }
    /* Quadratic Bezier midpoint at u = 0.5 is 0.5*mid + 0.5*ctrl => ctrl = mid + 2*offset */
    float off = arc_offset * zoom;
    Vector2 ctrl = {mid.x + n.x * 2.0f * off, mid.y + n.y * 2.0f * off};
    *ctrl_out = ctrl;
    *mid_out = bezier_q(a, ctrl, b, 0.5f);
}

static int32_t hit_diagram_node(const RataCtrlDiagram *diag, Rectangle area, Vector2 pan, float zoom, Vector2 m) {
    for (size_t i = diag->node_count; i > 0u; --i) {
        size_t idx = i - 1u;
        const RataDiagramNode *nd = &diag->nodes[idx];
        Vector2 c = w2s((Vector2){nd->x, nd->y}, area, pan, zoom);
        if (nd->kind == CTRL_NODE_BLOCK) {
            Rectangle r = {c.x - 52.0f * zoom, c.y - 23.0f * zoom, 104.0f * zoom, 46.0f * zoom};
            if (CheckCollisionPointRec(m, r)) {
                return (int32_t)idx;
            }
        } else {
            float rad = (nd->kind == CTRL_NODE_PICKOFF) ? (11.0f * zoom) : (20.0f * zoom);
            if (CheckCollisionPointCircle(m, c, rad)) {
                return (int32_t)idx;
            }
        }
    }
    return -1;
}

static int32_t hit_diagram_edge(const RataCtrlDiagram *diag,
                                Rectangle area,
                                Vector2 pan,
                                float zoom,
                                Vector2 m,
                                bool *hit_handle_out) {
    if (hit_handle_out != NULL) {
        *hit_handle_out = false;
    }
    for (size_t e = 0u; e < diag->edge_count; ++e) {
        const RataDiagramEdge *ed = &diag->edges[e];
        Vector2 ca = w2s((Vector2){diag->nodes[ed->from_idx].x, diag->nodes[ed->from_idx].y}, area, pan, zoom);
        Vector2 cb = w2s((Vector2){diag->nodes[ed->to_idx].x, diag->nodes[ed->to_idx].y}, area, pan, zoom);
        Vector2 ctrl, mid;
        edge_control_pt(ca, cb, ed->arc_offset, zoom, &ctrl, &mid);
        if (CheckCollisionPointCircle(m, mid, 9.0f)) {
            if (hit_handle_out != NULL) { *hit_handle_out = true; }
            return (int32_t)e;
        }
        Vector2 p0 = clip_node_boundary(&diag->nodes[ed->from_idx], ca, ctrl, zoom);
        Vector2 p1 = clip_node_boundary(&diag->nodes[ed->to_idx], cb, ctrl, zoom);
        for (int s = 1; s < 20; ++s) {
            Vector2 pt = bezier_q(p0, ctrl, p1, (float)s / 20.0f);
            if (CheckCollisionPointCircle(m, pt, 7.0f)) {
                return (int32_t)e;
            }
        }
    }
    return -1;
}

static void fit_diagram_view(RataLoopState *st, Rectangle area) {
    if (st->diagram.node_count == 0u) {
        st->diag_pan = (Vector2){20.0f, 20.0f};
        st->diag_zoom = 1.0f;
        return;
    }
    float xmin = 1.0e9f, xmax = -1.0e9f, ymin = 1.0e9f, ymax = -1.0e9f;
    for (size_t i = 0u; i < st->diagram.node_count; ++i) {
        float nx = st->diagram.nodes[i].x;
        float ny = st->diagram.nodes[i].y;
        if (nx - 60.0f < xmin) { xmin = nx - 60.0f; }
        if (nx + 60.0f > xmax) { xmax = nx + 60.0f; }
        if (ny - 38.0f < ymin) { ymin = ny - 38.0f; }
        if (ny + 52.0f > ymax) { ymax = ny + 52.0f; }
    }
    for (size_t e = 0u; e < st->diagram.edge_count; ++e) {
        float my = 0.5f * (st->diagram.nodes[st->diagram.edges[e].from_idx].y +
                           st->diagram.nodes[st->diagram.edges[e].to_idx].y) +
                   st->diagram.edges[e].arc_offset;
        if (my - 20.0f < ymin) { ymin = my - 20.0f; }
        if (my + 20.0f > ymax) { ymax = my + 20.0f; }
    }
    float span_x = (xmax - xmin > 80.0f) ? (xmax - xmin) : 400.0f;
    float span_y = (ymax - ymin > 60.0f) ? (ymax - ymin) : 220.0f;
    float zx = (area.width - 36.0f) / span_x;
    float zy = (area.height - 30.0f) / span_y;
    float z = (zx < zy) ? zx : zy;
    if (z > 1.25f) { z = 1.25f; }
    if (z < 0.55f) { z = 0.55f; }
    st->diag_zoom = z;
    st->diag_pan.x = (area.width - span_x * z) * 0.5f - xmin * z;
    st->diag_pan.y = (area.height - span_y * z) * 0.5f - ymin * z;
}

void ui_rataloop_draw_compact_pz(Rectangle box,
                                 const RataCtrlTf *tf,
                                 const char *title,
                                 PlotView *view,
                                 const RataTheme *t,
                                 RataArena *scratch) {
    RataCtrlPoleZero pz;
    PlotMarker mk[2u * RATA_CTRL_MAX_ORDER + 2u];
    size_t mc = 0u;
    mk[mc++] = (PlotMarker){PLOT_MARKER_VLINE, 0.0, 0.0, "jw", t->warning};
    if (ctrl_poles_zeros(tf, &pz, scratch) == RATA_OK) {
        for (size_t i = 0u; i < pz.num_poles && mc + 1u < 2u * RATA_CTRL_MAX_ORDER + 2u; ++i) {
            mk[mc++] = (PlotMarker){
                PLOT_MARKER_POLE, pz.poles[i].re, pz.poles[i].im,
                (i == 0u) ? "Pole" : NULL, t->traces[1]
            };
        }
        for (size_t i = 0u; i < pz.num_zeros && mc + 1u < 2u * RATA_CTRL_MAX_ORDER + 2u; ++i) {
            mk[mc++] = (PlotMarker){
                PLOT_MARKER_ZERO, pz.zeros[i].re, pz.zeros[i].im,
                (i == 0u) ? "Zero" : NULL, t->traces[0]
            };
        }
    }
    double fx[2] = {-2.0, 0.5};
    double fy[2] = {-1.5, 1.5};
    PlotTrace ftr = {fx, fy, 2u, NULL, BLANK, PLOT_SCATTER, 1.0f};
    PlotConfig cfg = {title, "Real sigma (1/s)", "Im w", true, true, true, false};
    ui_plot_draw(box, &cfg, view, &ftr, 1u, mk, mc, t);
}

/* ---- Tab 0: Digital-FSM-Style G & H Block-Diagram Canvas ---- */

static void draw_diagram_canvas(RataLoopState *st,
                                const RataLoopResolved *sys,
                                Rectangle panel,
                                RataWorkspaceCtx *ctx) {
    const RataTheme *t = ctx->theme;
    ui_draw_panel(panel, t);
    ui_draw_section_title((Rectangle){panel.x, panel.y, panel.width, 28.0f},
                          "G & H Block Diagram",
                          t);

    /* Quick toolbar buttons on header right */
    float bx = panel.x + panel.width - 196.0f;
    float by = panel.y + 3.0f;
    if (ui_button((Rectangle){bx, by, 62.0f, 22.0f}, "+Block", false, t)) {
        int32_t idx = ctrl_diagram_add_node(&st->diagram, CTRL_NODE_BLOCK, NULL, 300.0f, 165.0f);
        if (idx >= 0) { st->diag_sel_node = idx; st->diag_sel_edge = -1; ui_rataloop_reset_views(st); }
    }
    if (ui_button((Rectangle){bx + 66.0f, by, 58.0f, 22.0f}, "+Sum", false, t)) {
        int32_t idx = ctrl_diagram_add_node(&st->diagram, CTRL_NODE_SUM, NULL, 240.0f, 165.0f);
        if (idx >= 0) { st->diag_sel_node = idx; st->diag_sel_edge = -1; ui_rataloop_reset_views(st); }
    }
    Rectangle area = {panel.x + 2.0f, panel.y + 29.0f, panel.width - 4.0f, panel.height - 31.0f};
    if (ui_button((Rectangle){bx + 128.0f, by, 62.0f, 22.0f}, "Fit", false, t)) {
        fit_diagram_view(st, area);
    }

    if (st->diag_zoom <= 0.05f) {
        fit_diagram_view(st, area);
    }

    Vector2 mouse = GetMousePosition();
    bool inside = CheckCollisionPointRec(mouse, area);

    /* Handle right-click context popup first if open */
    if (st->diag_ctx_open) {
        Rectangle pop = {st->diag_ctx_screen.x, st->diag_ctx_screen.y, 152.0f, 92.0f};
        if (pop.x + pop.width > area.x + area.width) { pop.x = area.x + area.width - pop.width - 4.0f; }
        if (pop.y + pop.height > area.y + area.height) { pop.y = area.y + area.height - pop.height - 4.0f; }
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !CheckCollisionPointRec(mouse, pop)) {
            st->diag_ctx_open = false;
        }
    } else if (inside) {
        /* Mouse wheel zoom around cursor */
        float wheel = GetMouseWheelMove();
        if (fabsf(wheel) > 0.01f) {
            Vector2 w_before = s2w(mouse, area, st->diag_pan, st->diag_zoom);
            st->diag_zoom *= (wheel > 0.0f) ? 1.12f : 0.89f;
            if (st->diag_zoom < 0.45f) { st->diag_zoom = 0.45f; }
            if (st->diag_zoom > 2.20f) { st->diag_zoom = 2.20f; }
            st->diag_pan.x = mouse.x - area.x - w_before.x * st->diag_zoom;
            st->diag_pan.y = mouse.y - area.y - w_before.y * st->diag_zoom;
        }

        bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !shift) {
            int32_t hn = hit_diagram_node(&st->diagram, area, st->diag_pan, st->diag_zoom, mouse);
            bool hit_handle = false;
            int32_t he = (hn < 0) ? hit_diagram_edge(&st->diagram, area, st->diag_pan, st->diag_zoom, mouse, &hit_handle) : -1;
            if (hn >= 0) {
                st->diag_sel_node = hn;
                st->diag_sel_edge = -1;
                st->diag_drag_node = hn;
                Vector2 nc = w2s((Vector2){st->diagram.nodes[hn].x, st->diagram.nodes[hn].y},
                                 area, st->diag_pan, st->diag_zoom);
                st->diag_drag_offset = (Vector2){mouse.x - nc.x, mouse.y - nc.y};
            } else if (he >= 0) {
                st->diag_sel_edge = he;
                st->diag_sel_node = -1;
                if (hit_handle) {
                    st->diag_drag_edge = he;
                }
            } else {
                st->diag_panning = true;
                st->diag_pan_mouse0 = mouse;
                st->diag_pan_start = st->diag_pan;
            }
        } else if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) ||
                   (shift && IsMouseButtonPressed(MOUSE_BUTTON_LEFT))) {
            int32_t hn = hit_diagram_node(&st->diagram, area, st->diag_pan, st->diag_zoom, mouse);
            if (hn >= 0) {
                st->diag_wire_from = hn;
                st->diag_wire_mouse = mouse;
                st->diag_sel_node = hn;
                st->diag_sel_edge = -1;
            } else {
                int32_t he = hit_diagram_edge(&st->diagram, area, st->diag_pan, st->diag_zoom, mouse, NULL);
                if (he >= 0) {
                    /* Right-click wire toggles +/- sign immediately! */
                    st->diagram.edges[he].sign = -st->diagram.edges[he].sign;
                    st->diag_sel_edge = he;
                    st->diag_sel_node = -1;
                    ui_rataloop_reset_views(st);
                } else {
                    st->diag_ctx_open = true;
                    st->diag_ctx_screen = mouse;
                    st->diag_ctx_world = s2w(mouse, area, st->diag_pan, st->diag_zoom);
                }
            }
        }
    }

    /* Drag updates */
    if (st->diag_drag_node >= 0) {
        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) &&
            st->diag_drag_node < (int32_t)st->diagram.node_count) {
            Vector2 sc = {mouse.x - st->diag_drag_offset.x, mouse.y - st->diag_drag_offset.y};
            Vector2 wc = s2w(sc, area, st->diag_pan, st->diag_zoom);
            st->diagram.nodes[st->diag_drag_node].x = roundf(wc.x / 5.0f) * 5.0f;
            st->diagram.nodes[st->diag_drag_node].y = roundf(wc.y / 5.0f) * 5.0f;
        } else {
            st->diag_drag_node = -1;
        }
    }
    if (st->diag_drag_edge >= 0) {
        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) &&
            st->diag_drag_edge < (int32_t)st->diagram.edge_count) {
            RataDiagramEdge *ed = &st->diagram.edges[st->diag_drag_edge];
            float my = 0.5f * (st->diagram.nodes[ed->from_idx].y + st->diagram.nodes[ed->to_idx].y);
            Vector2 wm = s2w(mouse, area, st->diag_pan, st->diag_zoom);
            ed->arc_offset = wm.y - my;
            if (fabsf(ed->arc_offset) < 8.0f) { ed->arc_offset = 0.0f; }
        } else {
            st->diag_drag_edge = -1;
        }
    }
    if (st->diag_panning) {
        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            st->diag_pan.x = st->diag_pan_start.x + (mouse.x - st->diag_pan_mouse0.x);
            st->diag_pan.y = st->diag_pan_start.y + (mouse.y - st->diag_pan_mouse0.y);
        } else {
            st->diag_panning = false;
        }
    }
    if (st->diag_wire_from >= 0) {
        st->diag_wire_mouse = mouse;
        bool released = IsMouseButtonReleased(MOUSE_BUTTON_RIGHT) ||
                        IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
        if (released) {
            int32_t dst = hit_diagram_node(&st->diagram, area, st->diag_pan, st->diag_zoom, mouse);
            if (dst >= 0 && dst != st->diag_wire_from) {
                /* Auto negative feedback + downward arc when wiring right-to-left into a Sum! */
                bool is_fb = (st->diagram.nodes[dst].x < st->diagram.nodes[st->diag_wire_from].x - 20.0f);
                int32_t sgn = (is_fb && st->diagram.nodes[dst].kind == CTRL_NODE_SUM) ? -1 : +1;
                float arc = (is_fb && fabsf(st->diagram.nodes[dst].y - st->diagram.nodes[st->diag_wire_from].y) < 35.0f)
                                ? 75.0f
                                : 0.0f;
                int32_t ne = ctrl_diagram_add_edge(&st->diagram, st->diag_wire_from, dst, sgn, arc);
                if (ne >= 0) {
                    st->diag_sel_edge = ne;
                    st->diag_sel_node = -1;
                    ui_rataloop_reset_views(st);
                }
            }
            st->diag_wire_from = -1;
        }
    }

    /* Delete shortcut when no text box is focused */
    if (ctx->focus != NULL && ctx->focus->active_id == 0 &&
        (IsKeyPressed(KEY_DELETE) || IsKeyPressed(KEY_BACKSPACE))) {
        if (st->diag_sel_edge >= 0 && st->diag_sel_edge < (int32_t)st->diagram.edge_count) {
            ctrl_diagram_remove_edge(&st->diagram, (size_t)st->diag_sel_edge);
            st->diag_sel_edge = -1;
            ui_rataloop_reset_views(st);
        } else if (st->diag_sel_node >= 0 && st->diag_sel_node < (int32_t)st->diagram.node_count) {
            ctrl_diagram_remove_node(&st->diagram, (size_t)st->diag_sel_node);
            st->diag_sel_node = -1;
            ui_rataloop_reset_views(st);
        }
    }

    /* Render Canvas */
    DrawRectangleRec(area, t->bg_plot);
    ui_begin_scissor(t, area.x, area.y, area.width, area.height);
    draw_dot_grid(area, st->diag_pan, st->diag_zoom, t);

    float z = st->diag_zoom;

    /* 1. Draw Directed Wires / Transitions */
    for (size_t e = 0u; e < st->diagram.edge_count; ++e) {
        const RataDiagramEdge *ed = &st->diagram.edges[e];
        Vector2 ca = w2s((Vector2){st->diagram.nodes[ed->from_idx].x, st->diagram.nodes[ed->from_idx].y},
                         area, st->diag_pan, z);
        Vector2 cb = w2s((Vector2){st->diagram.nodes[ed->to_idx].x, st->diagram.nodes[ed->to_idx].y},
                         area, st->diag_pan, z);
        Vector2 ctrl, mid;
        edge_control_pt(ca, cb, ed->arc_offset, z, &ctrl, &mid);
        Vector2 p0 = clip_node_boundary(&st->diagram.nodes[ed->from_idx], ca,
                                        (fabsf(ed->arc_offset) > 1.0f) ? ctrl : cb, z);
        Vector2 p1 = clip_node_boundary(&st->diagram.nodes[ed->to_idx], cb,
                                        (fabsf(ed->arc_offset) > 1.0f) ? ctrl : ca, z);

        bool sel = ((int32_t)e == st->diag_sel_edge);
        Color wc = sel ? t->accent : ((ed->sign < 0) ? t->traces[1] : t->text_primary);
        float thick = sel ? 2.4f : 1.8f;

        Vector2 prev = p0;
        for (int s = 1; s <= 24; ++s) {
            Vector2 cur = bezier_q(p0, ctrl, p1, (float)s / 24.0f);
            DrawLineEx(prev, cur, thick, wc);
            prev = cur;
        }
        Vector2 near_tip = bezier_q(p0, ctrl, p1, 0.90f);
        draw_arrow_tip(p1, (Vector2){p1.x - near_tip.x, p1.y - near_tip.y}, 9.5f * z + 2.0f, wc);

        /* Draw +/- sign right beside summing junction entry */
        if (st->diagram.nodes[ed->to_idx].kind == CTRL_NODE_SUM || ed->sign < 0) {
            Vector2 s_pos = bezier_q(p0, ctrl, p1, 0.80f);
            const char *s_txt = (ed->sign < 0) ? "-" : "+";
            Color sc = (ed->sign < 0) ? t->warning : t->success;
            DrawCircleV((Vector2){s_pos.x, s_pos.y - 9.0f}, 7.0f, t->bg_plot);
            ui_draw_text(t, s_txt, s_pos.x - 3.5f, s_pos.y - 16.0f, 13.5f, sc);
        }

        /* Curve handle diamond on selected edge */
        if (sel) {
            Vector2 h_mid = bezier_q(p0, ctrl, p1, 0.5f);
            DrawCircleV(h_mid, 4.5f, t->accent);
            DrawCircleLines((int)h_mid.x, (int)h_mid.y, 6.5f, t->text_primary);
        }
    }

    /* Live wire-creation preview */
    if (st->diag_wire_from >= 0 && st->diag_wire_from < (int32_t)st->diagram.node_count) {
        Vector2 ca = w2s((Vector2){st->diagram.nodes[st->diag_wire_from].x,
                                   st->diagram.nodes[st->diag_wire_from].y},
                         area, st->diag_pan, z);
        DrawLineEx(ca, st->diag_wire_mouse, 1.8f, t->accent);
        draw_arrow_tip(st->diag_wire_mouse,
                       (Vector2){st->diag_wire_mouse.x - ca.x, st->diag_wire_mouse.y - ca.y},
                       10.0f, t->accent);
    }

    /* 2. Draw Nodes */
    RataCtrlTf blk_tf;
    for (size_t i = 0u; i < st->diagram.node_count; ++i) {
        const RataDiagramNode *nd = &st->diagram.nodes[i];
        Vector2 c = w2s((Vector2){nd->x, nd->y}, area, st->diag_pan, z);
        bool sel = ((int32_t)i == st->diag_sel_node);
        Color bd = sel ? t->accent : t->border_strong;

        if (nd->kind == CTRL_NODE_BLOCK) {
            Rectangle r = {c.x - 52.0f * z, c.y - 23.0f * z, 104.0f * z, 46.0f * z};
            DrawRectangleRec(r, sel ? t->bg_button_active : t->bg_panel);
            DrawRectangleLinesEx(r, sel ? 2.0f : 1.3f,
                                 (nd->def_kind == CTRL_BLK_CIRCUIT) ? t->traces[2] : bd);

            char hdr[40];
            if (nd->def_kind == CTRL_BLK_CIRCUIT) {
                snprintf(hdr, sizeof(hdr), "%s(s) [CKT]", nd->name);
            } else if (nd->def_kind == CTRL_BLK_PID) {
                snprintf(hdr, sizeof(hdr), "%s(s) [PID]", nd->name);
            } else {
                snprintf(hdr, sizeof(hdr), "%s(s)", nd->name);
            }
            ui_ratacalc_draw_elided(t, hdr, r.x + 6.0f, r.y + 4.0f, r.width - 10.0f,
                                    12.0f * z, (nd->def_kind == CTRL_BLK_CIRCUIT) ? t->traces[2] : t->accent);

            const RataCtrlTf *ckt_ptr = sys->circ_valid ? &sys->circ_tf : NULL;
            if (ctrl_diagram_eval_block(nd, ckt_ptr, &blk_tf, ctx->frame_arena) == RATA_OK) {
                char ns[40], ds[40], fstr[88];
                ctrl_format_poly_s(blk_tf.num, blk_tf.num_deg, ns, sizeof(ns));
                ctrl_format_poly_s(blk_tf.den, blk_tf.den_deg, ds, sizeof(ds));
                if (blk_tf.den_deg == 0u && fabs(blk_tf.den[0] - 1.0) <= 1.0e-9) {
                    snprintf(fstr, sizeof(fstr), "%s", ns);
                } else {
                    snprintf(fstr, sizeof(fstr), "(%s)/(%s)", ns, ds);
                }
                ui_ratacalc_draw_elided(t, fstr, r.x + 6.0f, r.y + 23.0f * z,
                                        r.width - 10.0f, 10.8f * z, t->text_primary);
            } else {
                ui_ratacalc_draw_elided(t, "invalid", r.x + 6.0f, r.y + 23.0f * z,
                                        r.width - 10.0f, 10.8f * z, t->danger);
            }
        } else if (nd->kind == CTRL_NODE_SUM) {
            float rad = 18.5f * z;
            DrawCircleV(c, rad, sel ? t->bg_button_active : t->bg_panel);
            DrawCircleLines((int)c.x, (int)c.y, rad, bd);
            float d = rad * 0.68f;
            DrawLineEx((Vector2){c.x - d, c.y - d}, (Vector2){c.x + d, c.y + d}, 1.2f, t->text_muted);
            DrawLineEx((Vector2){c.x - d, c.y + d}, (Vector2){c.x + d, c.y - d}, 1.2f, t->text_muted);
            ui_draw_text(t, nd->name, c.x - 8.0f, c.y - rad - 15.0f, 11.0f, t->text_secondary);
        } else if (nd->kind == CTRL_NODE_INPUT) {
            float rad = 18.5f * z;
            /* Digital-FSM initial state arrow from left */
            DrawLineEx((Vector2){c.x - rad - 22.0f * z, c.y}, (Vector2){c.x - rad, c.y}, 2.0f, t->accent);
            draw_arrow_tip((Vector2){c.x - rad, c.y}, (Vector2){1.0f, 0.0f}, 8.0f, t->accent);
            DrawCircleV(c, rad, t->bg_button_active);
            DrawCircleLines((int)c.x, (int)c.y, rad, t->accent);
            float fsz = 11.5f * z;
            float tw = (float)ui_measure_text(t, "R(s)", fsz);
            ui_draw_text(t, "R(s)", c.x - tw * 0.5f, c.y - fsz * 0.52f, fsz, t->text_primary);
        } else if (nd->kind == CTRL_NODE_OUTPUT) {
            float rad = 18.5f * z;
            DrawCircleV(c, rad, t->bg_button_active);
            DrawCircleLines((int)c.x, (int)c.y, rad, t->traces[2]);
            DrawCircleLines((int)c.x, (int)c.y, rad - 3.0f, t->traces[2]);
            float fsz = 11.5f * z;
            float tw = (float)ui_measure_text(t, "Y(s)", fsz);
            ui_draw_text(t, "Y(s)", c.x - tw * 0.5f, c.y - fsz * 0.52f, fsz, t->text_primary);
        } else {
            DrawCircleV(c, 5.5f * z, sel ? t->accent : t->text_primary);
            DrawCircleLines((int)c.x, (int)c.y, 9.0f * z, bd);
        }
    }

    ui_ratacalc_draw_elided(t,
                            "Drag: move  |  R-Drag / Shift-Drag: wire  |  R-Click: add / flip +/-  |  Del: remove",
                            area.x + 8.0f, area.y + area.height - 17.0f, area.width - 16.0f,
                            11.0f, t->text_muted);

    /* Right-click floating creation menu */
    if (st->diag_ctx_open) {
        Rectangle pop = {st->diag_ctx_screen.x, st->diag_ctx_screen.y, 152.0f, 88.0f};
        if (pop.x + pop.width > area.x + area.width) { pop.x = area.x + area.width - pop.width - 4.0f; }
        if (pop.y + pop.height > area.y + area.height) { pop.y = area.y + area.height - pop.height - 4.0f; }
        DrawRectangleRec(pop, t->bg_sidebar);
        DrawRectangleLinesEx(pop, 1.2f, t->accent);
        if (ui_button((Rectangle){pop.x + 6.0f, pop.y + 6.0f, 140.0f, 24.0f}, "+ Block [G / H]", false, t)) {
            int32_t idx = ctrl_diagram_add_node(&st->diagram, CTRL_NODE_BLOCK, NULL,
                                                st->diag_ctx_world.x, st->diag_ctx_world.y);
            if (idx >= 0) { st->diag_sel_node = idx; st->diag_sel_edge = -1; ui_rataloop_reset_views(st); }
            st->diag_ctx_open = false;
        }
        if (ui_button((Rectangle){pop.x + 6.0f, pop.y + 32.0f, 140.0f, 24.0f}, "+ Sum (Sigma)", false, t)) {
            int32_t idx = ctrl_diagram_add_node(&st->diagram, CTRL_NODE_SUM, NULL,
                                                st->diag_ctx_world.x, st->diag_ctx_world.y);
            if (idx >= 0) { st->diag_sel_node = idx; st->diag_sel_edge = -1; ui_rataloop_reset_views(st); }
            st->diag_ctx_open = false;
        }
        if (ui_button((Rectangle){pop.x + 6.0f, pop.y + 58.0f, 140.0f, 24.0f}, "+ Pickoff Dot", false, t)) {
            int32_t idx = ctrl_diagram_add_node(&st->diagram, CTRL_NODE_PICKOFF, NULL,
                                                st->diag_ctx_world.x, st->diag_ctx_world.y);
            if (idx >= 0) { st->diag_sel_node = idx; st->diag_sel_edge = -1; ui_rataloop_reset_views(st); }
            st->diag_ctx_open = false;
        }
    }

    EndScissorMode();
}

void ui_rataloop_draw_diagram_tab(RataLoopState *st,
                                  const RataLoopResolved *sys,
                                  Rectangle body,
                                  RataWorkspaceCtx *ctx) {
    const RataTheme *t = ctx->theme;
    float left_w = 342.0f;
    Rectangle left = {body.x, body.y, left_w, body.height};
    Rectangle right = {body.x + left_w + 8.0f, body.y, body.width - left_w - 8.0f, body.height};

    ui_draw_panel(left, t);
    ui_draw_section_title((Rectangle){left.x, left.y, left.width, 28.0f},
                          "System Source & Block Inspector", t);

    float x = left.x + 8.0f;
    float w = left.width - 16.0f;
    float y = left.y + 34.0f;

    static const char *const src_tabs[3] = {"G & H Canvas", "Circuit Loop", "Direct TF/SS"};
    if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, src_tabs, 3, &st->model_source, t)) {
        ui_rataloop_reset_views(st);
    }
    y += 30.0f;

    bool changed = false;

    if (st->model_source == RL_SRC_DIRECT) {
        static const char *const dk_lbl[4] = {"TF (s)", "ZPK", "State-Space", "2nd Specs"};
        changed |= ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, dk_lbl, 4, &st->direct_kind, t);
        y += 30.0f;

        if (st->direct_kind == RL_DIR_TF) {
            changed |= ui_text_field((Rectangle){x, y, w, 42.0f}, "Open-Loop L(s) Numerator",
                                     st->tf_num_str, (int)sizeof(st->tf_num_str), 3101, ctx->focus, t);
            y += 48.0f;
            changed |= ui_text_field((Rectangle){x, y, w, 42.0f}, "Open-Loop L(s) Denominator",
                                     st->tf_den_str, (int)sizeof(st->tf_den_str), 3102, ctx->focus, t);
            y += 48.0f;
        } else if (st->direct_kind == RL_DIR_ZPK) {
            changed |= ui_text_field((Rectangle){x, y, w, 42.0f}, "Zeros z_i (e.g. -3, -1+2j)",
                                     st->zpk_zeros_str, (int)sizeof(st->zpk_zeros_str), 3105, ctx->focus, t);
            y += 48.0f;
            changed |= ui_text_field((Rectangle){x, y, w, 42.0f}, "Poles p_k (e.g. 0, -1, -2)",
                                     st->zpk_poles_str, (int)sizeof(st->zpk_poles_str), 3106, ctx->focus, t);
            y += 48.0f;
            changed |= ui_slider_row((Rectangle){x, y, w, 34.0f}, "Gain K", "", &st->zpk_gain, 0.1, 50.0, t);
            y += 40.0f;
        } else if (st->direct_kind == RL_DIR_SS) {
            int dim_idx = st->ss_dim - 1;
            if (dim_idx < 0 || dim_idx > 2) { dim_idx = 1; }
            static const char *const dims[3] = {"n = 1", "n = 2", "n = 3"};
            if (ui_segmented_tabs((Rectangle){x, y, w, 24.0f}, dims, 3, &dim_idx, t)) {
                st->ss_dim = dim_idx + 1;
                changed = true;
            }
            y += 28.0f;
            changed |= ui_text_field((Rectangle){x, y, w, 40.0f}, "Matrix A (';' rows)",
                                     st->ss_a_str, (int)sizeof(st->ss_a_str), 3107, ctx->focus, t);
            y += 44.0f;
            changed |= ui_text_field((Rectangle){x, y, w, 40.0f}, "Vector B",
                                     st->ss_b_str, (int)sizeof(st->ss_b_str), 3108, ctx->focus, t);
            y += 44.0f;
            changed |= ui_text_field((Rectangle){x, y, w, 40.0f}, "Vector C",
                                     st->ss_c_str, (int)sizeof(st->ss_c_str), 3109, ctx->focus, t);
            y += 44.0f;
            changed |= ui_slider_row((Rectangle){x, y, w, 30.0f}, "D", "", &st->ss_d_val, -2.0, 2.0, t);
            y += 34.0f;
        } else {
            changed |= ui_slider_row((Rectangle){x, y, w, 34.0f}, "Overshoot", "%", &st->spec_os_pct, 1.0, 80.0, t);
            y += 40.0f;
            changed |= ui_slider_row((Rectangle){x, y, w, 34.0f}, "2% Settling Ts", "s", &st->spec_ts_s, 0.2, 20.0, t);
            y += 40.0f;
        }
    } else {
        /* G & H Block-Diagram Topology Presets */
        ui_draw_text(t, "Loop Topology Presets:", x, y, 11.5f, t->text_secondary);
        y += 16.0f;
        float pw3 = (w - 6.0f) / 3.0f;
        for (int p = 0; p < 3; ++p) {
            if (ui_button((Rectangle){x + (float)p * (pw3 + 3.0f), y, pw3, 22.0f},
                          ctrl_diagram_preset_name((RataDiagramPreset)p), false, t)) {
                st->model_source = RL_SRC_DIAGRAM;
                ctrl_diagram_load_preset(&st->diagram, (RataDiagramPreset)p);
                st->diag_sel_node = 2;
                st->diag_sel_edge = -1;
                st->diag_zoom = 0.0f;
                changed = true;
            }
        }
        y += 25.0f;
        float pw2 = (w - 3.0f) * 0.5f;
        for (int p = 3; p < 5; ++p) {
            if (ui_button((Rectangle){x + (float)(p - 3) * (pw2 + 3.0f), y, pw2, 22.0f},
                          ctrl_diagram_preset_name((RataDiagramPreset)p), false, t)) {
                st->model_source = RL_SRC_DIAGRAM;
                ctrl_diagram_load_preset(&st->diagram, (RataDiagramPreset)p);
                st->diag_sel_node = 2;
                st->diag_sel_edge = -1;
                st->diag_zoom = 0.0f;
                changed = true;
            }
        }
        y += 28.0f;
        DrawLine((int)x, (int)y, (int)(x + w), (int)y, t->border);
        y += 6.0f;

        if (st->diag_sel_node >= 0 && st->diag_sel_node < (int32_t)st->diagram.node_count) {
            RataDiagramNode *nd = &st->diagram.nodes[st->diag_sel_node];
            if (nd->kind == CTRL_NODE_BLOCK) {
                changed |= ui_text_field((Rectangle){x, y, w, 40.0f}, "Selected Block Name",
                                         nd->name, (int)sizeof(nd->name), 3120, ctx->focus, t);
                y += 44.0f;

                int dk = (int)nd->def_kind;
                static const char *const bdefs[4] = {"TF (s)", "ZPK", "PID", "Circuit"};
                if (ui_segmented_tabs((Rectangle){x, y, w, 23.0f}, bdefs, 4, &dk, t)) {
                    nd->def_kind = (RataCtrlBlockDefKind)dk;
                    changed = true;
                }
                y += 28.0f;

                if (nd->def_kind == CTRL_BLK_TF) {
                    changed |= ui_text_field((Rectangle){x, y, w, 40.0f}, "Numerator N(s) (descending s)",
                                             nd->num_str, (int)sizeof(nd->num_str), 3121, ctx->focus, t);
                    y += 44.0f;
                    changed |= ui_text_field((Rectangle){x, y, w, 40.0f}, "Denominator D(s) (descending s)",
                                             nd->den_str, (int)sizeof(nd->den_str), 3122, ctx->focus, t);
                    y += 44.0f;
                } else if (nd->def_kind == CTRL_BLK_ZPK) {
                    changed |= ui_text_field((Rectangle){x, y, w, 40.0f}, "Zeros z_i",
                                             nd->zeros_str, (int)sizeof(nd->zeros_str), 3123, ctx->focus, t);
                    y += 44.0f;
                    changed |= ui_text_field((Rectangle){x, y, w, 40.0f}, "Poles p_k",
                                             nd->poles_str, (int)sizeof(nd->poles_str), 3124, ctx->focus, t);
                    y += 44.0f;
                    changed |= ui_slider_row((Rectangle){x, y, w, 30.0f}, "Gain", "", &nd->gain, 0.1, 50.0, t);
                    y += 34.0f;
                } else if (nd->def_kind == CTRL_BLK_PID) {
                    changed |= ui_slider_row((Rectangle){x, y, w, 28.0f}, "Kp", "", &nd->kp, 0.0, 20.0, t);
                    y += 30.0f;
                    changed |= ui_slider_row((Rectangle){x, y, w, 28.0f}, "Ki", "1/s", &nd->ki, 0.0, 20.0, t);
                    y += 30.0f;
                    changed |= ui_slider_row((Rectangle){x, y, w, 28.0f}, "Kd", "s", &nd->kd, 0.0, 5.0, t);
                    y += 30.0f;
                    changed |= ui_slider_row((Rectangle){x, y, w, 28.0f}, "tau_d", "s", &nd->tau_d, 0.005, 0.5, t);
                    y += 32.0f;
                } else {
                    ui_ratacalc_draw_elided(t, "Live-linked to active Circuit -> G_circ(s)!",
                                            x, y, w, 12.0f, t->traces[2]);
                    y += 18.0f;
                    changed |= ui_slider_row((Rectangle){x, y, w, 32.0f}, "Scale K", "", &nd->gain, 0.1, 25.0, t);
                    y += 36.0f;
                    if (ui_button((Rectangle){x, y, w, 25.0f}, "Open Circuit Schematic Editor ->", false, t)) {
                        st->active_tab = RL_TAB_CIRCUIT;
                    }
                    y += 30.0f;
                }

                if (ui_button((Rectangle){x, y, w, 24.0f}, "Delete Selected Block", false, t)) {
                    ctrl_diagram_remove_node(&st->diagram, (size_t)st->diag_sel_node);
                    st->diag_sel_node = -1;
                    changed = true;
                }
                y += 28.0f;
            } else if (nd->kind == CTRL_NODE_SUM || nd->kind == CTRL_NODE_PICKOFF) {
                changed |= ui_text_field((Rectangle){x, y, w, 40.0f}, "Junction Label",
                                         nd->name, (int)sizeof(nd->name), 3125, ctx->focus, t);
                y += 46.0f;
                if (ui_button((Rectangle){x, y, w, 24.0f}, "Delete Selected Junction", false, t)) {
                    ctrl_diagram_remove_node(&st->diagram, (size_t)st->diag_sel_node);
                    st->diag_sel_node = -1;
                    changed = true;
                }
                y += 30.0f;
            } else {
                ui_ratacalc_draw_elided(t, (nd->kind == CTRL_NODE_INPUT)
                                               ? "Reference Input R(s): Right-drag to wire."
                                               : "Controlled Output Y(s): Drag to position.",
                                        x, y, w, 12.0f, t->text_secondary);
                y += 22.0f;
            }
        } else if (st->diag_sel_edge >= 0 && st->diag_sel_edge < (int32_t)st->diagram.edge_count) {
            RataDiagramEdge *ed = &st->diagram.edges[st->diag_sel_edge];
            char ebuf[80];
            snprintf(ebuf, sizeof(ebuf), "Wire: %s -> %s  (Sign: %s)",
                     st->diagram.nodes[ed->from_idx].name,
                     st->diagram.nodes[ed->to_idx].name,
                     (ed->sign < 0) ? "- Negative" : "+ Positive");
            ui_ratacalc_draw_elided(t, ebuf, x, y, w, 12.0f, t->accent);
            y += 22.0f;
            if (ui_button((Rectangle){x, y, w, 25.0f}, "Flip Sign (+ / -)", false, t)) {
                ed->sign = -ed->sign;
                changed = true;
            }
            y += 30.0f;
            double arc_d = (double)ed->arc_offset;
            if (ui_slider_row((Rectangle){x, y, w, 32.0f}, "Curve Arc", "px", &arc_d, -140.0, 140.0, t)) {
                ed->arc_offset = (float)arc_d;
            }
            y += 38.0f;
            if (ui_button((Rectangle){x, y, w, 24.0f}, "Delete Selected Wire", false, t)) {
                ctrl_diagram_remove_edge(&st->diagram, (size_t)st->diag_sel_edge);
                st->diag_sel_edge = -1;
                changed = true;
            }
            y += 28.0f;
        } else {
            ui_ratacalc_draw_elided(t, "Click a G/H block or wire to inspect.", x, y, w, 12.0f, t->text_secondary);
            ui_ratacalc_draw_elided(t, "Right-click empty canvas to add blocks/sums.", x, y + 17.0f, w, 11.5f, t->text_muted);
            ui_ratacalc_draw_elided(t, "Right-drag (or Shift+drag) to wire blocks.", x, y + 33.0f, w, 11.5f, t->text_muted);
            y += 54.0f;
        }
    }

    if (changed) {
        ui_rataloop_reset_views(st);
    }

    /* Bottom stability badge */
    if (!sys->valid) {
        ui_draw_banner((Rectangle){x, y + 2.0f, w, 32.0f}, sys->err_msg, BANNER_ERROR, t);
    } else if (y + 44.0f < left.y + left.height) {
        RataCtrlPoleZero cl_pz;
        if (ctrl_poles_zeros(&sys->closed_loop, &cl_pz, ctx->frame_arena) == RATA_OK) {
            DrawLine((int)x, (int)y, (int)(x + w), (int)y, t->border);
            y += 5.0f;
            Color sc = (cl_pz.stability == CTRL_STABLE)
                           ? t->success
                           : ((cl_pz.stability == CTRL_MARGINAL) ? t->warning : t->danger);
            ui_ratacalc_draw_elided(t, ctrl_stability_str(cl_pz.stability), x, y, w, 12.0f, sc);
            char sline[96];
            snprintf(sline, sizeof(sline), "wn = %.3g rad/s, zeta = %.3f",
                     cl_pz.dominant_wn, cl_pz.dominant_zeta);
            ui_ratacalc_draw_elided(t, sline, x, y + 16.0f, w, 11.5f, t->text_secondary);
        }
    }

    /* Right Side: Top interactive block canvas + Bottom reduced sheet & PZ plot */
    float top_h = right.height * 0.54f;
    if (top_h < 230.0f) { top_h = 230.0f; }
    Rectangle canvas_box = {right.x, right.y, right.width, top_h};
    draw_diagram_canvas(st, sys, canvas_box, ctx);

    float bot_y = right.y + top_h + 8.0f;
    float bot_h = right.height - top_h - 8.0f;
    float sh_w = right.width * 0.57f;
    Rectangle sh_box = {right.x, bot_y, sh_w, bot_h};
    Rectangle pz_box = {right.x + sh_w + 8.0f, bot_y, right.width - sh_w - 8.0f, bot_h};

    if (sys->valid) {
        ui_ratacalc_draw_sheet(sh_box, &sys->sheet, t, ctx->frame_arena);
        ui_rataloop_draw_compact_pz(pz_box, &sys->closed_loop, "s-Plane",
                                    &st->view_pz, t, ctx->frame_arena);
    } else {
        ui_draw_panel(sh_box, t);
        ui_draw_banner((Rectangle){sh_box.x + 12.0f, sh_box.y + 16.0f, sh_box.width - 24.0f, 34.0f},
                       sys->err_msg, BANNER_ERROR, t);
    }
}
