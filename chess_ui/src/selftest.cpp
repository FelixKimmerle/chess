#include "selftest.hpp"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "app.hpp"

namespace ui
{

using namespace chess;

namespace
{

// One step of the script; returns true when it is done and the next one may run.
using Action = std::function<bool(App&)>;

} // namespace

struct SelfTest::Impl
{
    std::vector<Action> script;
    std::size_t index = 0;
    int wait = 0;
    int checks = 0;
    int failures = 0;
    ImVec2 board_min, board_max; // tracked board position

    void add(Action a) { script.push_back(std::move(a)); }

    void frames(int n)
    {
        add([this, n](App&) {
            if (wait == 0)
                wait = n;
            return --wait == 0;
        });
    }

    void move_to(Square s)
    {
        add([s](App& app) {
            if (auto c = app.board_view().square_center(s))
                ImGui::GetIO().AddMousePosEvent(c->x, c->y);
            return true;
        });
        frames(2);
    }

    void button(bool down)
    {
        add([down](App&) {
            ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down);
            return true;
        });
        frames(2);
    }

    void drag(Square from, Square to)
    {
        move_to(from);
        button(true);
        move_to(to);
        button(false);
        frames(2);
    }

    void click(Square s)
    {
        move_to(s);
        button(true);
        button(false);
    }

    void key(ImGuiKey k)
    {
        add([k](App&) {
            ImGui::GetIO().AddKeyEvent(k, true);
            return true;
        });
        frames(1);
        add([k](App&) {
            ImGui::GetIO().AddKeyEvent(k, false);
            return true;
        });
        frames(3);
    }

    void expect(std::function<bool(const App&)> pred, std::string what)
    {
        add([this, pred = std::move(pred), what = std::move(what)](App& app) {
            ++checks;
            const bool ok = pred(app);
            failures += ok ? 0 : 1;
            std::printf("[selftest] %s %s\n", ok ? "PASS" : "FAIL", what.c_str());
            return true;
        });
    }

    void wait_until(std::function<bool(const App&)> pred, int max_frames, std::string what)
    {
        add([this, pred, max_frames, what, n = 0](App& app) mutable {
            if (pred(app))
                return true;
            if (++n < max_frames)
                return false;
            ++checks;
            ++failures;
            std::printf("[selftest] FAIL timeout: %s\n", what.c_str());
            return true;
        });
    }

    static bool last_san_is(const App& app, const char* san)
    {
        const PlayedMove* last = app.game().last_move();
        return last && last->san == san;
    }
};

