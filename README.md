# chess

A bitboard chess engine with a small, documented C++23 API and two frontends:

| target           | what                                                                  |
|------------------|-----------------------------------------------------------------------|
| `chess_core`     | library: board representation, legal move generation, perft, SAN/UCI notation, game logic, evaluation and alpha-beta search |
| `chess_terminal` | interactive terminal UI (unicode board, play vs. engine) + UCI mode for chess GUIs + perft/bench tools |
| `chess_ui`       | Dear ImGui (docking) frontend on SDL3 + Vulkan, native Wayland        |
| `chess_tests`    | doctest unit tests incl. a perft suite                                |

All dependencies (SDL3, Dear ImGui docking branch, stb, doctest) are downloaded and built
automatically; only a Vulkan loader/headers, CMake (for SDL3), git and a C++23 compiler are
needed on the system.

## Building

The build system is [nobcpp](https://github.com/FelixKimmerle/nobcpp), a single header in this repository.

```bash
c++ -std=c++20 -o nobcpp nobcpp.cpp   # once, it rebuilds itself afterwards
./nobcpp release                      # everything, into build/release
./nobcpp release run chess_tests      # unit tests + full perft suite
```

Without `release` you get a debug build (Vulkan validation on) in `build/debug`, `./nobcpp asan`
builds with address and UB sanitizers.

Options (`./nobcpp help` lists them too):

| option       | effect |
|--------------|--------|
| `--no-ui`    | don't build `chess_ui` (it fetches SDL3 + ImGui and needs Vulkan) |
| `--no-tests` | don't build `chess_tests` (it fetches doctest) |
| `--native`   | `-march=native`, built into `build/release-native` |
| `--pext`     | BMI2 `pext` slider lookups instead of magic multiplication, built into `build/release-pext`. Only enable on Intel (Haswell+) or AMD Zen 3+; on Zen 1/2 `pext` is microcoded and ~2.5x *slower* (measured on the 3950X). |

The deep perft suite (~750M nodes, multithreaded) takes 0.3 s on a 16 core machine,
`./nobcpp release run chess_tests -- "-tce=*deep*"` skips it.

## Running

### Terminal

```
chess_terminal                  # interactive
chess_terminal uci              # UCI engine (point cutechess / En Croissant / Arena at this)
chess_terminal perft 6 [fen]    # multithreaded perft
chess_terminal divide 4 [fen]   # per-move perft
chess_terminal bench [depth]    # fixed-depth search benchmark
```

Interactive mode takes SAN (`Nf3`, `exd5`, `O-O`, `e8=Q`) or UCI (`g1f3`) moves;
`help` lists the commands (`play black`, `go`, `analyze`, `undo`, `fen ...`, `pgn`, `perft`, ...).
Typing `uci` switches to the UCI protocol, so the same binary works when launched by a GUI.

### ImGui frontend

```
chess_ui [--fen "<FEN>"] [--analyze] [--flip] [--debug] [--validation] [--selftest]
```

Windows (all dockable, layout persisted in the SDL pref dir, *View → Reset layout* restores it):

* **Board** – drag & drop or click-click moves, legal move dots, promotion picker, animations,
  last move / check highlight, eval bar and best move arrow while analysing.
* **Moves** – move list; click a move to jump there (undone moves stay visible until you play a different move).
* **Engine** – let the engine play either side, think time / fixed depth, live analysis with PV.
* **Position** – FEN copy / load, state details, legal moves, *Setup position* editor.
* **Bitboards** – overlay any bitboard (pieces, attack maps, checkers, pins, e.p.) on the board.
* **Perft** – multithreaded perft/divide of the current position.
* **Settings** – board colours, coordinates, animations, UI scale.

Shortcuts: `←/→` or `Ctrl+Z/Ctrl+Y` undo/redo, `Home/End`, `F` flip, `Space` engine move, `Ctrl+N` new game.

`--selftest` drives the real widgets with synthetic input (drag & drop, click moves,
illegal move, engine move, undo/redo, promotion popup) and exits non-zero on failure.

## Core API

```cpp
#include <chess/game.hpp>
#include <chess/search.hpp>

chess::Game game;                       // or Game::from_fen("...")
game.play("e4");                        // SAN or UCI, returns std::expected<Move, std::string>
game.play("e7e5");
for (chess::Move m : game.legal_moves()) { /* ... */ }
game.undo();
if (game.status().is_over()) { /* checkmate, stalemate, 50 moves, repetition, material */ }

chess::Searcher engine;                 // blocking search() or async start()/stop()/wait()
chess::SearchLimits limits;
limits.movetime = chess::Milliseconds{500};
auto result = engine.search(game.position(), limits);
game.play(result.best);
```

Layers, from low to high level:

* `types.hpp`, `bitboard.hpp`, `attacks.hpp` – squares (a1 = 0), bitboards, attack tables.
* `position.hpp` – `Position`: bitboards + mailbox, FEN, `make_move`/`unmake_move`, Zobrist hash,
  repetition / draw detection. Moves passed in must be legal.
* `movegen.hpp` – `generate<GenType::All|Noisy|Quiet>()`: strictly legal moves into a stack `MoveList`.
* `notation.hpp` – UCI and SAN formatting / (lenient) parsing.
* `perft.hpp` – `perft`, `perft_parallel`, `divide`, `perft_stats`.
* `game.hpp` – `Game`: validated moves, history with SAN, undo/redo, game status, PGN.
* `eval.hpp`, `search.hpp` – evaluation and the `Searcher`.

## Design notes / what changed compared to the old attempts

The bitboard design of `chess_old/ChessCpp` / `chesspp` is kept, but the core was rewritten:

* **Perft mismatch**: the old generator had no castling, no en passant, and no legality checks
  (pins, check evasion; the king could also step back along a slider's ray because the
  attack mask still treated the king as a blocker). The new generator is fully legal:
  check masks, pin rays, x-ray king safety and an explicit en-passant discovered-check test.
  It matches all CPW positions and a set of edge-case positions (cross-checked with python-chess).
* **Performance**: the old code stored moves in a `std::unordered_set` that was copied by
  `get_possible_plies()`, recomputed every move and the full enemy attack map inside
  `execute_ply`, and copied the whole `State` (including the hash set) per perft node.
  Now: 16 bit moves, fixed size stack `MoveList`, incremental make/unmake with a small
  state stack, magic bitboards instead of rotated bitboards, bulk counting at the leaves.

  | startpos perft(5)/(6), single thread, 3950X | old `chesspp` | new |
  |---|---|---|
  | correctness | 4,894,093 (wrong, should be 4,865,609) | exact |
  | speed | ~5.6 M nodes/s | ~300 M nodes/s (perft 6 in 0.4 s; ~3.5 G nodes/s on 32 threads) |

* The search is a straightforward PVS alpha-beta (TT, null move, LMR, killers/history,
  quiescence, check extension) with a simple material + piece-square-table evaluation
  (Tomasz Michniewski's *Simplified Evaluation Function*) – a solid base, not a strong engine yet.

## Known issues

* The Vulkan validation layer reports 3 "presentable image not acquired" warnings at startup.
  They come from Dear ImGui's `ImGui_ImplVulkanH` swapchain helper (the upstream
  `example_sdl3_vulkan` prints the same ones) and are harmless.
* ImGui multi-viewports are disabled because SDL3 cannot position windows on Wayland.

## Credits

* Piece images: taken over from the old project (`chess_old/ChessCpp/res`) – they appear to be
  JohnPablok's improved Cburnett set (CC-BY-SA 3.0); please verify the license.
* Magic number search seeds from Stockfish (GPLv3 project, the seeds are just numbers).
* Evaluation tables: Tomasz Michniewski, *Simplified Evaluation Function* (chessprogramming.org).
