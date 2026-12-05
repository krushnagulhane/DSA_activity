#ifndef FREEDOX_H
#define FREEDOX_H

#include <stdbool.h>

#define MAX_ROWS 15
#define MAX_COLS 15
#define MAX_STACK (MAX_ROWS * MAX_COLS + 16)

/* Bitmask wall definitions for each cell */
enum {
    WALL_TOP    = 1 << 0,
    WALL_RIGHT  = 1 << 1,
    WALL_BOTTOM = 1 << 2,
    WALL_LEFT   = 1 << 3
};

typedef enum {
    MODE_PLAY = 0,
    MODE_AUTO = 1,
    MODE_STEP = 2
} GameMode;

typedef enum {
    PRESET_CLASSIC_5 = 0,
    PRESET_RANDOM_5  = 1,
    PRESET_RANDOM_8  = 2,
    PRESET_RANDOM_12 = 3,
    PRESET_RANDOM_15 = 4
} LevelPreset;

typedef struct {
    int r;
    int c;
} Cell;

typedef struct {
    Cell items[MAX_STACK];
    int top; /* -1 when empty */
} Stack;

typedef struct {
    int rows;
    int cols;
    unsigned char walls[MAX_ROWS][MAX_COLS];
    bool visited[MAX_ROWS][MAX_COLS];
    bool dead_end[MAX_ROWS][MAX_COLS];

    Cell start;
    Cell exit_cell;
    Cell spider;
    Stack stack;

    int total_moves;
    int popped_count;
    int max_stack_size;
    int optimal_steps; /* Shortest path via BFS, or -1 if unreachable */

    char last_action[128];
    bool last_was_pop;
    bool solved;
    bool impossible;
    bool paused;
    bool edit_walls;

    GameMode mode;
    LevelPreset preset;
    int speed_ms;
    unsigned int seed;

    /* Hint highlight for manual play */
    bool show_hint;
    Cell hint_cell;
} GameState;

/* Stack Operations */
void stack_init(Stack *s);
bool stack_is_empty(const Stack *s);
bool stack_is_full(const Stack *s);
bool stack_push(Stack *s, Cell cell);
bool stack_pop(Stack *s, Cell *out);
Cell stack_peek(const Stack *s);
bool stack_contains(const Stack *s, int r, int c);

/* Maze & Game Lifecycle */
void game_init(GameState *g, LevelPreset preset, GameMode mode, unsigned int seed);
void game_reset_run(GameState *g);
void game_set_mode(GameState *g, GameMode mode);

/* Gameplay & Solver */
void game_step_dfs(GameState *g);
bool game_move_player(GameState *g, int dr, int dc);
bool game_undo_player(GameState *g);
bool game_compute_hint(GameState *g);
int  game_compute_optimal_steps(const GameState *g);

/* Wall Editor */
void game_toggle_wall(GameState *g, int r, int c, unsigned char dir);

#endif /* FREEDOX_H */
