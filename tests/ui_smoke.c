#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/arena.h"
#include "engines/project_file.h"
#include "raylib.h"
#include "ui/ui_ratacalc.h"
#include "ui/ui_rataloop.h"
#include "ui/ui_ratawave.h"
#include "ui/ui_shell.h"
#include "ui/ui_theme.h"

static void save_shot(const char *shot_dir, const char *filename) {
    if (shot_dir == NULL || filename == NULL) {
        return;
    }
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", shot_dir, filename);
    Image img = LoadImageFromScreen();
    ExportImage(img, path);
    UnloadImage(img);
}

static void pump_frames(RataShell *shell, RataArena *arena, int count) {
    for (int f = 0; f < count; ++f) {
        rata_arena_reset(arena);
        BeginDrawing();
        ui_shell_update_and_draw(shell, arena, 1.0 / 60.0);
        EndDrawing();
    }
}

int main(int argc, char **argv) {
    const char *shot_dir = NULL;
    for (int i = 1; i + 1 < argc; ++i) {
        if (strcmp(argv[i], "--screenshot-dir") == 0) {
            shot_dir = argv[i + 1];
        }
    }

    RataArena arena;
    if (rata_arena_init_heap(&arena, 4u * 1024u * 1024u) != RATA_OK) {
        fprintf(stderr, "ui_smoke: arena init failed\n");
        return 1;
    }

    RataShell *shell = (RataShell *)calloc(1u, sizeof(RataShell));
    RataWaveState *rw = (RataWaveState *)calloc(1u, sizeof(RataWaveState));
    RataCalcState *rc = (RataCalcState *)calloc(1u, sizeof(RataCalcState));
    RataLoopState *rl = (RataLoopState *)calloc(1u, sizeof(RataLoopState));
    if (shell == NULL || rw == NULL || rc == NULL || rl == NULL) {
        free(rl);
        free(rc);
        free(rw);
        free(shell);
        rata_arena_destroy(&arena);
        return 1;
    }

    ui_shell_init(shell);
    ui_workspace_register(&shell->registry,
                          WS_RATAWAVE,
                          rw,
                          ui_ratawave_init,
                          ui_ratawave_draw,
                          ui_ratawave_save,
                          ui_ratawave_load);
    ui_workspace_register(&shell->registry,
                          WS_RATACALC,
                          rc,
                          ui_ratacalc_init,
                          ui_ratacalc_draw,
                          ui_ratacalc_save,
                          ui_ratacalc_load);
    ui_workspace_register(&shell->registry,
                          WS_RATALOOP,
                          rl,
                          ui_rataloop_init,
                          ui_rataloop_draw,
                          ui_rataloop_save,
                          ui_rataloop_load);

    /* Verify [ratacalc] and [rataloop] project save/load round-trips before opening window */
    {
        RataProjectDoc doc;
        if (project_doc_init(&doc, 128u, &arena) != RATA_OK ||
            ui_ratacalc_save(rc, &doc) != RATA_OK ||
            ui_ratacalc_load(rc, &doc) != RATA_OK ||
            ui_rataloop_save(rl, &doc) != RATA_OK ||
            ui_rataloop_load(rl, &doc) != RATA_OK) {
            fprintf(stderr, "ui_smoke: FAIL project save/load round-trip\n");
            free(rl);
            free(rc);
            free(rw);
            free(shell);
            rata_arena_destroy(&arena);
            return 1;
        }
        rata_arena_reset(&arena);
    }

    SetTraceLogLevel(LOG_WARNING);
    InitWindow(1280, 800, "Rata Workspace UI Smoke");
    if (!IsWindowReady()) {
        fprintf(stderr, "ui_smoke: FAIL OpenGL/GLFW window failed to initialize\n");
        free(rl);
        free(rc);
        free(rw);
        free(shell);
        rata_arena_destroy(&arena);
        return 1;
    }
    SetTargetFPS(60);

    ui_theme_load_font(&shell->theme);
    ui_theme_apply_raygui(&shell->theme);

    if (!shell->theme.has_custom_font) {
        fprintf(stderr, "ui_smoke: FAIL embedded Lora + JetBrains Mono font failed to load\n");
        CloseWindow();
        free(rl);
        free(rc);
        free(rw);
        free(shell);
        rata_arena_destroy(&arena);
        return 1;
    }

    /* Verify Lora + fallback Greek/math codepoints (pi=0x03C0, omega=0x03C9, Omega=0x03A9, arrow=0x2192). */
    const int glyph_check[4] = {0x03C0, 0x03C9, 0x03A9, 0x2192};
    for (int i = 0; i < 4; ++i) {
        int gi = GetGlyphIndex(shell->theme.font, glyph_check[i]);
        if (gi < 0 ||
            shell->theme.font.glyphs[gi].value != glyph_check[i] ||
            shell->theme.font.recs[gi].width <= 0.0f ||
            shell->theme.font.recs[gi].height <= 0.0f) {
            fprintf(stderr, "ui_smoke: FAIL missing or empty glyph U+%04X\n", glyph_check[i]);
            ui_theme_unload_font(&shell->theme);
            CloseWindow();
            free(rl);
            free(rc);
            free(rw);
            free(shell);
            rata_arena_destroy(&arena);
            return 1;
        }
    }

    char fname[64];
    for (int tab = 0; tab < RW_TAB_COUNT; ++tab) {
        shell->active_ws = WS_RATAWAVE;
        shell->show_about = false;
        shell->open_menu = RATA_MENU_NONE;
        rw->active_tab = tab;
        pump_frames(shell, &arena, 3);
        snprintf(fname, sizeof(fname), "tab_%d.png", tab);
        save_shot(shot_dir, fname);
    }

    /* Exercise Convolution bidirectional solve modes */
    rw->active_tab = RW_TAB_CONV;
    for (int sm = CONV_SOLVE_H; sm <= CONV_VERIFY_ALL; ++sm) {
        rw->conv_solve_mode = sm;
        ui_plot_view_reset(&rw->view_conv_top);
        ui_plot_view_reset(&rw->view_conv_bot);
        pump_frames(shell, &arena, 2);
        snprintf(fname, sizeof(fname), "conv_mode_%d.png", sm);
        save_shot(shot_dir, fname);
    }
    rw->conv_solve_mode = CONV_SOLVE_Y;

    /* Exercise all 6 RataCalc tabs + sub-modes */
    shell->active_ws = WS_RATACALC;
    for (int tab = 0; tab < RC_TAB_COUNT; ++tab) {
        rc->active_tab = tab;
        pump_frames(shell, &arena, 3);
        snprintf(fname, sizeof(fname), "ratacalc_tab_%d.png", tab);
        save_shot(shot_dir, fname);
    }

    /* Exercise all 7 RataLoop tabs + multi-loop G/H diagrams + Op-Amp PID & DC Motor circuits */
    shell->active_ws = WS_RATALOOP;
    for (int tab = 0; tab < RL_TAB_COUNT; ++tab) {
        rl->active_tab = tab;
        pump_frames(shell, &arena, 3);
        snprintf(fname, sizeof(fname), "rataloop_tab_%d.png", tab);
        save_shot(shot_dir, fname);
    }

    /* Multi-loop Inner + Outer G & H Block Diagram */
    rl->active_tab = RL_TAB_DIAGRAM;
    ctrl_diagram_load_preset(&rl->diagram, DIAG_PRESET_INNER_OUTER);
    rl->diag_zoom = 0.0f;
    ui_rataloop_reset_views(rl);
    pump_frames(shell, &arena, 2);
    save_shot(shot_dir, "rataloop_diag_inner_outer.png");

    /* Active Op-Amp PID Circuit + Circuit-in-the-Loop G & H Diagram */
    rl->active_tab = RL_TAB_CIRCUIT;
    ctrl_circuit_load_preset(&rl->circuit, CIRC_PRESET_OPAMP_PID);
    rl->circ_zoom = 0.0f;
    ui_rataloop_reset_views(rl);
    pump_frames(shell, &arena, 2);
    save_shot(shot_dir, "rataloop_circ_opamp_pid.png");

    ctrl_circuit_load_preset(&rl->circuit, CIRC_PRESET_DC_MOTOR);
    rl->circ_zoom = 0.0f;
    ui_rataloop_reset_views(rl);
    pump_frames(shell, &arena, 2);
    save_shot(shot_dir, "rataloop_circ_dcmotor.png");

    ctrl_circuit_load_preset(&rl->circuit, CIRC_PRESET_OPAMP_LEAD);
    rl->circ_zoom = 0.0f;
    rl->active_tab = RL_TAB_DIAGRAM;
    ctrl_diagram_load_preset(&rl->diagram, DIAG_PRESET_CIRCUIT_LOOP);
    rl->diag_sel_node = 2;
    rl->diag_zoom = 0.0f;
    ui_rataloop_reset_views(rl);
    pump_frames(shell, &arena, 2);
    save_shot(shot_dir, "rataloop_diag_circuit_loop.png");

    /* Restore default G & H Loop and exercise 135% UI zoom scaling */
    ctrl_diagram_load_preset(&rl->diagram, DIAG_PRESET_GH_LOOP);
    rl->diag_zoom = 0.0f;
    ui_rataloop_reset_views(rl);
    ui_shell_set_scale(shell, 1.35f);
    pump_frames(shell, &arena, 2);
    save_shot(shot_dir, "rataloop_scaled_135.png");
    ui_shell_set_scale(shell, 1.0f);

    /* Exercise top-bar View menu dropdown */
    shell->open_menu = RATA_MENU_VIEW;
    pump_frames(shell, &arena, 2);
    save_shot(shot_dir, "view_menu.png");
    shell->open_menu = RATA_MENU_NONE;

    /* Exercise unit-circle pole clamping banner in RataWave LTI tab */
    shell->active_ws = WS_RATAWAVE;
    rw->active_tab = RW_TAB_LTI;
    snprintf(rw->lti_b_str, sizeof(rw->lti_b_str), "1");
    snprintf(rw->lti_a_str, sizeof(rw->lti_a_str), "1, 0, 1");
    pump_frames(shell, &arena, 2);
    save_shot(shot_dir, "lti_clamped.png");

    /* Exercise Coming Soon workspace (WS_RATAGATE), update-ready banner, restart modal, and About modal */
    shell->active_ws = WS_RATAGATE;
    shell->update_status.supported = true;
    shell->update_status.state = RATA_UPD_READY;
    snprintf(shell->update_status.ready_version, sizeof(shell->update_status.ready_version), "0.3.0");
    snprintf(shell->update_status.message, sizeof(shell->update_status.message),
             "v0.3.0 ready \xe2\x80\x94 restart to apply.");
    pump_frames(shell, &arena, 2);
    save_shot(shot_dir, "coming_soon.png");

    shell->show_about = true;
    pump_frames(shell, &arena, 2);
    save_shot(shot_dir, "about.png");

    shell->show_about = false;
    shell->show_restart_update_modal = true;
    pump_frames(shell, &arena, 2);

    shell->show_restart_update_modal = false;
    shell->update_status.supported = false;
    shell->update_status.is_nix_store = true;
    shell->update_status.state = RATA_UPD_IDLE;
    shell->show_about = true;
    pump_frames(shell, &arena, 2);

    ui_theme_unload_font(&shell->theme);
    CloseWindow();
    free(rl);
    free(rc);
    free(rw);
    free(shell);
    rata_arena_destroy(&arena);
    printf("ui_smoke: PASSED (embedded Lora + Greek/math glyphs, top menu bar, UI scaling, 6 RataWave tabs, 6 RataCalc tabs, 7 RataLoop tabs + circuit & block presets, Coming Soon, About & Update UI).\n");
    return 0;
}
