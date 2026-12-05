# FREEDOX: Free the Spider

A graphical Data Structures & Algorithms (DSA) game and interactive **Stack / Depth-First Search (DFS) Backtracking** visualizer written in C.

## Features

- **Native Graphical Interface (Win32 GDI Double-Buffered)**:
  - Smooth 60 FPS animated spider with articulated legs, glowing eyes, and path spine rendering.
  - Real-time **Live Stack Visualizer (`TOP -> BOTTOM`)** showing every `PUSH` and `POP` frame, stack depth, and action log.
  - Victory confetti particles and summary modal comparing your path against the **Optimal BFS Shortest Path**.
- **Three Interactive Modes**:
  - **Play (`WASD` / Arrow Keys / Mouse Click)**: Guide the spider from Start `A` to Exit `B`, backtrack (`Z` / `Backspace`), or request a shortest-path **Hint (`H`)**.
  - **DFS Auto-Solver**: Watch stack-based DFS backtracking explore corridors and pop dead ends automatically with adjustable speed (`Slow`, `Normal`, `Fast`).
  - **DFS Step-by-Step**: Step through one `PUSH` or `POP` operation at a time (`Space` / `Enter`).
- **Multiple Maze Sizes & Procedural Generation**:
  - `Classic` (`5x5` starter maze), plus procedurally generated `5x5`, `8x8`, `12x12`, and `15x15` mazes using Randomized DFS.
- **Interactive Wall Editor (`E`)**:
  - Click any internal wall to open or close passages and test custom or unsolvable (`Stack Empty!`) mazes.
- **Portable Terminal Fallback**:
  - Also builds as a terminal ANSI game (`cli` target on Windows, default on Linux/macOS).

## Build & Run

### Windows (MinGW-W64 `gcc` + `mingw32-make`)
```powershell
mingw32-make
.\freedox.exe
```

Or compile directly with `gcc`:
```powershell
gcc -Wall -Wextra -std=c11 -O2 -o freedox.exe main.c game.c -lgdi32 -luser32 -lmsimg32 -lm -mwindows
.\freedox.exe
```

To build the terminal CLI version on Windows:
```powershell
mingw32-make cli
.\freedox_cli.exe
```

### Linux / macOS
```bash
make
./freedox
```

## Controls

| Key / Input | Action |
|---|---|
| `W` `A` `S` `D` or Arrow Keys | Move spider (Play mode) |
| Mouse Click on Cell | Move along corridor (Play mode) |
| `Z` / `Backspace` | Backtrack / `POP` stack (Play mode) |
| `H` | Show BFS shortest-path hint (Play mode) |
| `Space` / `Enter` | Step DFS (Step mode) or Pause/Resume (Auto mode) |
| `E` | Toggle Wall Editor |
| `R` | Reset current maze run |
| `N` | Generate new random maze |
| Mouse Wheel | Scroll Stack view when deep |
