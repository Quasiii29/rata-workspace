#ifndef RATA_UI_RATALOOP_FREQ_H
#define RATA_UI_RATALOOP_FREQ_H

#include "raylib.h"
#include "ui/ui_rataloop.h"
#include "ui/ui_workspace.h"

void ui_rataloop_draw_bode(RataLoopState *st,
                           const RataLoopResolved *sys,
                           Rectangle body,
                           RataWorkspaceCtx *ctx);

void ui_rataloop_draw_nyquist(RataLoopState *st,
                              const RataLoopResolved *sys,
                              Rectangle body,
                              RataWorkspaceCtx *ctx);

void ui_rataloop_draw_rlocus(RataLoopState *st,
                              const RataLoopResolved *sys,
                              Rectangle body,
                              RataWorkspaceCtx *ctx);

void ui_rataloop_draw_routh_sse(RataLoopState *st,
                                const RataLoopResolved *sys,
                                Rectangle body,
                                RataWorkspaceCtx *ctx);

#endif /* RATA_UI_RATALOOP_FREQ_H */
