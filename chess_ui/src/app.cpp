#include "app.hpp"

#include <chrono>
#include <cmath>
#include <cstring>
#include <format>

#include <imgui.h>
#include <imgui_internal.h> // DockBuilder API

#include "chess/eval.hpp"
#include "chess/movegen.hpp"
#include "chess/notation.hpp"

namespace ui
{

using namespace chess;

namespace
{

constexpr const char* BoardWindow = "Board";
constexpr const char* MovesWindow = "Moves";
constexpr const char* EngineWindow = "Engine";
constexpr const char* PositionWindow = "Position";
constexpr const char* BitboardWindow = "Bitboards";
constexpr const char* PerftWindow = "Perft";
constexpr const char* SettingsWindow = "Settings";

std::string format_score_white(int score_stm, Color stm)
{
    const int white = stm == White ? score_stm : -score_stm;
    if (is_mate_score(score_stm))
    {
        const int mate = mate_in(score_stm) * (stm == White ? 1 : -1);
        return std::format("#{}", mate);
    }
    return std::format("{:+.2f}", white / 100.0);
}

std::string format_count(std::uint64_t n)
{
    if (n >= 10'000'000)
        return std::format("{:.1f}M", static_cast<double>(n) / 1e6);
    if (n >= 10'000)
        return std::format("{:.1f}k", static_cast<double>(n) / 1e3);
    return std::to_string(n);
}

void help_marker(const char* text)
{
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::BeginItemTooltip())
    {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

} // namespace

App::App(const std::filesystem::path& assets_dir, const StartupOptions& options)
{
    if (!pieces_.load(assets_dir / "pieces"))
        std::fprintf(stderr, "warning: %s - falling back to letters\n", pieces_.error().c_str());
    if (!options.fen.empty() && !load_fen(options.fen))
        std::fprintf(stderr, "invalid fen: %s\n", fen_error_.c_str());
    analysis_ = options.analyze;
    board_style_.flipped = options.flipped;
    show_bitboards_ = show_perft_ = options.show_debug;
}

App::~App()
{
    engine_.stop();
}

// ---------------------------------------------------------------------------
// Game actions
// ---------------------------------------------------------------------------

void App::position_changed()
{
    ++generation_;
    if (engine_task_ != EngineTask::None)
    {
        engine_.stop();
        engine_task_ = EngineTask::None;
    }
}

void App::new_game()
{
    game_.reset();
    engine_.clear();
    eval_white_ = 0;
    board_view_.cancel_interaction();
    position_changed();
}

bool App::load_fen(const std::string& fen)
{
    if (auto r = game_.load_fen(fen); !r)
    {
        fen_error_ = r.error();
        return false;
    }
    fen_error_.clear();
    engine_.clear();
    eval_white_ = 0;
    board_view_.cancel_interaction();
    position_changed();
    return true;
}

void App::play_move(Move m, bool animate)
{
    const Position before = game_.position();
    if (!game_.play(m))
        return;
    if (animate)
        board_view_.animate_move(before, m);
    position_changed();
}

void App::undo(bool animate)
{
    const PlayedMove* last = game_.last_move();
    if (!last)
        return;
    const Move m = last->move;
    game_.undo();
    if (animate)
        board_view_.animate_move(game_.position(), m, true);
    position_changed();
}

void App::redo(bool animate)
{
    const Position before = game_.position();
    const auto line = game_.redo_line();
    if (line.empty() || !game_.redo())
        return;
    if (animate)
        board_view_.animate_move(before, line.front());
    position_changed();
}

void App::go_to_ply(std::size_t ply)
{
    // Animate only the final step.
    while (game_.history().size() > ply + 1)
        undo(false);
    while (game_.history().size() + 1 < ply && game_.can_redo())
        redo(false);
    if (game_.history().size() > ply)
        undo(true);
    else if (game_.history().size() < ply)
        redo(true);
}

// ---------------------------------------------------------------------------
// Engine
// ---------------------------------------------------------------------------

bool App::engine_to_move() const
{
    return engine_plays_[game_.side_to_move()] && !game_.status().is_over() && !setup_.active;
}

void App::start_engine(EngineTask task)
{
    SearchLimits limits;
    if (task == EngineTask::Analysis)
        limits.infinite = true;
    else if (engine_depth_ > 0)
        limits.depth = engine_depth_;
    else
        limits.movetime = Milliseconds{engine_think_ms_};

    engine_position_ = game_.position();
    engine_.start(engine_position_, limits, generation_);
    engine_task_ = task;
}

void App::update_engine()
{
    if (auto result = engine_.take_result())
    {
        const bool current = result->generation == generation_;
        if (current && engine_task_ == EngineTask::Move && result->search.best &&
            (engine_to_move() || engine_force_once_))
            play_move(result->search.best, true);
        engine_force_once_ = false;
        if (engine_task_ != EngineTask::Analysis || !current)
            engine_task_ = EngineTask::None;
    }

    if (engine_task_ != EngineTask::None || game_.status().is_over() || setup_.active)
        return;
    if (engine_to_move())
        start_engine(EngineTask::Move);
    else if (analysis_)
        start_engine(EngineTask::Analysis);
}

void App::move_now()
{
    if (game_.status().is_over() || setup_.active)
        return;
    // Play the result even if the engine does not control the side to move.
    engine_force_once_ = true;

    const bool searching_this_position = engine_.busy() && engine_.generation() == generation_;
    if (searching_this_position)
    {
        // Thinking or analysing already: cut the search short. The result
        // (best move of the last completed iteration) is played by update_engine().
        engine_task_ = EngineTask::Move;
        engine_.stop();
    }
    else
    {
        engine_.stop();
        start_engine(EngineTask::Move);
    }
}

std::string App::pv_to_san(const Position& from, const std::vector<Move>& pv) const
{
    Position pos = from;
    std::string out;
    for (Move m : pv)
    {
        if (!is_legal(pos, m))
            break;
        if (pos.side_to_move() == White)
            out += std::format("{}. ", pos.fullmove_number());
        else if (out.empty())
            out += std::format("{}... ", pos.fullmove_number());
        out += to_san(pos, m) + ' ';
        pos.make_move(m);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Frame
// ---------------------------------------------------------------------------

void App::frame()
{
    update_engine();
    handle_shortcuts();
    draw_menu_bar();
    draw_dockspace();

    draw_board_window();
    if (show_moves_)
        draw_moves_window();
    if (show_engine_)
        draw_engine_window();
    if (show_position_)
        draw_position_window();
    if (show_bitboards_)
        draw_bitboard_window();
    if (show_perft_)
        draw_perft_window();
    if (show_settings_)
        draw_settings_window();
    if (show_demo_)
        ImGui::ShowDemoWindow(&show_demo_);
}

void App::handle_shortcuts()
{
    if (ImGui::GetIO().WantTextInput || setup_.active)
        return;
    constexpr ImGuiInputFlags Global = ImGuiInputFlags_RouteGlobal;
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z, Global) || ImGui::Shortcut(ImGuiKey_LeftArrow, Global))
        undo();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y, Global) || ImGui::Shortcut(ImGuiKey_RightArrow, Global))
        redo();
    if (ImGui::Shortcut(ImGuiKey_Home, Global))
        go_to_ply(0);
    if (ImGui::Shortcut(ImGuiKey_End, Global))
        go_to_ply(game_.history().size() + game_.redo_line().size());
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_N, Global))
        new_game();
    if (ImGui::Shortcut(ImGuiKey_F, Global))
        board_style_.flipped = !board_style_.flipped;
    if (ImGui::Shortcut(ImGuiKey_Space, Global))
        move_now();
}

