#include "freedox.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------- Stack Operations ---------------- */

void stack_init(Stack *s) {
    s->top = -1;
}

bool stack_is_empty(const Stack *s) {
    return s->top < 0;
}

bool stack_is_full(const Stack *s) {
    return s->top >= MAX_STACK - 1;
}

bool stack_push(Stack *s, Cell cell) {
    if (stack_is_full(s)) {
        return false;
    }
    s->items[++(s->top)] = cell;
    return true;
}

bool stack_pop(Stack *s, Cell *out) {
    if (stack_is_empty(s)) {
        return false;
    }
    if (out != NULL) {
        *out = s->items[s->top];
    }
    (s->top)--;
    return true;
}

Cell stack_peek(const Stack *s) {
    return s->items[s->top];
}

bool stack_contains(const Stack *s, int r, int c) {
    for (int i = 0; i <= s->top; i++) {
        if (s->items[i].r == r && s->items[i].c == c) {
            return true;
        }
    }
    return false;
}

/* ---------------- Internal Helpers ---------------- */

static unsigned int xorshift32(unsigned int *state) {
    unsigned int x = *state;
    if (x == 0) {
        x = 0x6D2B79F5u;
    }
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static void carve_passage(GameState *g, int r1, int c1, unsigned char w1,
                          int r2, int c2, unsigned char w2) {
    g->walls[r1][c1] = (unsigned char)(g->walls[r1][c1] & ~w1);
    g->walls[r2][c2] = (unsigned char)(g->walls[r2][c2] & ~w2);
}

static bool has_wall_dir(const GameState *g, int r, int c, int dr, int dc) {
    int nr = r + dr;
    int nc = c + dc;
    if (nr < 0 || nr >= g->rows || nc < 0 || nc >= g->cols) {
        return true;
    }
    if (dr == -1 && (g->walls[r][c] & WALL_TOP))    return true;
    if (dr ==  1 && (g->walls[r][c] & WALL_BOTTOM)) return true;
    if (dc == -1 && (g->walls[r][c] & WALL_LEFT))   return true;
    if (dc ==  1 && (g->walls[r][c] & WALL_RIGHT))  return true;
    return false;
}

static void build_classic_maze(GameState *g) {
    g->rows = 5;
    g->cols = 5;
    for (int r = 0; r < g->rows; r++) {
        for (int c = 0; c < g->cols; c++) {
            g->walls[r][c] = WALL_TOP | WALL_RIGHT | WALL_BOTTOM | WALL_LEFT;
        }
    }

    /* Row 0 corridors */
    carve_passage(g, 0, 0, WALL_RIGHT,  0, 1, WALL_LEFT);
    carve_passage(g, 0, 1, WALL_BOTTOM, 1, 1, WALL_TOP);
    carve_passage(g, 0, 2, WALL_RIGHT,  0, 3, WALL_LEFT);
    carve_passage(g, 0, 3, WALL_RIGHT,  0, 4, WALL_LEFT);
    carve_passage(g, 0, 4, WALL_BOTTOM, 1, 4, WALL_TOP);

    /* Row 1 corridors & dead-end branch at (1,0) */
    carve_passage(g, 1, 0, WALL_BOTTOM, 2, 0, WALL_TOP);
    carve_passage(g, 1, 1, WALL_RIGHT,  1, 2, WALL_LEFT);
    carve_passage(g, 1, 2, WALL_BOTTOM, 2, 2, WALL_TOP);
    carve_passage(g, 1, 3, WALL_RIGHT,  1, 4, WALL_LEFT);

    /* Row 2 corridors */
    carve_passage(g, 2, 0, WALL_RIGHT,  2, 1, WALL_LEFT);
    carve_passage(g, 2, 1, WALL_BOTTOM, 3, 1, WALL_TOP);
    carve_passage(g, 2, 2, WALL_RIGHT,  2, 3, WALL_LEFT);
    carve_passage(g, 2, 3, WALL_BOTTOM, 3, 3, WALL_TOP);

    /* Row 3 corridors */
    carve_passage(g, 3, 0, WALL_BOTTOM, 4, 0, WALL_TOP);
    carve_passage(g, 3, 1, WALL_RIGHT,  3, 2, WALL_LEFT);
    carve_passage(g, 3, 3, WALL_RIGHT,  3, 4, WALL_LEFT);
    carve_passage(g, 3, 4, WALL_BOTTOM, 4, 4, WALL_TOP);

    /* Row 4 corridors to exit B at (4,4) */
    carve_passage(g, 4, 0, WALL_RIGHT,  4, 1, WALL_LEFT);
    carve_passage(g, 4, 1, WALL_RIGHT,  4, 2, WALL_LEFT);
    carve_passage(g, 4, 2, WALL_RIGHT,  4, 3, WALL_LEFT);
    carve_passage(g, 4, 3, WALL_RIGHT,  4, 4, WALL_LEFT);
}

static void build_random_maze(GameState *g, int rows, int cols, unsigned int seed) {
    g->rows = rows;
    g->cols = cols;

    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            g->walls[r][c] = WALL_TOP | WALL_RIGHT | WALL_BOTTOM | WALL_LEFT;
        }
    }

    bool gen_vis[MAX_ROWS][MAX_COLS];
    memset(gen_vis, 0, sizeof(gen_vis));

    Stack gen_stack;
    stack_init(&gen_stack);
    Cell cur = {0, 0};
    gen_vis[0][0] = true;
    stack_push(&gen_stack, cur);

    const int dr[4] = {-1, 0, 1, 0};
    const int dc[4] = {0, 1, 0, -1};
    const unsigned char w_cur[4] = {WALL_TOP, WALL_RIGHT, WALL_BOTTOM, WALL_LEFT};
    const unsigned char w_nxt[4] = {WALL_BOTTOM, WALL_LEFT, WALL_TOP, WALL_RIGHT};

    unsigned int rng = seed ? seed : 12345u;

    while (!stack_is_empty(&gen_stack)) {
        cur = stack_peek(&gen_stack);
        int choices[4];
        int n_choices = 0;

        for (int d = 0; d < 4; d++) {
            int nr = cur.r + dr[d];
            int nc = cur.c + dc[d];
            if (nr >= 0 && nr < rows && nc >= 0 && nc < cols && !gen_vis[nr][nc]) {
                choices[n_choices++] = d;
            }
        }

        if (n_choices > 0) {
            int pick = choices[xorshift32(&rng) % (unsigned int)n_choices];
            int nr = cur.r + dr[pick];
            int nc = cur.c + dc[pick];
            carve_passage(g, cur.r, cur.c, w_cur[pick], nr, nc, w_nxt[pick]);
            gen_vis[nr][nc] = true;
            stack_push(&gen_stack, (Cell){nr, nc});
        } else {
            stack_pop(&gen_stack, NULL);
        }
    }
}

