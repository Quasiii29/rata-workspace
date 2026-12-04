#ifndef RATA_UI_RATALOOP_CANVAS_H
#define RATA_UI_RATALOOP_CANVAS_H

#include "raylib.h"
#include "ui/ui_rataloop.h"
#include "ui/ui_workspace.h"

/* Shared 2D world <-> screen transforms, dot grid, quadratic Bezier, and compact s-plane helpers. */
Vector2 ui_rataloop_w2s(Vector2 w, Rectangle box, Vector2 pan, float zoom);
Vector2 ui_rataloop_s2w(Vector2 s, Rectangle box, Vector2 pan, float zoom);
Vector2 ui_rataloop_bezier_q(Vector2 p0, Vector2 c, Vector2 p1, float u);
void ui_rataloop_draw_dot_grid(Rectangle area, Vector2 pan, float zoom, const RataTheme *t);
void ui_rataloop_draw_compact_pz(Rectangle box,
                                 const RataCtrlTf *tf,
                                 const char *title,
                                 PlotView *view,
                                 const RataTheme *t,
                                 RataArena *scratch);

/* Tab 0: Digital-FSM-inspired interactive G & H Block-Diagram editor + live reduction view. */
void ui_rataloop_draw_diagram_tab(RataLoopState *st,
                                  const RataLoopResolved *sys,
                                  Rectangle body,
                                  RataWorkspaceCtx *ctx);

#endif /* RATA_UI_RATALOOP_CANVAS_H */