void App::draw_menu_bar()
{
    if (!ImGui::BeginMainMenuBar())
        return;

    if (ImGui::BeginMenu("Game"))
    {
        if (ImGui::MenuItem("New game", "Ctrl+N"))
            new_game();
        if (ImGui::MenuItem("Setup position...", nullptr, setup_.active))
            setup_.active ? (void)(setup_.active = false) : enter_setup();
        ImGui::Separator();
        if (ImGui::MenuItem("Undo", "Ctrl+Z / Left", false, game_.can_undo()))
            undo();
        if (ImGui::MenuItem("Redo", "Ctrl+Y / Right", false, game_.can_redo()))
            redo();
        if (ImGui::MenuItem("Flip board", "F", board_style_.flipped))
            board_style_.flipped = !board_style_.flipped;
        ImGui::Separator();
        if (ImGui::MenuItem("Copy FEN"))
            ImGui::SetClipboardText(game_.position().fen().c_str());
        if (ImGui::MenuItem("Copy PGN"))
            ImGui::SetClipboardText(game_.pgn().c_str());
        if (ImGui::MenuItem("Paste FEN"))
        {
            if (const char* clip = ImGui::GetClipboardText())
                load_fen(clip);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Quit", "Alt+F4"))
            quit_ = true;
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Engine"))
    {
        ImGui::MenuItem("Plays white", nullptr, &engine_plays_[White]);
        ImGui::MenuItem("Plays black", nullptr, &engine_plays_[Black]);
        ImGui::MenuItem("Analysis", nullptr, &analysis_);
        if (ImGui::MenuItem("Move now", "Space", false, !game_.status().is_over()))
            move_now();
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("View"))
    {
        ImGui::MenuItem(MovesWindow, nullptr, &show_moves_);
        ImGui::MenuItem(EngineWindow, nullptr, &show_engine_);
        ImGui::MenuItem(PositionWindow, nullptr, &show_position_);
        ImGui::Separator();
        ImGui::MenuItem(BitboardWindow, nullptr, &show_bitboards_);
        ImGui::MenuItem(PerftWindow, nullptr, &show_perft_);
        ImGui::MenuItem(SettingsWindow, nullptr, &show_settings_);
        ImGui::Separator();
        if (ImGui::MenuItem("Reset layout"))
            reset_layout_ = true;
        ImGui::MenuItem("Dear ImGui demo", nullptr, &show_demo_);
        ImGui::EndMenu();
    }

    // Status on the right side of the menu bar.
    const std::string status = [&] {
        const GameStatus s = game_.status();
        if (s.is_over())
            return std::format("{} - {}", to_string(s.result), to_string(s.reason));
        std::string text = game_.side_to_move() == White ? "White to move" : "Black to move";
        if (game_.position().in_check())
            text += " (check)";
        if (engine_task_ == EngineTask::Move)
            text += "  -  engine thinking...";
        return text;
    }();
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - ImGui::CalcTextSize(status.c_str()).x -
                         ImGui::GetStyle().ItemSpacing.x * 2);
    ImGui::TextUnformatted(status.c_str());

    ImGui::EndMainMenuBar();
}

void App::draw_dockspace()
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImGuiID dockspace_id = ImGui::GetID("MainDockSpace");

    if (reset_layout_ || ImGui::DockBuilderGetNode(dockspace_id) == nullptr)
    {
        reset_layout_ = false;
        ImGui::DockBuilderRemoveNode(dockspace_id);
        ImGui::DockBuilderAddNode(dockspace_id, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspace_id, viewport->WorkSize);

        ImGuiID left = 0;
        ImGuiID right = 0;
        ImGui::DockBuilderSplitNode(dockspace_id, ImGuiDir_Left, 0.62f, &left, &right);
        ImGuiID right_top = 0;
        ImGuiID right_bottom = 0;
        ImGui::DockBuilderSplitNode(right, ImGuiDir_Up, 0.55f, &right_top, &right_bottom);

        ImGui::DockBuilderDockWindow(BoardWindow, left);
        // The last window docked into a node becomes its visible tab.
        ImGui::DockBuilderDockWindow(PositionWindow, right_top);
        ImGui::DockBuilderDockWindow(MovesWindow, right_top);
        ImGui::DockBuilderDockWindow(BitboardWindow, right_bottom);
        ImGui::DockBuilderDockWindow(PerftWindow, right_bottom);
        ImGui::DockBuilderDockWindow(SettingsWindow, right_bottom);
        ImGui::DockBuilderDockWindow(EngineWindow, right_bottom);
        ImGui::DockBuilderFinish(dockspace_id);
    }

    ImGui::DockSpaceOverViewport(dockspace_id, viewport);
}