/* ---------------- BFS Optimal Path & Hint ---------------- */

int game_compute_optimal_steps(const GameState *g) {
    int dist[MAX_ROWS][MAX_COLS];
    Cell queue[MAX_ROWS * MAX_COLS];

    for (int r = 0; r < g->rows; r++) {
        for (int c = 0; c < g->cols; c++) {
            dist[r][c] = -1;
        }
    }

    int head = 0, tail = 0;
    queue[tail++] = g->start;
    dist[g->start.r][g->start.c] = 0;

    const int dr[4] = {-1, 0, 1, 0};
    const int dc[4] = {0, 1, 0, -1};

    while (head < tail) {
        Cell cur = queue[head++];
        if (cur.r == g->exit_cell.r && cur.c == g->exit_cell.c) {
            return dist[cur.r][cur.c];
        }
        for (int d = 0; d < 4; d++) {
            if (has_wall_dir(g, cur.r, cur.c, dr[d], dc[d])) {
                continue;
            }
            int nr = cur.r + dr[d];
            int nc = cur.c + dc[d];
            if (dist[nr][nc] == -1) {
                dist[nr][nc] = dist[cur.r][cur.c] + 1;
                queue[tail++] = (Cell){nr, nc};
            }
        }
    }
    return -1;
}

bool game_compute_hint(GameState *g) {
    if (g->solved || g->impossible) {
        return false;
    }

    /* Run BFS backwards from exit_cell to spider to find shortest next step */
    int dist[MAX_ROWS][MAX_COLS];
    Cell queue[MAX_ROWS * MAX_COLS];

    for (int r = 0; r < g->rows; r++) {
        for (int c = 0; c < g->cols; c++) {
            dist[r][c] = -1;
        }
    }

    int head = 0, tail = 0;
    queue[tail++] = g->exit_cell;
    dist[g->exit_cell.r][g->exit_cell.c] = 0;

    const int dr[4] = {-1, 0, 1, 0};
    const int dc[4] = {0, 1, 0, -1};

    while (head < tail) {
        Cell cur = queue[head++];
        for (int d = 0; d < 4; d++) {
            if (has_wall_dir(g, cur.r, cur.c, dr[d], dc[d])) {
                continue;
            }
            int nr = cur.r + dr[d];
            int nc = cur.c + dc[d];
            if (dist[nr][nc] == -1) {
                dist[nr][nc] = dist[cur.r][cur.c] + 1;
                queue[tail++] = (Cell){nr, nc};
            }
        }
    }

    int best_d = dist[g->spider.r][g->spider.c];
    if (best_d <= 0) {
        g->show_hint = false;
        snprintf(g->last_action, sizeof(g->last_action),
                 "No path from (%d,%d) to Exit B!", g->spider.r, g->spider.c);
        g->last_was_pop = true;
        return false;
    }

    for (int d = 0; d < 4; d++) {
        if (has_wall_dir(g, g->spider.r, g->spider.c, dr[d], dc[d])) {
            continue;
        }
        int nr = g->spider.r + dr[d];
        int nc = g->spider.c + dc[d];
        if (dist[nr][nc] == best_d - 1) {
            g->show_hint = true;
            g->hint_cell = (Cell){nr, nc};
            snprintf(g->last_action, sizeof(g->last_action),
                     "HINT: Move to (%d,%d) (%d steps left)", nr, nc, best_d);
            g->last_was_pop = false;
            return true;
        }
    }
    return false;
}

