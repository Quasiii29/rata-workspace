#ifndef RATA_UI_RATALOOP_CIRCUIT_H
#define RATA_UI_RATALOOP_CIRCUIT_H

#include "raylib.h"
#include "ui/ui_rataloop.h"
#include "ui/ui_workspace.h"

/* Tab 1: Interactive RLC + Op-Amp + DC-Motor schematic builder + MNA transfer-function view. */
void ui_rataloop_draw_circuit_tab(RataLoopState *st,
                                  const RataLoopResolved *sys,
                                  Rectangle body,
                                  RataWorkspaceCtx *ctx);

#endif /* RATA_UI_RATALOOP_CIRCUIT_H */