// ---------------------------------------------------------------------------
// Board
// ---------------------------------------------------------------------------

void App::draw_board_window()
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6, 6));
    const bool open =
        ImGui::Begin(BoardWindow, nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!open)
    {
        ImGui::End();
        return;
    }

    if (setup_.active)
    {
        board_view_.draw_editor(setup_.board, setup_.brush, pieces_, board_style_);
        ImGui::End();
        return;
    }

    BoardOverlay overlay;
    overlay.squares = selected_bitboard();
    if (auto info = engine_.info(); info && engine_.generation() == generation_)
    {
        const Color stm = engine_position_.side_to_move();
        const int white = stm == White ? info->score : -info->score;
        eval_white_ = is_mate_score(info->score) ? (white > 0 ? 10000.0f : -10000.0f) : static_cast<float>(white);
        if (show_best_move_arrow_ && analysis_ && !info->pv.empty())
            overlay.arrow = info->pv.front();
    }
    // The bar's presence only depends on settings, so the board never changes
    // size between moves; the value eases towards the latest eval.
    overlay.eval_bar = show_eval_bar_ && (analysis_ || engine_plays_[White] || engine_plays_[Black]);
    const float blend = 1.0f - std::exp(-ImGui::GetIO().DeltaTime * 8.0f);
    eval_white_display_ += (eval_white_ - eval_white_display_) * blend;
    overlay.eval_white = eval_white_display_;

    const bool interactive = !engine_to_move();
    if (auto m = board_view_.draw(game_, pieces_, board_style_, overlay, interactive))
        play_move(*m, false);

    ImGui::End();
}