/* ---------------- Lifecycle ---------------- */

void game_reset_run(GameState *g) {
    memset(g->visited, 0, sizeof(g->visited));
    memset(g->dead_end, 0, sizeof(g->dead_end));

    g->start = (Cell){0, 0};
    g->exit_cell = (Cell){g->rows - 1, g->cols - 1};
    g->spider = g->start;

    stack_init(&g->stack);
    stack_push(&g->stack, g->start);
    g->visited[g->start.r][g->start.c] = true;

    g->total_moves = 0;
    g->popped_count = 0;
    g->max_stack_size = 1;
    g->optimal_steps = game_compute_optimal_steps(g);

    g->solved = false;
    g->impossible = false;
    g->show_hint = false;
    g->last_was_pop = false;
    g->paused = (g->mode == MODE_AUTO) ? false : g->paused;

    snprintf(g->last_action, sizeof(g->last_action),
             "PUSH Start A (%d,%d) onto stack", g->start.r, g->start.c);
}

void game_init(GameState *g, LevelPreset preset, GameMode mode, unsigned int seed) {
    int prev_speed = (g->speed_ms > 0) ? g->speed_ms : 200;
    memset(g, 0, sizeof(*g));
    g->preset = preset;
    g->mode = mode;
    g->speed_ms = prev_speed;
    g->seed = seed;

    switch (preset) {
        case PRESET_CLASSIC_5:
            build_classic_maze(g);
            break;
        case PRESET_RANDOM_5:
            build_random_maze(g, 5, 5, seed);
            break;
        case PRESET_RANDOM_8:
            build_random_maze(g, 8, 8, seed);
            break;
        case PRESET_RANDOM_12:
            build_random_maze(g, 12, 12, seed);
            break;
        case PRESET_RANDOM_15:
            build_random_maze(g, 15, 15, seed);
            break;
        default:
            build_classic_maze(g);
            break;
    }

    game_reset_run(g);
}

