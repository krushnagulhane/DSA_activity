#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <math.h>
#include <time.h>

#include "freedox.h"

#ifdef _WIN32
#ifndef FREEDOX_CLI

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define PI_VAL 3.14159265358979323846

/* ---------------- UI Button & Layout Definitions ---------------- */

typedef enum {
    BTN_NONE = 0,
    BTN_MODE_PLAY,
    BTN_MODE_AUTO,
    BTN_MODE_STEP,
    BTN_PRESET_CLASSIC,
    BTN_PRESET_5,
    BTN_PRESET_8,
    BTN_PRESET_12,
    BTN_PRESET_15,
    BTN_NEW_MAZE,
    BTN_RESET,
    BTN_EDIT_WALLS,
    BTN_CONTEXT_1, /* Play: Backtrack | Auto: Pause/Resume | Step: Next Step */
    BTN_CONTEXT_2, /* Play: Hint      | Auto: Speed        | Step: Auto Finish */
    BTN_MODAL_REPLAY,
    BTN_MODAL_NEW,
    BTN_MODAL_CLOSE
} ButtonId;

typedef struct {
    ButtonId id;
    RECT rect;
    const char *label;
    bool active;
    bool enabled;
    COLORREF accent;
} UIButton;

#define MAX_BUTTONS 24
#define MAX_PARTICLES 64

typedef struct {
    float x, y;
    float vx, vy;
    float life;
    COLORREF color;
} Particle;

typedef struct {
    GameState game;

    /* Window & Timing */
    HWND hwnd;
    int win_w;
    int win_h;
    DWORD last_tick;
    DWORD last_dfs_tick;
    double elapsed_sec;
    double anim_time;

    /* Smooth spider animation (grid coordinates) */
    double spider_x;
    double spider_y;
    double face_dx;
    double face_dy;
    bool prev_solved;

    /* Maze board geometry for hit-testing */
    RECT maze_card_rect;
    int grid_x0;
    int grid_y0;
    int cell_size;

    /* Hover state */
    int hover_btn;
    bool hover_wall_valid;
    int hover_wall_r;
    int hover_wall_c;
    unsigned char hover_wall_dir;

    /* Modal state */
    bool modal_dismissed;

    /* Buttons */
    UIButton buttons[MAX_BUTTONS];
    int num_buttons;

    /* Victory particles */
    Particle particles[MAX_PARTICLES];
    int num_particles;

    /* Stack scroll offset */
    int stack_scroll;
} AppState;

static AppState g_app;

/* ---------------- Color Palette (Modern Dark Theme) ---------------- */

#define COL_BG          RGB(11, 17, 30)
#define COL_CARD        RGB(18, 27, 46)
#define COL_CARD_DARK   RGB(14, 21, 37)
#define COL_BORDER      RGB(38, 52, 79)
#define COL_TEXT        RGB(236, 242, 255)
#define COL_MUTED       RGB(148, 163, 184)
#define COL_CYAN        RGB(34, 211, 238)
#define COL_GREEN       RGB(16, 185, 129)
#define COL_GREEN_GLOW  RGB(52, 211, 153)
#define COL_RED         RGB(244, 63, 94)
#define COL_AMBER       RGB(245, 158, 11)
#define COL_BLUE        RGB(59, 130, 246)
#define COL_WALL        RGB(148, 163, 184)

/* ---------------- GDI Drawing Helpers ---------------- */

static HFONT make_font(int size, int weight, const char *face) {
    return CreateFontA(
        -size, 0, 0, 0, weight, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face
    );
}

static void fill_round_rect(HDC hdc, RECT r, int radius, COLORREF fill, COLORREF border, int border_w) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = border_w > 0 ? CreatePen(PS_SOLID, border_w, border)
                            : (HPEN)GetStockObject(NULL_PEN);
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
    RoundRect(hdc, r.left, r.top, r.right, r.bottom, radius, radius);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    if (border_w > 0) {
        DeleteObject(pen);
    }
}

static void fill_circle(HDC hdc, int cx, int cy, int rad, COLORREF fill, COLORREF border, int border_w) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = border_w > 0 ? CreatePen(PS_SOLID, border_w, border)
                            : (HPEN)GetStockObject(NULL_PEN);
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
    Ellipse(hdc, cx - rad, cy - rad, cx + rad, cy + rad);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    if (border_w > 0) {
        DeleteObject(pen);
    }
}

static void draw_text_rect(HDC hdc, RECT r, const char *txt, COLORREF col, HFONT font, UINT fmt) {
    HFONT old_font = (HFONT)SelectObject(hdc, font);
    SetTextColor(hdc, col);
    SetBkMode(hdc, TRANSPARENT);
    DrawTextA(hdc, txt, -1, &r, fmt);
    SelectObject(hdc, old_font);
}