// ---------------------------------------------------------------------------
// Moves
// ---------------------------------------------------------------------------

void App::draw_moves_window()
{
    if (!ImGui::Begin(MovesWindow, &show_moves_))
    {
        ImGui::End();
        return;
    }

    // Navigation buttons
    const std::size_t played = game_.history().size();
    const std::vector<Move> future = game_.redo_line();
    const std::size_t total = played + future.size();
    if (ImGui::Button("|<"))
        go_to_ply(0);
    ImGui::SameLine();
    if (ImGui::Button(" < "))
        undo();
    ImGui::SameLine();
    if (ImGui::Button(" > "))
        redo();
    ImGui::SameLine();
    if (ImGui::Button(">|"))
        go_to_ply(total);
    ImGui::SameLine();
    if (ImGui::Button("Copy PGN"))
        ImGui::SetClipboardText(game_.pgn().c_str());

    // Full line: played moves plus the ones that can be redone.
    struct Entry
    {
        std::string san;
        int ply; // game ply before the move
    };
    std::vector<Entry> line;
    line.reserve(total);
    const auto start = Position::from_fen(game_.start_fen());
    const int start_ply = start ? start->game_ply() : 0;
    for (std::size_t i = 0; i < played; ++i)
        line.push_back({game_.history()[i].san, start_ply + static_cast<int>(i)});
    {
        Position pos = game_.position();
        for (Move m : future)
        {
            line.push_back({to_san(pos, m), pos.game_ply()});
            pos.make_move(m);
        }
    }

    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV |
                                      ImGuiTableFlags_SizingStretchProp;
    if (ImGui::BeginTable("##moves", 3, flags))
    {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("000.").x);
        ImGui::TableSetupColumn("White");
        ImGui::TableSetupColumn("Black");
        ImGui::TableHeadersRow();

        for (std::size_t i = 0; i < line.size(); ++i)
        {
            const Entry& e = line[i];
            const bool white_move = e.ply % 2 == 0;
            if (white_move || i == 0)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%d.", e.ply / 2 + 1);
                ImGui::TableNextColumn();
                if (!white_move)
                {
                    ImGui::TextDisabled("...");
                    ImGui::TableNextColumn();
                }
            }
            else
                ImGui::TableNextColumn();

            const bool current = i + 1 == played;
            const bool in_future = i >= played;
            if (in_future)
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Selectable(e.san.c_str(), current))
                go_to_ply(i + 1);
            if (current && ImGui::IsWindowAppearing())
                ImGui::SetScrollHereY();
            ImGui::PopID();
            if (in_future)
                ImGui::PopStyleColor();
        }
        if (game_.status().is_over())
        {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(std::string(to_string(game_.status().result)).c_str());
        }
        // Keep the latest move visible while playing.
        static std::size_t last_played = 0;
        if (played != last_played && played == total)
            ImGui::SetScrollHereY(1.0f);
        last_played = played;
        ImGui::EndTable();
    }
    ImGui::End();
}