void game_set_mode(GameState *g, GameMode mode) {
    g->mode = mode;
    g->paused = false;
    g->edit_walls = false;
    game_reset_run(g);
}

/* ---------------- DFS Step ---------------- */

static bool can_dfs_step(const GameState *g, int r, int c, int dr, int dc) {
    if (has_wall_dir(g, r, c, dr, dc)) {
        return false;
    }
    int nr = r + dr;
    int nc = c + dc;
    if (g->visited[nr][nc] || g->dead_end[nr][nc]) {
        return false;
    }
    return true;
}

void game_step_dfs(GameState *g) {
    if (g->solved || g->impossible) {
        return;
    }

    if (stack_is_empty(&g->stack)) {
        g->impossible = true;
        g->last_was_pop = true;
        snprintf(g->last_action, sizeof(g->last_action),
                 "Stack empty! No path from A to B.");
        return;
    }

    Cell curr = stack_peek(&g->stack);

    if (curr.r == g->exit_cell.r && curr.c == g->exit_cell.c) {
        g->solved = true;
        g->spider = curr;
        g->last_was_pop = false;
        snprintf(g->last_action, sizeof(g->last_action),
                 "Reached Exit B (%d,%d)! Spider is FREE!", curr.r, curr.c);
        return;
    }

    /* Neighbor priority: Right, Down, Left, Up */
    const int dr[4] = {0, 1, 0, -1};
    const int dc[4] = {1, 0, -1, 0};

    bool found_next = false;
    Cell next = {0, 0};

    for (int i = 0; i < 4; i++) {
        if (can_dfs_step(g, curr.r, curr.c, dr[i], dc[i])) {
            next.r = curr.r + dr[i];
            next.c = curr.c + dc[i];
            found_next = true;
            break;
        }
    }

    if (found_next) {
        g->visited[next.r][next.c] = true;
        stack_push(&g->stack, next);
        if (g->stack.top + 1 > g->max_stack_size) {
            g->max_stack_size = g->stack.top + 1;
        }
        g->spider = next;
        g->total_moves++;
        g->last_was_pop = false;

        if (next.r == g->exit_cell.r && next.c == g->exit_cell.c) {
            g->solved = true;
            snprintf(g->last_action, sizeof(g->last_action),
                     "PUSH Exit B (%d,%d)! Spider is FREE!", next.r, next.c);
        } else {
            snprintf(g->last_action, sizeof(g->last_action),
                     "PUSH (%d,%d) -> Move forward", next.r, next.c);
        }
    } else {
        /* Dead end: POP current cell and backtrack */
        Cell popped;
        stack_pop(&g->stack, &popped);
        g->dead_end[popped.r][popped.c] = true;
        g->popped_count++;
        g->total_moves++;
        g->last_was_pop = true;

        if (!stack_is_empty(&g->stack)) {
            g->spider = stack_peek(&g->stack);
            snprintf(g->last_action, sizeof(g->last_action),
                     "POP (%d,%d) [Dead End] -> Backtrack to (%d,%d)",
                     popped.r, popped.c, g->spider.r, g->spider.c);
        } else {
            g->impossible = true;
            snprintf(g->last_action, sizeof(g->last_action),
                     "POP (%d,%d) [Dead End] -> Stack empty!", popped.r, popped.c);
        }
    }
}

/* ---------------- Manual Play Controls ---------------- */

