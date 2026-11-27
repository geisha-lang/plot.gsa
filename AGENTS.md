# AGENTS.md — Maintenance & PR Rules (`plot.gsa`)

Zero-dependency Grammar of Graphics (`ggplot2` + `patchwork`) visualization library for Geisha (`native`, `wasm32`, `ios`).

## Branch, Worktree & Pull Request Workflow (No Direct Push to `main`)

`main` is protected on GitHub and gated by `Test (linux-x86_64)` and `Test (darwin-arm64)`.

1. **Never edit or commit directly on `main` in `~/code/plot.gsa`**:
   - Keep `~/code/plot.gsa` strictly on clean `main` (`git pull --ff-only`).
   - Always open an isolated `git worktree` on a feature/fix branch (`git -C ~/code/plot.gsa worktree add -b <type>/<topic> <workspace>/plot-wt origin/main`).
2. **Open a Pull Request & wait for CI before merging**:
   - Push your branch (`git push -u origin <branch>`), open a PR via `gh pr create`, and merge only after both `Test (linux-x86_64)` and `Test (darwin-arm64)` pass.
   - Do not self-merge breaking public API changes without user review.

## Architecture & Invariants

1. **Zero external package dependencies**:
   - Keep `geisha.toml` free of `[deps]` so `plot.gsa` core (`plot.table`, `plot.color`, `plot.scene`, `plot.scale`, `plot.stat`, `plot.theme`, `plot.ast`, `plot.render*`, `plot.svg`) stays 100% pure Geisha and builds cleanly for `wasm32`, `ios`, `macos`, and `linux`.
2. **Backend parity over `PlotScene` IR**:
   - Every visual primitive in `src/scene.gsa` (`DrawCmd`) must render consistently across:
     - `src/svg.gsa` (pure Geisha SVG)
     - `native/plot_png_macos.m` (CoreGraphics + CoreText + ImageIO)
     - `native/plot_png_software.c` (zero-dependency pure-C99 AA rasterizer + PNG writer for Linux)
3. **Pure data AST (no closures inside `Plot` / `PlotSpec` / `PlotPart`)**:
   - Keep `Plot`, `PlotSpec`, and `PlotPart` monomorphic without closure fields so `+` (`Add Plot PlotPart Plot`), `|`, and `/` always resolve unambiguously.
4. **Iterative traversal & finiteness safety**:
   - Always use `isFinite` (not just `!isNan`) when scanning domains, ticks, and stats.
   - Store polylines/polygons in `Vec Point2` and iterate with `while` loops (never recursive `List` traversal) to prevent stack overflow on large datasets.

## Verification

```sh
MACOSX_DEPLOYMENT_TARGET=14.0 geisha check
MACOSX_DEPLOYMENT_TARGET=14.0 geisha test
clang -std=c99 -O2 -Wall -Wextra -Werror -c native/plot_png_software.c -o /dev/null
```