// ---------------------------------------------------------------------------
// Engine
// ---------------------------------------------------------------------------

void App::draw_engine_window()
{
    if (!ImGui::Begin(EngineWindow, &show_engine_))
    {
        ImGui::End();
        return;
    }

    ImGui::SeparatorText("Opponent");
    ImGui::Checkbox("Engine plays white", &engine_plays_[White]);
    ImGui::SameLine();
    ImGui::Checkbox("Engine plays black", &engine_plays_[Black]);

    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
    ImGui::SliderInt("Think time", &engine_think_ms_, 50, 20000, "%d ms", ImGuiSliderFlags_Logarithmic);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
    ImGui::SliderInt("Fixed depth", &engine_depth_, 0, 30, engine_depth_ == 0 ? "off" : "%d");
    help_marker("When set, the engine searches to this depth instead of using the think time.");

    if (ImGui::Button("Move now (Space)"))
        move_now();
    help_marker("Plays the engine's best move immediately. While the engine is thinking or analysing, "
                "the search is stopped and the best move found so far is played.");
    ImGui::SameLine();
    if (ImGui::Button("Stop"))
    {
        engine_.stop();
        engine_plays_[White] = engine_plays_[Black] = false;
        analysis_ = false;
    }

    ImGui::SeparatorText("Analysis");
    ImGui::Checkbox("Analyse position", &analysis_);
    ImGui::SameLine();
    ImGui::Checkbox("Best move arrow", &show_best_move_arrow_);
    ImGui::SameLine();
    ImGui::Checkbox("Eval bar", &show_eval_bar_);
    if (!analysis_ && engine_task_ == EngineTask::Analysis)
    {
        engine_.stop();
        engine_task_ = EngineTask::None;
    }

    const auto info = engine_.info();
    if (info && engine_.generation() == generation_ && engine_task_ != EngineTask::None)
    {
        const Color stm = engine_position_.side_to_move();
        ImGui::Text("Eval %s   depth %d/%d   nodes %s   %s nps   %.1fs", format_score_white(info->score, stm).c_str(),
                    info->depth, info->seldepth, format_count(info->nodes).c_str(), format_count(info->nps()).c_str(),
                    static_cast<double>(info->time.count()) / 1000.0);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(pv_to_san(engine_position_, info->pv).c_str());
        ImGui::PopTextWrapPos();
    }
    else if (engine_task_ != EngineTask::None)
        ImGui::TextDisabled("thinking...");
    else
        ImGui::TextDisabled("idle");

    ImGui::End();
}

// ---------------------------------------------------------------------------
// Position
// ---------------------------------------------------------------------------