static void draw_dim_overlay(HDC hdc, int w, int h, BYTE alpha) {
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    HBITMAP old_bmp = (HBITMAP)SelectObject(mem, bmp);

    RECT full = {0, 0, w, h};
    HBRUSH br = CreateSolidBrush(RGB(5, 9, 18));
    FillRect(mem, &full, br);
    DeleteObject(br);

    BLENDFUNCTION bf;
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = alpha;
    bf.AlphaFormat = 0;
    AlphaBlend(hdc, 0, 0, w, h, mem, 0, 0, w, h, bf);

    SelectObject(mem, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

/* ---------------- Particles ---------------- */

static void spawn_victory_particles(AppState *app) {
    int cx = app->grid_x0 + app->game.exit_cell.c * app->cell_size + app->cell_size / 2;
    int cy = app->grid_y0 + app->game.exit_cell.r * app->cell_size + app->cell_size / 2;
    COLORREF palette[5] = {COL_GREEN_GLOW, COL_CYAN, COL_AMBER, RGB(167, 139, 250), RGB(248, 113, 113)};

    app->num_particles = MAX_PARTICLES;
    for (int i = 0; i < MAX_PARTICLES; i++) {
        double ang = ((double)i / MAX_PARTICLES) * 2.0 * PI_VAL + ((rand() % 100) / 250.0);
        double spd = 110.0 + (rand() % 230);
        app->particles[i].x = (float)cx;
        app->particles[i].y = (float)cy;
        app->particles[i].vx = (float)(cos(ang) * spd);
        app->particles[i].vy = (float)(sin(ang) * spd - 90.0);
        app->particles[i].life = 1.1f + (rand() % 80) / 100.0f;
        app->particles[i].color = palette[i % 5];
    }
}

static void update_particles(AppState *app, double dt) {
    for (int i = 0; i < app->num_particles; i++) {
        if (app->particles[i].life <= 0.0f) {
            continue;
        }
        app->particles[i].x += app->particles[i].vx * (float)dt;
        app->particles[i].y += app->particles[i].vy * (float)dt;
        app->particles[i].vy += 320.0f * (float)dt;
        app->particles[i].life -= (float)dt;
    }
}

/* ---------------- Layout & Buttons ---------------- */

static void add_btn(AppState *app, ButtonId id, int x, int y, int w, int h,
                    const char *label, bool active, bool enabled, COLORREF accent) {
    if (app->num_buttons >= MAX_BUTTONS) return;
    UIButton *b = &app->buttons[app->num_buttons++];
    b->id = id;
    b->rect = (RECT){x, y, x + w, y + h};
    b->label = label;
    b->active = active;
    b->enabled = enabled;
    b->accent = accent;
}

static void compute_layout(AppState *app) {
    int w = app->win_w;
    int h = app->win_h;
    int pad = 18;
    int side_w = 356;
    int board_w = w - side_w - pad * 3;
    int top_bar_h = 46;
    int board_h = h - pad * 2 - top_bar_h - 10;

    if (board_w < 300) board_w = 300;
    if (board_h < 300) board_h = 300;

    app->maze_card_rect = (RECT){pad, pad + top_bar_h + 8, pad + board_w, pad + top_bar_h + 8 + board_h};

    int inner_w = board_w - 36;
    int inner_h = board_h - 36;
    int cw = inner_w / app->game.cols;
    int ch = inner_h / app->game.rows;
    app->cell_size = (cw < ch) ? cw : ch;
    if (app->cell_size < 18) app->cell_size = 18;

    int total_gw = app->cell_size * app->game.cols;
    int total_gh = app->cell_size * app->game.rows;
    app->grid_x0 = app->maze_card_rect.left + (board_w - total_gw) / 2;
    app->grid_y0 = app->maze_card_rect.top + (board_h - total_gh) / 2;

    /* Build sidebar buttons */
    app->num_buttons = 0;
    int sx = w - side_w - pad + 14;
    int sw = side_w - 28;
    int y = pad + 56;

    /* Mode selector (3 buttons) */
    int mw = (sw - 12) / 3;
    add_btn(app, BTN_MODE_PLAY, sx,            y, mw, 32, "Play (WASD)", app->game.mode == MODE_PLAY, true, COL_CYAN);
    add_btn(app, BTN_MODE_AUTO, sx + mw + 6,   y, mw, 32, "DFS Auto",    app->game.mode == MODE_AUTO, true, COL_GREEN);
    add_btn(app, BTN_MODE_STEP, sx + (mw+6)*2, y, mw, 32, "DFS Step",    app->game.mode == MODE_STEP, true, COL_AMBER);
    y += 42;

    /* Preset selector (5 buttons) */
    int pw = (sw - 16) / 5;
    add_btn(app, BTN_PRESET_CLASSIC, sx,              y, pw, 28, "Classic", app->game.preset == PRESET_CLASSIC_5, true, COL_BLUE);
    add_btn(app, BTN_PRESET_5,       sx + (pw+4)*1,   y, pw, 28, "5x5",     app->game.preset == PRESET_RANDOM_5,  true, COL_BLUE);
    add_btn(app, BTN_PRESET_8,       sx + (pw+4)*2,   y, pw, 28, "8x8",     app->game.preset == PRESET_RANDOM_8,  true, COL_BLUE);
    add_btn(app, BTN_PRESET_12,      sx + (pw+4)*3,   y, pw, 28, "12x12",   app->game.preset == PRESET_RANDOM_12, true, COL_BLUE);
    add_btn(app, BTN_PRESET_15,      sx + (pw+4)*4,   y, pw, 28, "15x15",   app->game.preset == PRESET_RANDOM_15, true, COL_BLUE);
    y += 38;

    /* Row 1 Actions (3 buttons) */
    int aw = (sw - 12) / 3;
    add_btn(app, BTN_NEW_MAZE,   sx,            y, aw, 32, "New Maze",   false, true, COL_BLUE);
    add_btn(app, BTN_RESET,      sx + aw + 6,   y, aw, 32, "Reset",      false, true, COL_MUTED);
    add_btn(app, BTN_EDIT_WALLS, sx + (aw+6)*2, y, aw, 32, "Edit Walls", app->game.edit_walls, true, COL_CYAN);
    y += 38;

    /* Row 2 Context Actions (2 buttons) */
    int bw = (sw - 8) / 2;
    if (app->game.mode == MODE_PLAY) {
        add_btn(app, BTN_CONTEXT_1, sx,          y, bw, 32, "Backtrack (Z)", false,
                !app->game.solved && app->game.stack.top > 0, COL_RED);
        add_btn(app, BTN_CONTEXT_2, sx + bw + 8, y, bw, 32, "Hint (H)", false,
                !app->game.solved && !app->game.impossible, COL_AMBER);
    } else if (app->game.mode == MODE_AUTO) {
        const char *p_lbl = app->game.paused ? "Resume (Space)" : "Pause (Space)";
        const char *s_lbl = (app->game.speed_ms >= 350) ? "Speed: Slow" :
                            (app->game.speed_ms >= 150) ? "Speed: Normal" : "Speed: Fast";
        add_btn(app, BTN_CONTEXT_1, sx,          y, bw, 32, p_lbl, app->game.paused,
                !app->game.solved && !app->game.impossible, COL_GREEN);
        add_btn(app, BTN_CONTEXT_2, sx + bw + 8, y, bw, 32, s_lbl, false, true, COL_CYAN);
    } else {
        add_btn(app, BTN_CONTEXT_1, sx,          y, bw, 32, "Step DFS (Space)", false,
                !app->game.solved && !app->game.impossible, COL_AMBER);
        add_btn(app, BTN_CONTEXT_2, sx + bw + 8, y, bw, 32, "Auto Finish", false,
                !app->game.solved && !app->game.impossible, COL_GREEN);
    }

    /* Modal buttons when overlay is active */
    if ((app->game.solved || app->game.impossible) && !app->modal_dismissed) {
        int mcx = (app->maze_card_rect.left + app->maze_card_rect.right) / 2;
        int mcy = (app->maze_card_rect.top + app->maze_card_rect.bottom) / 2;
        int card_w = 360;
        int card_h = 250;
        int ml = mcx - card_w / 2;
        int mt = mcy - card_h / 2;
        add_btn(app, BTN_MODAL_CLOSE,  ml + card_w - 34, mt + 12, 22, 22, "X", false, true, COL_MUTED);
        add_btn(app, BTN_MODAL_REPLAY, ml + 24,          mt + card_h - 52, 148, 34, "Replay Maze", false, true, COL_BLUE);
        add_btn(app, BTN_MODAL_NEW,    ml + card_w - 172, mt + card_h - 52, 148, 34, "New Maze", false, true, COL_GREEN);
    }
}

/* ---------------- Vector Spider Renderer ---------------- */

static void draw_spider(HDC hdc, double gx, double gy, int cell_sz, double face_dx, double face_dy,
                        double anim_time, bool is_moving) {
    int cx = g_app.grid_x0 + (int)(gx * cell_sz + cell_sz * 0.5);
    int cy = g_app.grid_y0 + (int)(gy * cell_sz + cell_sz * 0.5);
    double r = cell_sz * 0.28;
    if (r < 6.0) r = 6.0;

    /* Shadow */
    fill_circle(hdc, cx + 2, cy + 3, (int)(r * 0.95), RGB(6, 10, 18), 0, 0);

    /* Facing angle */
    double base_ang = atan2(face_dy, face_dx);
    double wiggle_amp = is_moving ? 0.30 : 0.07;
    double wiggle_spd = is_moving ? 22.0 : 3.5;

    /* 8 articulated legs (4 left, 4 right) */
    HPEN leg_pen = CreatePen(PS_SOLID, (cell_sz >= 38) ? 2 : 1, RGB(203, 213, 225));
    HPEN old_pen = (HPEN)SelectObject(hdc, leg_pen);

    for (int side = -1; side <= 1; side += 2) {
        for (int k = 0; k < 4; k++) {
            double spread = (-0.95 + k * 0.52) * side;
            double phase = anim_time * wiggle_spd + k * 1.4 + (side > 0 ? 0.0 : PI_VAL);
            double ang = base_ang + spread + sin(phase) * wiggle_amp;
            double knee_len = r * 1.25;
            double foot_len = r * 1.85;
            double foot_ang = ang + side * 0.25;

            int kx = cx + (int)(cos(ang) * knee_len);
            int ky = cy + (int)(sin(ang) * knee_len);
            int fx = cx + (int)(cos(foot_ang) * foot_len);
            int fy = cy + (int)(sin(foot_ang) * foot_len);

            MoveToEx(hdc, cx, cy, NULL);
            LineTo(hdc, kx, ky);
            LineTo(hdc, fx, fy);
        }
    }
    SelectObject(hdc, old_pen);
    DeleteObject(leg_pen);

    /* Abdomen (slightly behind facing direction) */
    int ab_x = cx - (int)(cos(base_ang) * r * 0.42);
    int ab_y = cy - (int)(sin(base_ang) * r * 0.42);
    fill_circle(hdc, ab_x, ab_y, (int)(r * 0.72), RGB(79, 70, 229), RGB(199, 210, 254), 1);

    /* Head / Cephalothorax */
    int hd_x = cx + (int)(cos(base_ang) * r * 0.35);
    int hd_y = cy + (int)(sin(base_ang) * r * 0.35);
    fill_circle(hdc, hd_x, hd_y, (int)(r * 0.52), RGB(30, 27, 75), RGB(165, 180, 252), 1);

    /* Glowing eyes */
    double perp_x = -sin(base_ang);
    double perp_y =  cos(base_ang);
    double eye_fwd = r * 0.58;
    double eye_sep = r * 0.22;
    int er = (int)(r * 0.16);
    if (er < 2) er = 2;

    int e1x = cx + (int)(cos(base_ang) * eye_fwd + perp_x * eye_sep);
    int e1y = cy + (int)(sin(base_ang) * eye_fwd + perp_y * eye_sep);
    int e2x = cx + (int)(cos(base_ang) * eye_fwd - perp_x * eye_sep);
    int e2y = cy + (int)(sin(base_ang) * eye_fwd - perp_y * eye_sep);
    fill_circle(hdc, e1x, e1y, er, COL_CYAN, 0, 0);
    fill_circle(hdc, e2x, e2y, er, COL_CYAN, 0, 0);
}

/* ---------------- Full Screen Render ---------------- */

static void render_app(HDC hdc, AppState *app) {
    RECT full = {0, 0, app->win_w, app->win_h};
    HBRUSH bg_br = CreateSolidBrush(COL_BG);
    FillRect(hdc, &full, bg_br);
    DeleteObject(bg_br);

    HFONT f_title  = make_font(22, FW_BOLD, "Segoe UI");
    HFONT f_sub    = make_font(13, FW_NORMAL, "Segoe UI");
    HFONT f_bold14 = make_font(14, FW_SEMIBOLD, "Segoe UI");
    HFONT f_bold12 = make_font(12, FW_SEMIBOLD, "Segoe UI");
    HFONT f_mono13 = make_font(13, FW_SEMIBOLD, "Consolas");
    HFONT f_stat   = make_font(20, FW_BOLD, "Segoe UI");
    HFONT f_cell   = make_font((app->cell_size >= 40) ? 16 : 12, FW_BOLD, "Segoe UI");

    /* Top Header Bar */
    int pad = 18;
    RECT title_r = {pad, 14, 420, 44};
    draw_text_rect(hdc, title_r, "FREEDOX : FREE THE SPIDER", COL_TEXT, f_title, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    const char *subtitle = app->game.edit_walls
        ? "WALL EDITOR: Click any internal wall to open or block passages"
        : (app->game.mode == MODE_PLAY)
            ? "PLAY MODE: Use WASD / Arrow Keys or click adjacent cells to reach Exit B"
            : (app->game.mode == MODE_AUTO)
                ? "DFS AUTO-SOLVER: Visualizing Stack Push & Dead-End Backtracking"
                : "DFS STEP MODE: Press Space / Enter or click Step DFS to trace each Push & Pop";

    RECT sub_r = {pad, 42, app->maze_card_rect.right, 62};
    draw_text_rect(hdc, sub_r, subtitle, app->game.edit_walls ? COL_CYAN : COL_MUTED,
                   f_sub, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    /* Maze Card Container */
    fill_round_rect(hdc, app->maze_card_rect, 14, COL_CARD, COL_BORDER, 1);

    /* Draw Maze Cells */
    int cs = app->cell_size;
    int gx0 = app->grid_x0;
    int gy0 = app->grid_y0;
    const GameState *g = &app->game;

    for (int r = 0; r < g->rows; r++) {
        for (int c = 0; c < g->cols; c++) {
            int x = gx0 + c * cs;
            int y = gy0 + r * cs;
            RECT cr = {x, y, x + cs, y + cs};

            bool on_stack = stack_contains(&g->stack, r, c);
            bool is_dead = g->dead_end[r][c];
            bool is_vis = g->visited[r][c];

            COLORREF cell_col = RGB(18, 28, 46);
            if (is_dead) {
                cell_col = RGB(58, 21, 31);
            } else if (on_stack) {
                cell_col = RGB(15, 52, 42);
            } else if (is_vis) {
                cell_col = RGB(26, 39, 64);
            }

            HBRUSH cbr = CreateSolidBrush(cell_col);
            FillRect(hdc, &cr, cbr);
            DeleteObject(cbr);

            /* Subtle inner grid line */
            HPEN gpen = CreatePen(PS_SOLID, 1, RGB(29, 42, 65));
            HPEN old_p = (HPEN)SelectObject(hdc, gpen);
            HBRUSH old_b = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, x, y, x + cs, y + cs);
            SelectObject(hdc, old_b);
            SelectObject(hdc, old_p);
            DeleteObject(gpen);

            int cx = x + cs / 2;
            int cy = y + cs / 2;

            /* Start A */
            if (r == g->start.r && c == g->start.c) {
                int pad_b = (cs >= 36) ? 6 : 3;
                RECT br = {x + pad_b, y + pad_b, x + cs - pad_b, y + cs - pad_b};
                fill_round_rect(hdc, br, 8, RGB(8, 51, 68), COL_CYAN, 2);
                draw_text_rect(hdc, br, "A", COL_CYAN, f_cell, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }

            /* Exit B (animated glow) */
            if (r == g->exit_cell.r && c == g->exit_cell.c) {
                double pulse = 0.5 + 0.5 * sin(app->anim_time * 4.2);
                int pad_b = (cs >= 36) ? 5 : 3;
                RECT br = {x + pad_b, y + pad_b, x + cs - pad_b, y + cs - pad_b};
                COLORREF glow = RGB(
                    (int)(16 + pulse * 36),
                    (int)(165 + pulse * 55),
                    (int)(115 + pulse * 45)
                );
                fill_round_rect(hdc, br, 8, RGB(12, 66, 51), glow, 2);
                draw_text_rect(hdc, br, "B", COL_GREEN_GLOW, f_cell, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }

            /* Dead End X */
            if (is_dead && !(r == g->start.r && c == g->start.c) && !(r == g->exit_cell.r && c == g->exit_cell.c)) {
                int m = cs / 4;
                if (m < 4) m = 4;
                HPEN xpen = CreatePen(PS_SOLID, (cs >= 36) ? 2 : 1, COL_RED);
                HPEN old_xp = (HPEN)SelectObject(hdc, xpen);
                MoveToEx(hdc, x + m, y + m, NULL);
                LineTo(hdc, x + cs - m, y + cs - m);
                MoveToEx(hdc, x + cs - m, y + m, NULL);
                LineTo(hdc, x + m, y + cs - m);
                SelectObject(hdc, old_xp);
                DeleteObject(xpen);
            } else if (is_vis && !on_stack && !(r == g->start.r && c == g->start.c)) {
                fill_circle(hdc, cx, cy, (cs >= 40) ? 3 : 2, RGB(96, 165, 250), 0, 0);
            }

            /* Hint highlight */
            if (g->show_hint && r == g->hint_cell.r && c == g->hint_cell.c) {
                double pulse = 0.5 + 0.5 * sin(app->anim_time * 7.0);
                fill_circle(hdc, cx, cy, (int)(cs * 0.25 + pulse * 3), RGB(69, 44, 10), COL_AMBER, 2);
            }
        }
    }

    /* Active Stack Path Spine */
    if (g->stack.top >= 1) {
        int line_w = (cs >= 48) ? 5 : (cs >= 30) ? 3 : 2;
        HPEN path_pen = CreatePen(PS_SOLID, line_w, COL_GREEN_GLOW);
        HPEN old_pp = (HPEN)SelectObject(hdc, path_pen);
        for (int i = 0; i < g->stack.top; i++) {
            Cell a = g->stack.items[i];
            Cell b = g->stack.items[i + 1];
            int ax = gx0 + a.c * cs + cs / 2;
            int ay = gy0 + a.r * cs + cs / 2;
            int bx = gx0 + b.c * cs + cs / 2;
            int by = gy0 + b.r * cs + cs / 2;
            if (i == g->stack.top - 1) {
                bx = gx0 + (int)(app->spider_x * cs + cs * 0.5);
                by = gy0 + (int)(app->spider_y * cs + cs * 0.5);
            }
            MoveToEx(hdc, ax, ay, NULL);
            LineTo(hdc, bx, by);
        }
        SelectObject(hdc, old_pp);
        DeleteObject(path_pen);

        for (int i = 0; i < g->stack.top; i++) {
            Cell a = g->stack.items[i];
            if ((a.r == g->start.r && a.c == g->start.c) ||
                (a.r == g->exit_cell.r && a.c == g->exit_cell.c)) {
                continue;
            }
            int ax = gx0 + a.c * cs + cs / 2;
            int ay = gy0 + a.r * cs + cs / 2;
            fill_circle(hdc, ax, ay, (cs >= 38) ? 4 : 3, COL_GREEN_GLOW, 0, 0);
        }
    }

    /* Maze Walls */
    int wall_w = (cs >= 55) ? 4 : (cs >= 32) ? 3 : 2;
    HPEN wall_pen = CreatePen(PS_SOLID, wall_w, COL_WALL);
    HPEN old_wp = (HPEN)SelectObject(hdc, wall_pen);

    for (int r = 0; r < g->rows; r++) {
        for (int c = 0; c < g->cols; c++) {
            int x = gx0 + c * cs;
            int y = gy0 + r * cs;
            if (g->walls[r][c] & WALL_TOP) {
                MoveToEx(hdc, x, y, NULL);
                LineTo(hdc, x + cs, y);
            }
            if (g->walls[r][c] & WALL_LEFT) {
                MoveToEx(hdc, x, y, NULL);
                LineTo(hdc, x, y + cs);
            }
            if (r == g->rows - 1 && (g->walls[r][c] & WALL_BOTTOM)) {
                MoveToEx(hdc, x, y + cs, NULL);
                LineTo(hdc, x + cs, y + cs);
            }
            if (c == g->cols - 1 && (g->walls[r][c] & WALL_RIGHT)) {
                MoveToEx(hdc, x + cs, y, NULL);
                LineTo(hdc, x + cs, y + cs);
            }
        }
    }
    SelectObject(hdc, old_wp);
    DeleteObject(wall_pen);

    /* Wall Editor Hover Highlight */
    if (g->edit_walls && app->hover_wall_valid) {
        int x = gx0 + app->hover_wall_c * cs;
        int y = gy0 + app->hover_wall_r * cs;
        bool has_w = (g->walls[app->hover_wall_r][app->hover_wall_c] & app->hover_wall_dir) != 0;
        HPEN hpen = CreatePen(PS_SOLID, wall_w + 2, has_w ? COL_RED : COL_CYAN);
        HPEN old_hp = (HPEN)SelectObject(hdc, hpen);
        if (app->hover_wall_dir == WALL_TOP) {
            MoveToEx(hdc, x + 2, y, NULL); LineTo(hdc, x + cs - 2, y);
        } else if (app->hover_wall_dir == WALL_BOTTOM) {
            MoveToEx(hdc, x + 2, y + cs, NULL); LineTo(hdc, x + cs - 2, y + cs);
        } else if (app->hover_wall_dir == WALL_LEFT) {
            MoveToEx(hdc, x, y + 2, NULL); LineTo(hdc, x, y + cs - 2);
        } else if (app->hover_wall_dir == WALL_RIGHT) {
            MoveToEx(hdc, x + cs, y + 2, NULL); LineTo(hdc, x + cs, y + cs - 2);
        }
        SelectObject(hdc, old_hp);
        DeleteObject(hpen);
    }

    /* Animated Spider */
    if (!g->impossible) {
        double dist_to_target = fabs(app->spider_x - g->spider.c) + fabs(app->spider_y - g->spider.r);
        draw_spider(hdc, app->spider_x, app->spider_y, cs,
                    app->face_dx, app->face_dy, app->anim_time, dist_to_target > 0.03);
    }

    /* Victory Particles */
    for (int i = 0; i < app->num_particles; i++) {
        if (app->particles[i].life > 0.0f) {
            int pr = (app->particles[i].life > 0.5f) ? 4 : 3;
            fill_circle(hdc, (int)app->particles[i].x, (int)app->particles[i].y,
                        pr, app->particles[i].color, 0, 0);
        }
    }

    /* ---------------- Right Sidebar Panel ---------------- */
    int side_w = 356;
    int sx = app->win_w - side_w - pad;
    RECT side_card = {sx, pad, app->win_w - pad, app->win_h - pad};
    fill_round_rect(hdc, side_card, 14, COL_CARD, COL_BORDER, 1);

    RECT side_hdr = {sx + 14, pad + 12, sx + side_w - 14, pad + 38};
    draw_text_rect(hdc, side_hdr, "CONTROLS & LIVE STACK", COL_TEXT, f_bold14, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    char timer_buf[32];
    snprintf(timer_buf, sizeof(timer_buf), "%.1fs", app->elapsed_sec);
    draw_text_rect(hdc, side_hdr, timer_buf, COL_CYAN, f_mono13, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    RECT div_line = {sx + 14, pad + 44, sx + side_w - 14, pad + 45};
    HBRUSH dbr = CreateSolidBrush(COL_BORDER);
    FillRect(hdc, &div_line, dbr);
    DeleteObject(dbr);

    /* Render Sidebar Buttons */
    for (int i = 0; i < app->num_buttons; i++) {
        UIButton *b = &app->buttons[i];
        if (b->id >= BTN_MODAL_REPLAY) continue; /* drawn in modal */

        bool hovered = (app->hover_btn == i) && b->enabled;
        COLORREF fill = COL_CARD_DARK;
        COLORREF border = hovered ? b->accent : COL_BORDER;
        COLORREF txt_col = b->enabled ? COL_TEXT : RGB(75, 85, 99);

        if (b->active) {
            fill = RGB(
                GetRValue(b->accent) / 5 + 12,
                GetGValue(b->accent) / 5 + 18,
                GetBValue(b->accent) / 5 + 28
            );
            border = b->accent;
            txt_col = b->accent;
        } else if (hovered) {
            fill = RGB(28, 41, 68);
        }

        fill_round_rect(hdc, b->rect, 8, fill, border, b->active ? 2 : 1);
        draw_text_rect(hdc, b->rect, b->label, txt_col, f_bold12, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    /* Action Log Banner */
    int cy_panel = pad + 214;
    int ix = sx + 14;
    int iw = side_w - 28;

    COLORREF act_col = g->solved ? COL_GREEN_GLOW :
                       (g->impossible || g->last_was_pop) ? COL_RED : COL_CYAN;
    COLORREF act_bg  = g->solved ? RGB(13, 46, 38) :
                       (g->impossible || g->last_was_pop) ? RGB(52, 20, 30) : RGB(15, 36, 56);
    RECT act_rect = {ix, cy_panel, ix + iw, cy_panel + 42};
    fill_round_rect(hdc, act_rect, 8, act_bg, act_col, 1);

    RECT act_txt = {ix + 10, cy_panel + 4, ix + iw - 10, cy_panel + 38};
    draw_text_rect(hdc, act_txt, g->last_action, act_col, f_bold12,
                   DT_LEFT | DT_VCENTER | DT_WORDBREAK);
    cy_panel += 52;

    /* 4-Tile Stats Row */
    int st_w = (iw - 18) / 4;
    const char *st_labels[4] = {"MOVES", "POPPED", "STACK", "BEST BFS"};
    char st_vals[4][16];
    snprintf(st_vals[0], 16, "%d", g->total_moves);
    snprintf(st_vals[1], 16, "%d", g->popped_count);
    snprintf(st_vals[2], 16, "%d", g->stack.top + 1);
    if (g->optimal_steps >= 0) {
        snprintf(st_vals[3], 16, "%d", g->optimal_steps);
    } else {
        snprintf(st_vals[3], 16, "N/A");
    }
    COLORREF st_cols[4] = {COL_TEXT, COL_RED, COL_GREEN_GLOW, COL_AMBER};

    for (int k = 0; k < 4; k++) {
        int tx = ix + k * (st_w + 6);
        RECT sr = {tx, cy_panel, tx + st_w, cy_panel + 52};
        fill_round_rect(hdc, sr, 8, COL_CARD_DARK, COL_BORDER, 1);

        RECT vr = {tx + 2, cy_panel + 6, tx + st_w - 2, cy_panel + 32};
        draw_text_rect(hdc, vr, st_vals[k], st_cols[k], f_stat, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        RECT lr = {tx + 2, cy_panel + 32, tx + st_w - 2, cy_panel + 48};
        draw_text_rect(hdc, lr, st_labels[k], COL_MUTED, f_sub, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    cy_panel += 64;

    /* Live Stack Container */
    RECT stack_box = {ix, cy_panel, ix + iw, app->win_h - pad - 14};
    fill_round_rect(hdc, stack_box, 10, COL_CARD_DARK, COL_BORDER, 1);

    RECT shdr = {ix + 12, cy_panel + 8, ix + iw - 12, cy_panel + 28};
    draw_text_rect(hdc, shdr, "STACK (TOP -> BOTTOM)", COL_MUTED, f_bold12, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    char cap_buf[32];
    snprintf(cap_buf, sizeof(cap_buf), "Max: %d", g->max_stack_size);
    draw_text_rect(hdc, shdr, cap_buf, COL_MUTED, f_sub, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    int list_top = cy_panel + 34;
    int list_bot = stack_box.bottom - 10;
    int avail_h = list_bot - list_top;

    if (stack_is_empty(&g->stack)) {
        RECT emp = {ix + 12, list_top, ix + iw - 12, list_bot};
        draw_text_rect(hdc, emp, "[ STACK IS EMPTY ]", COL_RED, f_mono13, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    } else {
        int item_h = 26;
        int gap = 4;
        int max_vis = avail_h / (item_h + gap);
        if (max_vis < 1) max_vis = 1;

        int total_items = g->stack.top + 1;
        if (app->stack_scroll > total_items - max_vis) {
            app->stack_scroll = total_items - max_vis;
        }
        if (app->stack_scroll < 0) {
            app->stack_scroll = 0;
        }

        int show_count = (total_items - app->stack_scroll < max_vis) ? (total_items - app->stack_scroll) : max_vis;
        bool has_more_below = (total_items - app->stack_scroll > max_vis);
        if (has_more_below && show_count > 1) {
            show_count--; /* Leave space for "+N below" line */
        }

        int iy = list_top;
        for (int s = 0; s < show_count; s++) {
            int idx = g->stack.top - app->stack_scroll - s;
            Cell c = g->stack.items[idx];

            bool is_top = (idx == g->stack.top);
            bool is_start = (idx == 0);
            COLORREF fcol = is_top ? RGB(20, 65, 52) : is_start ? RGB(14, 52, 72) : RGB(24, 36, 58);
            COLORREF bcol = is_top ? COL_GREEN_GLOW : is_start ? COL_CYAN : COL_BORDER;

            RECT fr = {ix + 10, iy, ix + iw - 10, iy + item_h};
            fill_round_rect(hdc, fr, 6, fcol, bcol, is_top ? 2 : 1);

            char line[64];
            const char *tag = is_top ? "TOP" : is_start ? "START A" : "";
            snprintf(line, sizeof(line), "#%-2d  Cell (%d, %d)", idx, c.r, c.c);

            RECT lt = {fr.left + 10, fr.top, fr.right - 10, fr.bottom};
            draw_text_rect(hdc, lt, line, COL_TEXT, f_mono13, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            if (tag[0] != '\0') {
                draw_text_rect(hdc, lt, tag, is_top ? COL_GREEN_GLOW : COL_CYAN,
                               f_bold12, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            }
            iy += item_h + gap;
        }

        if (has_more_below) {
            int rem = total_items - app->stack_scroll - show_count;
            char more_buf[64];
            snprintf(more_buf, sizeof(more_buf), "... %d more below (scroll with wheel) ...", rem);
            RECT mr = {ix + 10, iy, ix + iw - 10, list_bot};
            draw_text_rect(hdc, mr, more_buf, COL_MUTED, f_sub, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }

    /* ---------------- Victory / Game Over Modal ---------------- */
    if ((g->solved || g->impossible) && !app->modal_dismissed) {
        draw_dim_overlay(hdc, app->win_w, app->win_h, 130);

        int mcx = (app->maze_card_rect.left + app->maze_card_rect.right) / 2;
        int mcy = (app->maze_card_rect.top + app->maze_card_rect.bottom) / 2;
        int card_w = 360;
        int card_h = 250;
        RECT card = {mcx - card_w / 2, mcy - card_h / 2, mcx + card_w / 2, mcy + card_h / 2};

        COLORREF accent = g->solved ? COL_GREEN_GLOW : COL_RED;
        fill_round_rect(hdc, card, 14, COL_BG, accent, 2);

        RECT m_hdr = {card.left + 20, card.top + 18, card.right - 40, card.top + 50};
        draw_text_rect(hdc, m_hdr,
                       g->solved ? "SPIDER IS FREE!" : "NO EXIT PATH FOUND",
                       accent, f_title, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        char summary[256];
        if (g->solved) {
            snprintf(summary, sizeof(summary),
                     "Mode: %s\n"
                     "Total Moves: %d   |   Dead Ends Popped: %d\n"
                     "Final Path Length: %d steps   (Optimal BFS: %d)\n"
                     "Max Stack Depth: %d   |   Time: %.1fs",
                     (g->mode == MODE_PLAY) ? "Manual Play" : "DFS Backtracking",
                     g->total_moves, g->popped_count,
                     g->stack.top, g->optimal_steps,
                     g->max_stack_size, app->elapsed_sec);
        } else {
            snprintf(summary, sizeof(summary),
                     "The stack became empty after exploring all reachable cells.\n\n"
                     "Total Moves: %d   |   Dead Ends Popped: %d\n"
                     "Tip: Use Edit Walls or New Maze to open a path!",
                     g->total_moves, g->popped_count);
        }

        RECT m_body = {card.left + 24, card.top + 62, card.right - 24, card.bottom - 64};
        draw_text_rect(hdc, m_body, summary, COL_TEXT, f_sub, DT_LEFT | DT_TOP | DT_WORDBREAK);

        /* Draw Modal Buttons */
        for (int i = 0; i < app->num_buttons; i++) {
            UIButton *b = &app->buttons[i];
            if (b->id < BTN_MODAL_REPLAY) continue;
            bool hovered = (app->hover_btn == i);
            COLORREF bfill = (b->id == BTN_MODAL_NEW) ? RGB(15, 62, 48) :
                             (b->id == BTN_MODAL_REPLAY) ? RGB(22, 46, 84) : COL_CARD;
            if (hovered) {
                bfill = (b->id == BTN_MODAL_NEW) ? RGB(22, 86, 66) : RGB(32, 64, 114);
            }
            fill_round_rect(hdc, b->rect, 8, bfill, b->accent, 1);
            draw_text_rect(hdc, b->rect, b->label, COL_TEXT, f_bold12, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }

    DeleteObject(f_title);
    DeleteObject(f_sub);
    DeleteObject(f_bold14);
    DeleteObject(f_bold12);
    DeleteObject(f_mono13);
    DeleteObject(f_stat);
    DeleteObject(f_cell);
}

/* ---------------- Actions & Input Handling ---------------- */

static void sync_after_reset(AppState *app) {
    app->spider_x = app->game.spider.c;
    app->spider_y = app->game.spider.r;
    app->face_dx = 1.0;
    app->face_dy = 0.0;
    app->elapsed_sec = 0.0;
    app->modal_dismissed = false;
    app->prev_solved = false;
    app->num_particles = 0;
    app->stack_scroll = 0;
    app->last_dfs_tick = GetTickCount();
    compute_layout(app);
}

static void handle_button_click(AppState *app, ButtonId id) {
    GameState *g = &app->game;
    switch (id) {
        case BTN_MODE_PLAY:
            game_set_mode(g, MODE_PLAY);
            sync_after_reset(app);
            break;
        case BTN_MODE_AUTO:
            game_set_mode(g, MODE_AUTO);
            sync_after_reset(app);
            break;
        case BTN_MODE_STEP:
            game_set_mode(g, MODE_STEP);
            sync_after_reset(app);
            break;
        case BTN_PRESET_CLASSIC:
            game_init(g, PRESET_CLASSIC_5, g->mode, (unsigned int)GetTickCount());
            sync_after_reset(app);
            break;
        case BTN_PRESET_5:
            game_init(g, PRESET_RANDOM_5, g->mode, (unsigned int)GetTickCount() ^ 0xA5A5u);
            sync_after_reset(app);
            break;
        case BTN_PRESET_8:
            game_init(g, PRESET_RANDOM_8, g->mode, (unsigned int)GetTickCount() ^ 0x5A5Au);
            sync_after_reset(app);
            break;
        case BTN_PRESET_12:
            game_init(g, PRESET_RANDOM_12, g->mode, (unsigned int)GetTickCount() ^ 0x3C3Cu);
            sync_after_reset(app);
            break;
        case BTN_PRESET_15:
            game_init(g, PRESET_RANDOM_15, g->mode, (unsigned int)GetTickCount() ^ 0xF00Du);
            sync_after_reset(app);
            break;
        case BTN_NEW_MAZE:
        case BTN_MODAL_NEW: {
            LevelPreset next_p = (g->preset == PRESET_CLASSIC_5) ? PRESET_RANDOM_5 : g->preset;
            game_init(g, next_p, g->mode, (unsigned int)GetTickCount() + (unsigned int)rand());
            sync_after_reset(app);
            break;
        }
        case BTN_RESET:
        case BTN_MODAL_REPLAY:
            game_reset_run(g);
            sync_after_reset(app);
            break;
        case BTN_EDIT_WALLS:
            g->edit_walls = !g->edit_walls;
            if (g->edit_walls) {
                g->paused = true;
            }
            compute_layout(app);
            break;
        case BTN_CONTEXT_1:
            if (g->mode == MODE_PLAY) {
                game_undo_player(g);
            } else if (g->mode == MODE_AUTO) {
                g->paused = !g->paused;
                app->last_dfs_tick = GetTickCount();
            } else {
                game_step_dfs(g);
            }
            compute_layout(app);
            break;
        case BTN_CONTEXT_2:
            if (g->mode == MODE_PLAY) {
                game_compute_hint(g);
            } else if (g->mode == MODE_AUTO) {
                if (g->speed_ms >= 350) g->speed_ms = 200;
                else if (g->speed_ms >= 150) g->speed_ms = 75;
                else g->speed_ms = 420;
            } else {
                g->mode = MODE_AUTO;
                g->paused = false;
                app->last_dfs_tick = GetTickCount();
            }
            compute_layout(app);
            break;
        case BTN_MODAL_CLOSE:
            app->modal_dismissed = true;
            compute_layout(app);
            break;
        default:
            break;
    }
}

static bool hit_test_wall(AppState *app, int mx, int my, int *out_r, int *out_c, unsigned char *out_dir) {
    int cs = app->cell_size;
    int gw = cs * app->game.cols;
    int gh = cs * app->game.rows;
    int lx = mx - app->grid_x0;
    int ly = my - app->grid_y0;
    if (lx < 0 || ly < 0 || lx >= gw || ly >= gh) {
        return false;
    }

    int c = lx / cs;
    int r = ly / cs;
    int dx = lx % cs;
    int dy = ly % cs;
    int thresh = (cs / 4 > 8) ? 8 : cs / 4;

    int d_top = dy;
    int d_bot = cs - dy;
    int d_left = dx;
    int d_right = cs - dx;

    int min_d = d_top;
    unsigned char dir = WALL_TOP;
    if (d_bot < min_d)   { min_d = d_bot;   dir = WALL_BOTTOM; }
    if (d_left < min_d)  { min_d = d_left;  dir = WALL_LEFT; }
    if (d_right < min_d) { min_d = d_right; dir = WALL_RIGHT; }

    if (min_d > thresh) return false;
    if (dir == WALL_TOP && r == 0) return false;
    if (dir == WALL_BOTTOM && r == app->game.rows - 1) return false;
    if (dir == WALL_LEFT && c == 0) return false;
    if (dir == WALL_RIGHT && c == app->game.cols - 1) return false;

    *out_r = r;
    *out_c = c;
    *out_dir = dir;
    return true;
}

static void try_player_move(AppState *app, int dr, int dc) {
    Cell prev = app->game.spider;
    if (game_move_player(&app->game, dr, dc)) {
        int ddc = app->game.spider.c - prev.c;
        int ddr = app->game.spider.r - prev.r;
        if (ddc != 0 || ddr != 0) {
            app->face_dx = ddc;
            app->face_dy = ddr;
        }
        app->stack_scroll = 0;
        compute_layout(app);
    }
}

static void handle_maze_click(AppState *app, int mx, int my) {
    GameState *g = &app->game;
    if (g->edit_walls) {
        int wr, wc;
        unsigned char wdir;
        if (hit_test_wall(app, mx, my, &wr, &wc, &wdir)) {
            game_toggle_wall(g, wr, wc, wdir);
            sync_after_reset(app);
        }
        return;
    }

    if (g->mode != MODE_PLAY || g->solved || g->impossible) {
        return;
    }

    int cs = app->cell_size;
    int lx = mx - app->grid_x0;
    int ly = my - app->grid_y0;
    if (lx < 0 || ly < 0) return;
    int c = lx / cs;
    int r = ly / cs;
    if (r < 0 || r >= g->rows || c < 0 || c >= g->cols) return;

    int dr = r - g->spider.r;
    int dc = c - g->spider.c;
    if (abs(dr) + abs(dc) == 1) {
        try_player_move(app, dr, dc);
    } else if (dr == 0 && dc != 0) {
        int step = (dc > 0) ? 1 : -1;
        for (int s = 0; s < abs(dc); s++) {
            if (!game_move_player(g, 0, step)) break;
            app->face_dx = step;
            app->face_dy = 0.0;
        }
        compute_layout(app);
    } else if (dc == 0 && dr != 0) {
        int step = (dr > 0) ? 1 : -1;
        for (int s = 0; s < abs(dr); s++) {
            if (!game_move_player(g, step, 0)) break;
            app->face_dx = 0.0;
            app->face_dy = step;
        }
        compute_layout(app);
    }
}

/* ---------------- Window Procedure ---------------- */

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            SetTimer(hwnd, 1, 16, NULL);
            return 0;

        case WM_SIZE:
            g_app.win_w = LOWORD(lp);
            g_app.win_h = HIWORD(lp);
            if (g_app.win_w > 0 && g_app.win_h > 0) {
                compute_layout(&g_app);
            }
            return 0;

        case WM_GETMINMAXINFO: {
            MINMAXINFO *mmi = (MINMAXINFO *)lp;
            mmi->ptMinTrackSize.x = 960;
            mmi->ptMinTrackSize.y = 650;
            return 0;
        }

        case WM_TIMER: {
            DWORD now = GetTickCount();
            double dt = (now - g_app.last_tick) / 1000.0;
            if (dt > 0.1) dt = 0.1;
            g_app.last_tick = now;
            g_app.anim_time += dt;

            GameState *g = &g_app.game;
            if (!g->solved && !g->impossible && !g->paused && !g->edit_walls) {
                if (g->mode == MODE_AUTO || g->total_moves > 0) {
                    g_app.elapsed_sec += dt;
                }
            }

            /* Auto-DFS step timer */
            if (g->mode == MODE_AUTO && !g->paused && !g->edit_walls && !g->solved && !g->impossible) {
                if ((int)(now - g_app.last_dfs_tick) >= g->speed_ms) {
                    Cell prev = g->spider;
                    game_step_dfs(g);
                    int ddc = g->spider.c - prev.c;
                    int ddr = g->spider.r - prev.r;
                    if (ddc != 0 || ddr != 0) {
                        g_app.face_dx = ddc;
                        g_app.face_dy = ddr;
                    }
                    g_app.last_dfs_tick = now;
                    g_app.stack_scroll = 0;
                    compute_layout(&g_app);
                }
            }

            /* Trigger victory particles on transition */
            if (g->solved && !g_app.prev_solved) {
                g_app.prev_solved = true;
                spawn_victory_particles(&g_app);
                compute_layout(&g_app);
            }
            update_particles(&g_app, dt);

            /* Smooth spider interpolation */
            double lerp_f = 1.0 - exp(-18.0 * dt);
            g_app.spider_x += (g->spider.c - g_app.spider_x) * lerp_f;
            g_app.spider_y += (g->spider.r - g_app.spider_y) * lerp_f;

            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        case WM_MOUSEMOVE: {
            int mx = (short)LOWORD(lp);
            int my = (short)HIWORD(lp);
            POINT pt = {mx, my};

            g_app.hover_btn = -1;
            for (int i = g_app.num_buttons - 1; i >= 0; i--) {
                if (PtInRect(&g_app.buttons[i].rect, pt)) {
                    g_app.hover_btn = i;
                    break;
                }
            }

            if (g_app.game.edit_walls) {
                g_app.hover_wall_valid = hit_test_wall(&g_app, mx, my,
                    &g_app.hover_wall_r, &g_app.hover_wall_c, &g_app.hover_wall_dir);
            } else {
                g_app.hover_wall_valid = false;
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            int mx = (short)LOWORD(lp);
            int my = (short)HIWORD(lp);
            POINT pt = {mx, my};

            /* Check modal buttons first if modal visible */
            bool modal_up = (g_app.game.solved || g_app.game.impossible) && !g_app.modal_dismissed;
            for (int i = g_app.num_buttons - 1; i >= 0; i--) {
                UIButton *b = &g_app.buttons[i];
                if (modal_up && b->id < BTN_MODAL_REPLAY) continue;
                if (b->enabled && PtInRect(&b->rect, pt)) {
                    handle_button_click(&g_app, b->id);
                    return 0;
                }
            }

            if (!modal_up) {
                handle_maze_click(&g_app, mx, my);
            }
            return 0;
        }

        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            if (delta > 0) g_app.stack_scroll--;
            else if (delta < 0) g_app.stack_scroll++;
            if (g_app.stack_scroll < 0) g_app.stack_scroll = 0;
            return 0;
        }

        case WM_KEYDOWN: {
            GameState *g = &g_app.game;
            switch (wp) {
                case 'W':
                case VK_UP:
                    if (g->mode == MODE_PLAY) try_player_move(&g_app, -1, 0);
                    break;
                case 'S':
                case VK_DOWN:
                    if (g->mode == MODE_PLAY) try_player_move(&g_app, 1, 0);
                    break;
                case 'A':
                case VK_LEFT:
                    if (g->mode == MODE_PLAY) try_player_move(&g_app, 0, -1);
                    break;
                case 'D':
                case VK_RIGHT:
                    if (g->mode == MODE_PLAY) try_player_move(&g_app, 0, 1);
                    break;
                case 'Z':
                case VK_BACK:
                    if (g->mode == MODE_PLAY) {
                        Cell prev = g->spider;
                        if (game_undo_player(g)) {
                            g_app.face_dx = g->spider.c - prev.c;
                            g_app.face_dy = g->spider.r - prev.r;
                            compute_layout(&g_app);
                        }
                    }
                    break;
                case 'H':
                    if (g->mode == MODE_PLAY) {
                        game_compute_hint(g);
                        compute_layout(&g_app);
                    }
                    break;
                case VK_SPACE:
                case VK_RETURN:
                    if (g->mode == MODE_STEP && !g->edit_walls) {
                        Cell prev = g->spider;
                        game_step_dfs(g);
                        int ddc = g->spider.c - prev.c;
                        int ddr = g->spider.r - prev.r;
                        if (ddc != 0 || ddr != 0) {
                            g_app.face_dx = ddc;
                            g_app.face_dy = ddr;
                        }
                        compute_layout(&g_app);
                    } else if (g->mode == MODE_AUTO) {
                        g->paused = !g->paused;
                        g_app.last_dfs_tick = GetTickCount();
                        compute_layout(&g_app);
                    }
                    break;
                case 'R':
                    handle_button_click(&g_app, BTN_RESET);
                    break;
                case 'N':
                    handle_button_click(&g_app, BTN_NEW_MAZE);
                    break;
                case 'E':
                    handle_button_click(&g_app, BTN_EDIT_WALLS);
                    break;
                case VK_ESCAPE:
                    if ((g->solved || g->impossible) && !g_app.modal_dismissed) {
                        g_app.modal_dismissed = true;
                        compute_layout(&g_app);
                    }
                    break;
            }
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (g_app.win_w > 0 && g_app.win_h > 0) {
                HDC mem = CreateCompatibleDC(hdc);
                HBITMAP bmp = CreateCompatibleBitmap(hdc, g_app.win_w, g_app.win_h);
                HBITMAP old_bmp = (HBITMAP)SelectObject(mem, bmp);

                render_app(mem, &g_app);
                BitBlt(hdc, 0, 0, g_app.win_w, g_app.win_h, mem, 0, 0, SRCCOPY);

                SelectObject(mem, old_bmp);
                DeleteObject(bmp);
                DeleteDC(mem);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_DESTROY:
            KillTimer(hwnd, 1);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow) {
    (void)hPrev;
    (void)lpCmd;

    /* Enable crisp high-DPI rendering if available */
    HMODULE u32 = GetModuleHandleA("user32.dll");
    if (u32) {
        typedef BOOL(WINAPI *DpiFn)(void);
        DpiFn set_dpi = (DpiFn)(void *)GetProcAddress(u32, "SetProcessDPIAware");
        if (set_dpi) set_dpi();
    }

    srand((unsigned int)GetTickCount());
    memset(&g_app, 0, sizeof(g_app));
    g_app.hover_btn = -1;
    g_app.win_w = 1140;
    g_app.win_h = 760;
    g_app.last_tick = GetTickCount();

    game_init(&g_app.game, PRESET_CLASSIC_5, MODE_PLAY, (unsigned int)GetTickCount());
    g_app.game.speed_ms = 200;
    sync_after_reset(&g_app);

    WNDCLASSEXA wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.hIcon = LoadIconA(NULL, IDI_APPLICATION);
    wc.lpszClassName = "FreedoxWindowClass";

    if (!RegisterClassExA(&wc)) {
        return 1;
    }

    int scr_w = GetSystemMetrics(SM_CXSCREEN);
    int scr_h = GetSystemMetrics(SM_CYSCREEN);
    RECT wr = {0, 0, g_app.win_w, g_app.win_h};
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    int w_total = wr.right - wr.left;
    int h_total = wr.bottom - wr.top;
    int wx = (scr_w - w_total) / 2;
    int wy = (scr_h - h_total) / 2;
    if (wx < 0) wx = 20;
    if (wy < 0) wy = 20;

    HWND hwnd = CreateWindowExA(
        0, wc.lpszClassName,
        "FREEDOX - Free the Spider | Stack & DFS Backtracking",
        WS_OVERLAPPEDWINDOW,
        wx, wy, w_total, h_total,
        NULL, NULL, hInst, NULL
    );
    if (!hwnd) {
        return 1;
    }
    g_app.hwnd = hwnd;

    ShowWindow(hwnd, nShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    return (int)msg.wParam;
}

#endif /* !FREEDOX_CLI */
#endif /* _WIN32 */

#if !defined(_WIN32) || defined(FREEDOX_CLI)

/* ---------------- Portable Terminal Fallback ---------------- */

#ifdef _WIN32
#include <windows.h>
static void sleep_ms(int ms) { Sleep((DWORD)ms); }
static void enable_ansi_windows(void) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut != INVALID_HANDLE_VALUE) {
        DWORD dwMode = 0;
        if (GetConsoleMode(hOut, &dwMode)) {
            SetConsoleMode(hOut, dwMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
    }
}
#else
#define _POSIX_C_SOURCE 199309L
#include <time.h>
static void sleep_ms(int ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}
static void enable_ansi_windows(void) {}
#endif

#define ANSI_RESET   "\033[0m"
#define ANSI_BOLD    "\033[1m"
#define ANSI_RED     "\033[31m"
#define ANSI_GREEN   "\033[32m"
#define ANSI_YELLOW  "\033[33m"
#define ANSI_BLUE    "\033[34m"
#define ANSI_CYAN    "\033[36m"
#define ANSI_BG_RED  "\033[41m"
#define ANSI_BG_GRN  "\033[42m"
#define ANSI_BG_YEL  "\033[43m"

static void render_cli(const GameState *g) {
    printf("\033[2J\033[H");
    printf(ANSI_BOLD ANSI_YELLOW "=== FREEDOX: FREE THE SPIDER (Stack / DFS Backtracking) ===\n" ANSI_RESET);
    printf("Action: %s\n\n", g->last_action);
    for (int r = 0; r < g->rows; r++) {
        for (int c = 0; c < g->cols; c++) {
            printf("+%s", (g->walls[r][c] & WALL_TOP) ? "---" : "   ");
        }
        printf("+\n");
        for (int c = 0; c < g->cols; c++) {
            printf("%s", (g->walls[r][c] & WALL_LEFT) ? "|" : " ");
            if (g->spider.r == r && g->spider.c == c && !g->solved) {
                printf(ANSI_BOLD ANSI_BG_YEL "\033[30mSP " ANSI_RESET);
            } else if (g->exit_cell.r == r && g->exit_cell.c == c) {
                printf(ANSI_BOLD ANSI_BG_GRN "\033[30m B " ANSI_RESET);
            } else if (g->start.r == r && g->start.c == c) {
                printf(ANSI_BOLD ANSI_CYAN " A " ANSI_RESET);
            } else if (g->dead_end[r][c]) {
                printf(ANSI_BOLD ANSI_BG_RED "\033[97m X " ANSI_RESET);
            } else if (stack_contains(&g->stack, r, c)) {
                printf(ANSI_BOLD ANSI_GREEN " * " ANSI_RESET);
            } else if (g->visited[r][c]) {
                printf(ANSI_BLUE " . " ANSI_RESET);
            } else {
                printf("   ");
            }
        }
        printf("%s\n", (g->walls[r][g->cols - 1] & WALL_RIGHT) ? "|" : " ");
    }
    for (int c = 0; c < g->cols; c++) {
        printf("+%s", (g->walls[g->rows - 1][c] & WALL_BOTTOM) ? "---" : "   ");
    }
    printf("+\n\nMoves: %d | Popped: %d | Stack Size: %d\n",
           g->total_moves, g->popped_count, g->stack.top + 1);
}

int main(void) {
    enable_ansi_windows();
    GameState game;
    game_init(&game, PRESET_CLASSIC_5, MODE_AUTO, (unsigned int)time(NULL));

    int mode = 1;
    printf("Choose mode (1=Auto, 2=Step): ");
    if (scanf("%d", &mode) != 1) mode = 1;
    int ch;
    while ((ch = getchar()) != '\n' && ch != EOF) {}

    render_cli(&game);
    while (!game.solved && !game.impossible) {
        if (mode == 2) {
            printf("Press Enter...");
            getchar();
        } else {
            sleep_ms(300);
        }
        game_step_dfs(&game);
        render_cli(&game);
    }
    printf(game.solved ? "\nSUCCESS! Spider is FREE!\n" : "\nNO PATH FOUND!\n");
    return 0;
}

#endif