SelfTest::SelfTest() : impl_(std::make_unique<Impl>())
{
    Impl& t = *impl_;
    t.frames(10);

    // Drag and drop
    t.drag(E2, E4);
    t.expect([](const App& a) { return Impl::last_san_is(a, "e4"); }, "drag & drop e2-e4");

    // Click-click
    t.click(E7);
    t.click(E5);
    t.expect([](const App& a) { return Impl::last_san_is(a, "e5"); }, "click-click e7-e5");

    // Illegal move is rejected
    t.drag(D1, D5);
    t.expect([](const App& a) { return a.game().history().size() == 2; }, "illegal Qd1-d5 rejected");

    // Engine move via shortcut
    t.key(ImGuiKey_Space);
    t.wait_until([](const App& a) { return a.game().history().size() == 3; }, 600, "engine reply to Space");
    t.expect([](const App& a) { return a.game().history().size() == 3; }, "engine played a move");

    // Undo / redo with the arrow keys
    t.key(ImGuiKey_LeftArrow);
    t.expect([](const App& a) { return a.game().history().size() == 2; }, "left arrow undoes");
    t.key(ImGuiKey_RightArrow);
    t.expect([](const App& a) { return a.game().history().size() == 3; }, "right arrow redoes");

    // Promotion through the popup
    t.add([](App& app) { return app.load_fen("4k3/1P6/8/8/8/8/8/4K3 w - - 0 1"); });
    t.frames(3);
    t.drag(B7, B8);
    t.expect([](const App& a) { return a.board_view().promotion_pending(); }, "promotion popup opens");
    t.add([](App&) {
        // The first button in the popup is the queen.
        ImGuiContext& g = *ImGui::GetCurrentContext();
        if (g.OpenPopupStack.empty() || !g.OpenPopupStack.back().Window)
            return true;
        const ImGuiWindow* popup = g.OpenPopupStack.back().Window;
        const ImGuiStyle& style = ImGui::GetStyle();
        const float x = popup->Pos.x + style.WindowPadding.x + style.FramePadding.x + 8;
        const float y =
            popup->Pos.y + style.WindowPadding.y + ImGui::GetTextLineHeightWithSpacing() + style.FramePadding.y + 8;
        ImGui::GetIO().AddMousePosEvent(x, y);
        return true;
    });
    t.frames(2);
    t.button(true);
    t.button(false);
    t.frames(2);
    t.expect([](const App& a) { return Impl::last_san_is(a, "b8=Q+"); }, "promotion to queen via popup");

    // The board must not move or resize while playing against the engine
    // (it used to jump whenever the eval bar appeared / disappeared).
    t.add([](App& app) {
        app.set_engine_plays(Black, true);
        return app.load_fen(std::string(StartFen));
    });
    t.frames(5);
    t.add([this_ = &t](App& app) {
        this_->board_min = this_->board_max = *app.board_view().square_center(A1);
        return true;
    });
    auto track = [&t](App& app) {
        const ImVec2 c = *app.board_view().square_center(A1);
        t.board_min = ImVec2(std::min(t.board_min.x, c.x), std::min(t.board_min.y, c.y));
        t.board_max = ImVec2(std::max(t.board_max.x, c.x), std::max(t.board_max.y, c.y));
    };
    for (Square from : {D2, G1})
    {
        const Square to = from == D2 ? D4 : F3;
        t.add([track](App& app) {
            track(app);
            return true;
        });
        t.drag(from, to);
        t.wait_until(
            [track, n = from == D2 ? 2u : 4u](const App& a) {
                track(const_cast<App&>(a));
                return a.game().history().size() == n;
            },
            600, "engine reply");
        for (int i = 0; i < 20; ++i)
        {
            t.add([track](App& app) {
                track(app);
                return true;
            });
            t.frames(2);
        }
    }
    t.expect([&t](const App&) { return t.board_min.x == t.board_max.x && t.board_min.y == t.board_max.y; },
             "board stays in place while playing the engine");

    // "Move now" must interrupt a long search instead of restarting it.
    // a) while analysing
    t.add([](App& app) {
        app.set_engine_plays(Black, false);
        app.set_think_time_ms(20000);
        app.set_analysis(true);
        return app.load_fen(std::string(StartFen));
    });
    t.frames(60);
    t.key(ImGuiKey_Space);
    t.wait_until([](const App& a) { return a.game().history().size() == 1; }, 30, "move now during analysis");
    t.expect([](const App& a) { return a.game().history().size() == 1; }, "move now plays the analysis move at once");

    // b) while the engine is thinking about its own move
    t.add([](App& app) {
        app.set_analysis(false);
        app.set_engine_plays(Black, true);
        return app.load_fen(std::string(StartFen));
    });
    t.frames(3);
    t.drag(E2, E4);
    t.frames(30); // engine is now thinking (20 s budget)
    t.key(ImGuiKey_Space);
    t.wait_until([](const App& a) { return a.game().history().size() == 2; }, 30, "move now while engine thinks");
    t.expect([](const App& a) { return a.game().history().size() == 2; }, "move now interrupts the engine's search");
    t.add([](App& app) {
        app.set_engine_plays(Black, false);
        return true;
    });
    t.frames(5);
}

SelfTest::~SelfTest() = default;

bool SelfTest::step(App& app)
{
    Impl& t = *impl_;
    while (t.index < t.script.size())
    {
        if (!t.script[t.index](app))
            return true; // action needs more frames
        ++t.index;
        if (t.wait > 0)
            return true; // a wait was armed
        // Input events must be spread over frames: stop after any action that queued input.
        if (!ImGui::GetCurrentContext()->InputEventsQueue.empty())
            return true;
    }
    std::printf("[selftest] %d/%d checks passed\n", t.checks - t.failures, t.checks);
    return false;
}

bool SelfTest::passed() const noexcept
{
    return impl_->failures == 0 && impl_->index >= impl_->script.size();
}

} // namespace ui