void App::draw_position_window()
{
    if (!ImGui::Begin(PositionWindow, &show_position_))
    {
        ImGui::End();
        return;
    }

    if (setup_.active)
    {
        draw_setup_controls();
        ImGui::End();
        return;
    }

    const Position& pos = game_.position();
    std::string fen = pos.fen();
    ImGui::SeparatorText("FEN");
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 4);
    ImGui::InputText("##fen", fen.data(), fen.size() + 1, ImGuiInputTextFlags_ReadOnly);
    ImGui::SameLine();
    if (ImGui::Button("Copy"))
        ImGui::SetClipboardText(fen.c_str());

    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 4);
    const bool entered = ImGui::InputTextWithHint("##load", "paste a FEN to load", fen_input_.data(), fen_input_.size(),
                                                  ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if ((ImGui::Button("Load") || entered) && fen_input_[0] != 0)
    {
        if (load_fen(fen_input_.data()))
            fen_input_[0] = 0;
    }
    if (!fen_error_.empty())
        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", fen_error_.c_str());

    if (ImGui::Button("Setup position"))
        enter_setup();
    ImGui::SameLine();
    if (ImGui::Button("Start position"))
        new_game();

    ImGui::SeparatorText("State");
    if (ImGui::BeginTable("##state", 2, ImGuiTableFlags_SizingFixedFit))
    {
        auto row = [](const char* key, const std::string& value) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", key);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(value.c_str());
        };
        const CastlingRights cr = pos.castling_rights();
        std::string castling;
        castling += (cr & WhiteOO) ? "K" : "";
        castling += (cr & WhiteOOO) ? "Q" : "";
        castling += (cr & BlackOO) ? "k" : "";
        castling += (cr & BlackOOO) ? "q" : "";
        row("Side to move", pos.side_to_move() == White ? "white" : "black");
        row("Castling", castling.empty() ? "-" : castling);
        row("En passant", square_to_string(pos.ep_square()));
        row("Halfmove clock", std::to_string(pos.halfmove_clock()));
        row("Fullmove", std::to_string(pos.fullmove_number()));
        row("Legal moves", std::to_string(game_.legal_moves().size()));
        row("In check", pos.in_check() ? "yes" : "no");
        row("Zobrist key", std::format("{:016x}", pos.hash()));
        row("Static eval", std::format("{:+} cp (side to move)", evaluate(pos)));
        const GameStatus s = game_.status();
        row("Status", s.is_over() ? std::format("{} ({})", to_string(s.result), to_string(s.reason)) : "ongoing");
        ImGui::EndTable();
    }

    ImGui::SeparatorText("Legal moves");
    {
        Position copy = pos;
        std::string moves;
        for (Move m : game_.legal_moves())
            moves += to_san(copy, m) + "  ";
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(moves.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
}

void App::enter_setup()
{
    const Position& pos = game_.position();
    setup_.active = true;
    setup_.error.clear();
    for (int s = 0; s < 64; ++s)
        setup_.board[static_cast<std::size_t>(s)] = pos.piece_on(static_cast<Square>(s));
    setup_.white_to_move = pos.side_to_move() == White;
    const CastlingRights cr = pos.castling_rights();
    setup_.castling[0] = cr & WhiteOO;
    setup_.castling[1] = cr & WhiteOOO;
    setup_.castling[2] = cr & BlackOO;
    setup_.castling[3] = cr & BlackOOO;
    setup_.ep = {};
    setup_.brush = NoPiece;
    engine_.stop();
    engine_task_ = EngineTask::None;
    board_view_.cancel_interaction();
}

std::string App::setup_fen() const
{
    constexpr const char* Letters = "PNBRQKpnbrqk";
    std::string fen;
    for (int rank = 7; rank >= 0; --rank)
    {
        int empty = 0;
        for (int file = 0; file < 8; ++file)
        {
            const Piece p = setup_.board[make_square(file, rank)];
            if (p == NoPiece)
            {
                ++empty;
                continue;
            }
            if (empty)
                fen += static_cast<char>('0' + empty);
            empty = 0;
            fen += Letters[p];
        }
        if (empty)
            fen += static_cast<char>('0' + empty);
        if (rank)
            fen += '/';
    }
    fen += setup_.white_to_move ? " w " : " b ";
    std::string castling;
    const char* flags = "KQkq";
    for (int i = 0; i < 4; ++i)
        if (setup_.castling[i])
            castling += flags[i];
    fen += castling.empty() ? "-" : castling;
    fen += ' ';
    fen += setup_.ep[0] ? std::string(setup_.ep.data()) : "-";
    fen += " 0 1";
    return fen;
}

void App::apply_setup()
{
    const std::string fen = setup_fen();
    if (auto r = game_.load_fen(fen); !r)
    {
        setup_.error = r.error();
        return;
    }
    setup_.active = false;
    setup_.error.clear();
    engine_.clear();
    eval_white_ = 0;
    position_changed();
}

void App::draw_setup_controls()
{
    ImGui::SeparatorText("Setup position");
    ImGui::TextWrapped("Pick a piece and click / drag on the board to place it. Right click erases. "
                       "With the hand tool pieces can be dragged around.");

    const float size = ImGui::GetFontSize() * 2.4f;
    if (ImGui::Selectable("Hand", setup_.brush == NoPiece, 0, ImVec2(size * 1.6f, size)))
        setup_.brush = NoPiece;
    for (int c = 0; c < 2; ++c)
    {
        for (int t = 0; t < 6; ++t)
        {
            const Piece p = make_piece(static_cast<Color>(c), static_cast<PieceType>(t));
            if (t > 0)
                ImGui::SameLine();
            const bool active = setup_.brush == p;
            if (active)
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            ImGui::PushID(p);
            if (pieces_.button("##brush", p, size))
                setup_.brush = p;
            ImGui::PopID();
            if (active)
                ImGui::PopStyleColor();
        }
    }

    ImGui::Spacing();
    ImGui::Checkbox("White to move", &setup_.white_to_move);
    ImGui::Text("Castling:");
    const char* labels[4] = {"K", "Q", "k", "q"};
    for (int i = 0; i < 4; ++i)
    {
        ImGui::SameLine();
        ImGui::Checkbox(labels[i], &setup_.castling[i]);
    }
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 3);
    ImGui::InputText("En passant square", setup_.ep.data(), setup_.ep.size());

    if (ImGui::Button("Clear board"))
        setup_.board.fill(NoPiece);
    ImGui::SameLine();
    if (ImGui::Button("Start position"))
    {
        const Position start;
        for (int s = 0; s < 64; ++s)
            setup_.board[static_cast<std::size_t>(s)] = start.piece_on(static_cast<Square>(s));
        setup_.white_to_move = true;
        for (bool& c : setup_.castling)
            c = true;
    }

    ImGui::TextDisabled("%s", setup_fen().c_str());
    if (ImGui::Button("Apply"))
        apply_setup();
    ImGui::SameLine();
    if (ImGui::Button("Cancel"))
        setup_.active = false;
    if (!setup_.error.empty())
        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", setup_.error.c_str());
}

