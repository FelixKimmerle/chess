#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "board_view.hpp"
#include "chess/game.hpp"
#include "chess/perft.hpp"
#include "engine_controller.hpp"
#include "piece_textures.hpp"

namespace ui
{

// The whole application UI: a dockspace with board, move list, engine,
// position, debugging and settings windows.
struct StartupOptions
{
    std::string fen;      // empty = start position
    bool analyze = false; // start with analysis running
    bool flipped = false;
    bool show_debug = false; // open bitboard + perft windows
};

class App
{
  public:
    App(const std::filesystem::path& assets_dir, const StartupOptions& options);
    ~App();

    // Builds the UI for one frame (between ImGui::NewFrame and ImGui::Render).
    void frame();

    [[nodiscard]] bool quit_requested() const noexcept { return quit_; }
    [[nodiscard]] ImVec4 clear_color() const noexcept { return {0.10f, 0.10f, 0.11f, 1.0f}; }
    // Must be called after ImGui_ImplVulkan_Shutdown (see PieceTextures::release).
    void release_textures() { pieces_.release(); }

    // Introspection for the scripted UI self test.
    [[nodiscard]] const chess::Game& game() const noexcept { return game_; }
    [[nodiscard]] const BoardView& board_view() const noexcept { return board_view_; }

    void set_engine_plays(chess::Color c, bool on) { engine_plays_[c] = on; }
    void set_analysis(bool on) { analysis_ = on; }
    void set_think_time_ms(int ms) { engine_think_ms_ = ms; }

    // Replaces the game with a position; on failure the error is shown in the Position window.
    bool load_fen(const std::string& fen);

  private:
    // --- game actions ----------------------------------------------------
    void new_game();
    void play_move(chess::Move m, bool animate);
    void undo(bool animate = true);
    void redo(bool animate = true);
    void go_to_ply(std::size_t ply);
    void position_changed();

    // --- engine ----------------------------------------------------------
    enum class EngineTask
    {
        None,
        Move,
        Analysis,
    };
    void update_engine();
    void start_engine(EngineTask task);
    void move_now();
    [[nodiscard]] bool engine_to_move() const;

    // --- windows ---------------------------------------------------------
    void handle_shortcuts();
    void draw_menu_bar();
    void draw_dockspace();
    void draw_board_window();
    void draw_moves_window();
    void draw_engine_window();
    void draw_position_window();
    void draw_setup_controls();
    void draw_bitboard_window();
    void draw_perft_window();
    void draw_settings_window();

    // --- setup mode ------------------------------------------------------
    void enter_setup();
    void apply_setup();
    [[nodiscard]] std::string setup_fen() const;

    // --- helpers ---------------------------------------------------------
    [[nodiscard]] chess::Bitboard selected_bitboard() const;
    [[nodiscard]] std::string pv_to_san(const chess::Position& from, const std::vector<chess::Move>& pv) const;

    chess::Game game_;
    PieceTextures pieces_;
    BoardView board_view_;
    BoardStyle board_style_;
    EngineController engine_;

    std::uint64_t generation_ = 1; // bumped on every position change
    EngineTask engine_task_ = EngineTask::None;
    chess::Position engine_position_; // the position the engine is working on
    bool engine_plays_[2] = {false, false};
    bool engine_force_once_ = false; // "move now" for a side the engine does not play
    bool analysis_ = false;
    bool show_best_move_arrow_ = true;
    bool show_eval_bar_ = true;
    float eval_white_ = 0;         // last known engine eval (white's view), kept between searches
    float eval_white_display_ = 0; // smoothed value drawn in the eval bar
    int engine_think_ms_ = 1000;
    int engine_depth_ = 0; // 0 = use time

    // windows
    bool show_moves_ = true;
    bool show_engine_ = true;
    bool show_position_ = true;
    bool show_bitboards_ = false;
    bool show_perft_ = false;
    bool show_settings_ = false;
    bool show_demo_ = false;
    bool reset_layout_ = false;
    bool quit_ = false;

    // position window
    std::array<char, 256> fen_input_{};
    std::string fen_error_;

    // setup mode
    struct Setup
    {
        bool active = false;
        std::array<chess::Piece, 64> board{};
        chess::Piece brush = chess::NoPiece;
        bool white_to_move = true;
        bool castling[4] = {true, true, true, true}; // K Q k q
        std::array<char, 3> ep{};
        std::string error;
    } setup_;

    // bitboard viewer
    int bitboard_index_ = 0;

    // perft
    struct PerftState
    {
        int depth = 5;
        std::atomic<bool> running{false};
        std::mutex mutex;
        std::string fen;
        std::uint64_t nodes = 0;
        double seconds = 0;
        std::vector<std::pair<std::string, std::uint64_t>> divide;
        std::jthread worker;
    } perft_;
};

} // namespace ui