bool game_move_player(GameState *g, int dr, int dc) {
    if (g->solved || g->impossible || g->edit_walls) {
        return false;
    }
    if (dr == 0 && dc == 0) {
        return false;
    }
    if (has_wall_dir(g, g->spider.r, g->spider.c, dr, dc)) {
        snprintf(g->last_action, sizeof(g->last_action),
                 "Blocked! Wall between (%d,%d) and (%d,%d)",
                 g->spider.r, g->spider.c, g->spider.r + dr, g->spider.c + dc);
        g->last_was_pop = true;
        return false;
    }

    int nr = g->spider.r + dr;
    int nc = g->spider.c + dc;
    g->show_hint = false;

    /* Check if stepping directly back to previous cell on stack -> POP (backtrack) */
    if (g->stack.top >= 1) {
        Cell prev = g->stack.items[g->stack.top - 1];
        if (prev.r == nr && prev.c == nc) {
            Cell popped;
            stack_pop(&g->stack, &popped);
            g->dead_end[popped.r][popped.c] = true;
            g->popped_count++;
            g->total_moves++;
            g->spider = prev;
            g->last_was_pop = true;
            snprintf(g->last_action, sizeof(g->last_action),
                     "POP (%d,%d) -> Backtrack to (%d,%d)",
                     popped.r, popped.c, prev.r, prev.c);
            return true;
        }
    }

    /* If cell is already deeper on stack (loop in edited maze), unwind stack to it */
    for (int i = 0; i < g->stack.top; i++) {
        if (g->stack.items[i].r == nr && g->stack.items[i].c == nc) {
            while (g->stack.top > i) {
                Cell popped;
                stack_pop(&g->stack, &popped);
                g->dead_end[popped.r][popped.c] = true;
                g->popped_count++;
            }
            g->total_moves++;
            g->spider = g->stack.items[i];
            g->last_was_pop = true;
            snprintf(g->last_action, sizeof(g->last_action),
                     "Unwound loop to (%d,%d)", nr, nc);
            return true;
        }
    }

    /* Forward move: PUSH onto stack */
    Cell next = {nr, nc};
    if (!stack_push(&g->stack, next)) {
        return false;
    }
    if (g->stack.top + 1 > g->max_stack_size) {
        g->max_stack_size = g->stack.top + 1;
    }
    g->visited[nr][nc] = true;
    g->dead_end[nr][nc] = false;
    g->spider = next;
    g->total_moves++;
    g->last_was_pop = false;

    if (nr == g->exit_cell.r && nc == g->exit_cell.c) {
        g->solved = true;
        snprintf(g->last_action, sizeof(g->last_action),
                 "PUSH Exit B (%d,%d)! Spider is FREE!", nr, nc);
    } else {
        snprintf(g->last_action, sizeof(g->last_action),
                 "PUSH (%d,%d) -> Moved forward", nr, nc);
    }
    return true;
}

bool game_undo_player(GameState *g) {
    if (g->solved || g->impossible || g->stack.top <= 0) {
        return false;
    }
    Cell popped;
    stack_pop(&g->stack, &popped);
    g->dead_end[popped.r][popped.c] = true;
    g->popped_count++;
    g->total_moves++;
    g->spider = stack_peek(&g->stack);
    g->show_hint = false;
    g->last_was_pop = true;
    snprintf(g->last_action, sizeof(g->last_action),
             "POP (%d,%d) -> Backtrack to (%d,%d)",
             popped.r, popped.c, g->spider.r, g->spider.c);
    return true;
}

/* ---------------- Wall Editor ---------------- */

void game_toggle_wall(GameState *g, int r, int c, unsigned char dir) {
    if (r < 0 || r >= g->rows || c < 0 || c >= g->cols) {
        return;
    }
    int nr = r, nc = c;
    unsigned char opp = 0;

    if (dir == WALL_TOP) {
        nr = r - 1; opp = WALL_BOTTOM;
    } else if (dir == WALL_BOTTOM) {
        nr = r + 1; opp = WALL_TOP;
    } else if (dir == WALL_LEFT) {
        nc = c - 1; opp = WALL_RIGHT;
    } else if (dir == WALL_RIGHT) {
        nc = c + 1; opp = WALL_LEFT;
    } else {
        return;
    }

    /* Keep outer border intact */
    if (nr < 0 || nr >= g->rows || nc < 0 || nc >= g->cols) {
        return;
    }

    g->walls[r][c] ^= dir;
    g->walls[nr][nc] ^= opp;

    /* Reset run cleanly whenever maze geometry changes */
    game_reset_run(g);
    snprintf(g->last_action, sizeof(g->last_action),
             "Toggled wall between (%d,%d) and (%d,%d)", r, c, nr, nc);
}