// ---------------------------------------------------------------------------
// Debug windows
// ---------------------------------------------------------------------------

namespace
{
constexpr const char* BitboardNames[] = {
    "None",
    "Occupied",
    "White pieces",
    "Black pieces",
    "White pawns",
    "White knights",
    "White bishops",
    "White rooks",
    "White queens",
    "White king",
    "Black pawns",
    "Black knights",
    "Black bishops",
    "Black rooks",
    "Black queens",
    "Black king",
    "White attacks",
    "Black attacks",
    "Checkers",
    "Pinned (side to move)",
    "En passant square",
};
} // namespace

Bitboard App::selected_bitboard() const
{
    if (!show_bitboards_)
        return 0;
    const Position& pos = game_.position();
    const int i = bitboard_index_;
    if (i == 0)
        return 0;
    if (i == 1)
        return pos.pieces();
    if (i == 2 || i == 3)
        return pos.pieces(i == 2 ? White : Black);
    if (i >= 4 && i < 16)
        return pos.pieces(i < 10 ? White : Black, static_cast<PieceType>((i - 4) % 6));
    if (i == 16 || i == 17)
        return pos.attack_map(i == 16 ? White : Black);
    if (i == 18)
        return pos.checkers();
    if (i == 19)
        return pos.pinned(pos.side_to_move());
    if (i == 20)
        return pos.ep_square() == NoSquare ? 0 : square_bb(pos.ep_square());
    return 0;
}

void App::draw_bitboard_window()
{
    if (!ImGui::Begin(BitboardWindow, &show_bitboards_))
    {
        ImGui::End();
        return;
    }
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14);
    ImGui::Combo("Bitboard", &bitboard_index_, BitboardNames, IM_COUNTOF(BitboardNames));
    const Bitboard b = selected_bitboard();
    ImGui::Text("0x%016llx   (%d squares)", static_cast<unsigned long long>(b), popcount(b));
    ImGui::ColorEdit4("Overlay colour", &board_style_.overlay.x, ImGuiColorEditFlags_NoInputs);

    // Small 8x8 grid view (rank 8 on top).
    const float cell = ImGui::GetFontSize() * 1.2f;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int rank = 7; rank >= 0; --rank)
    {
        for (int file = 0; file < 8; ++file)
        {
            const ImVec2 min(origin.x + static_cast<float>(file) * cell,
                             origin.y + static_cast<float>(7 - rank) * cell);
            const ImVec2 max(min.x + cell - 1, min.y + cell - 1);
            const bool set = test(b, make_square(file, rank));
            dl->AddRectFilled(min, max, set ? ImGui::GetColorU32(board_style_.overlay) : IM_COL32(60, 60, 60, 255));
        }
    }
    ImGui::Dummy(ImVec2(cell * 8, cell * 8));
    ImGui::End();
}

void App::draw_perft_window()
{
    if (!ImGui::Begin(PerftWindow, &show_perft_))
    {
        ImGui::End();
        return;
    }

    const bool running = perft_.running.load();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
    ImGui::SliderInt("Depth", &perft_.depth, 1, 7);
    ImGui::SameLine();
    ImGui::BeginDisabled(running);
    if (ImGui::Button("Run perft"))
    {
        if (perft_.worker.joinable())
            perft_.worker.join();
        perft_.running = true;
        const Position root = game_.position();
        const int depth = perft_.depth;
        perft_.worker = std::jthread([this, root, depth] {
            const auto t0 = std::chrono::steady_clock::now();
            std::vector<std::pair<std::string, std::uint64_t>> rows;
            std::uint64_t total = 0;
            Position pos = root;
            for (Move m : legal_moves(pos))
            {
                pos.make_move(m);
                const std::uint64_t n = perft_parallel(pos, depth - 1);
                pos.unmake_move(m);
                Position copy = root;
                rows.emplace_back(std::format("{} ({})", to_san(copy, m), to_uci(m)), n);
                total += n;
            }
            const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::lock_guard lock(perft_.mutex);
            perft_.fen = root.fen();
            perft_.nodes = total;
            perft_.seconds = s;
            perft_.divide = std::move(rows);
            perft_.running = false;
        });
    }
    ImGui::EndDisabled();
    help_marker("Counts the leaf nodes of the legal move tree of the current position (multithreaded). "
                "Use it to verify the move generator against known results.");

    if (running)
    {
        ImGui::TextDisabled("running...");
        ImGui::End();
        return;
    }

    std::lock_guard lock(perft_.mutex);
    if (!perft_.fen.empty())
    {
        ImGui::Text("Nodes %llu   %.3f s   %.1f Mnps", static_cast<unsigned long long>(perft_.nodes), perft_.seconds,
                    perft_.seconds > 0 ? static_cast<double>(perft_.nodes) / perft_.seconds / 1e6 : 0.0);
        ImGui::TextDisabled("%s", perft_.fen.c_str());
        if (ImGui::BeginTable("##divide", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Borders))
        {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Move");
            ImGui::TableSetupColumn("Nodes");
            ImGui::TableHeadersRow();
            for (const auto& [move, nodes] : perft_.divide)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(move.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%llu", static_cast<unsigned long long>(nodes));
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();
}

void App::draw_settings_window()
{
    if (!ImGui::Begin(SettingsWindow, &show_settings_))
    {
        ImGui::End();
        return;
    }
    ImGui::SeparatorText("Board");
    ImGui::ColorEdit3("Light squares", &board_style_.light.x);
    ImGui::ColorEdit3("Dark squares", &board_style_.dark.x);
    ImGui::ColorEdit4("Last move", &board_style_.last_move.x);
    ImGui::ColorEdit4("Selection", &board_style_.selected.x);
    ImGui::ColorEdit4("Check", &board_style_.check.x);
    ImGui::ColorEdit4("Move hints", &board_style_.hint.x);
    ImGui::Checkbox("Coordinates", &board_style_.coordinates);
    ImGui::SameLine();
    ImGui::Checkbox("Legal move hints", &board_style_.legal_hints);
    ImGui::SameLine();
    ImGui::Checkbox("Flipped", &board_style_.flipped);
    ImGui::Checkbox("Animate moves", &board_style_.animate);
    if (board_style_.animate)
    {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
        ImGui::SliderFloat("Duration", &board_style_.animation_seconds, 0.05f, 1.0f, "%.2f s");
    }
    if (ImGui::Button("Reset colours"))
    {
        const BoardStyle defaults;
        board_style_.light = defaults.light;
        board_style_.dark = defaults.dark;
        board_style_.last_move = defaults.last_move;
        board_style_.selected = defaults.selected;
        board_style_.check = defaults.check;
        board_style_.hint = defaults.hint;
    }

    ImGui::SeparatorText("Interface");
    ImGuiStyle& style = ImGui::GetStyle();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
    ImGui::SliderFloat("UI scale", &style.FontScaleMain, 0.5f, 3.0f, "%.2f");
    ImGui::Text("%.1f FPS", static_cast<double>(ImGui::GetIO().Framerate));
    ImGui::End();
}

} // namespace ui
