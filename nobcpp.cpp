// Build script of chess (https://github.com/FelixKimmerle/nobcpp):
//
//     c++ -std=c++20 -o nobcpp nobcpp.cpp          once, it rebuilds itself afterwards
//     ./nobcpp release                             build everything
//     ./nobcpp release run chess_ui                the ImGui frontend (debug: with Vulkan validation)
//     ./nobcpp release run chess_terminal          arguments go after --, e.g. -- perft 6
//     ./nobcpp release run chess_tests             unit tests + full perft suite
//     ./nobcpp asan run chess_tests -- "-tce=*deep*"     without the deep perft suite
//
// Options of this script (./nobcpp help lists them):
//     --no-ui        without chess_ui: no SDL3, no ImGui, no Vulkan
//     --no-tests     without chess_tests: no doctest
//     --native       compile with -march=native
//     --pext         BMI2 PEXT for slider attacks (Intel Haswell+ or AMD Zen 3+)
#include "nobcpp.hpp"

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

namespace
{
    namespace fs = std::filesystem;

    // For our own code, never for dependencies.
    void set_warnings(nob::Target& target)
    {
        if (!nob::target_windows)
        {
            nob::append(target.flags.compile_flags,
                        {"-Wshadow", "-Wconversion", "-Wnon-virtual-dtor", "-Wold-style-cast", "-Woverloaded-virtual",
                         "-Wnull-dereference", "-Wdouble-promotion", "-Wimplicit-fallthrough"});
        }
    }

    // Loader and headers come from the system, or from the Vulkan SDK on Windows.
    std::shared_ptr<nob::Target> find_vulkan(nob::Build& b)
    {
        if (b.has_pkg_config("vulkan"))
        {
            return b.pkg_config("vulkan");
        }
        auto vulkan = b.header_lib("vulkan_loader");
        const char* sdk = std::getenv("VULKAN_SDK"); // set by the installer of the SDK
        if (nob::target_windows && sdk && *sdk)
        {
            vulkan->system_include_dir(fs::path(sdk) / "Include");
            vulkan->link_lib((fs::path(sdk) / "Lib" / "vulkan-1.lib").string());
        }
        else
        {
            vulkan->link_lib("vulkan");
        }
        return vulkan;
    }
} // namespace

int main(int argc, char** argv)
{
    nob::rebuild_self(__FILE__, argc, argv, {"nobcpp.hpp"});

    nob::Build b(argc, argv);
    b.flags.std = 23;
    b.flags.warnings = nob::Warnings::Extra;

    const bool with_ui = b.flag("ui", true, "build chess_ui (SDL3, Dear ImGui and Vulkan)");
    const bool with_tests = b.flag("tests", true, "build chess_tests (doctest)");
    // Both get their own build directory, e.g. build/release-native
    const bool native = b.flag("native", false, "compile with -march=native", /*affects_build_dir=*/true);
    const bool pext = b.flag("pext", false, "use BMI2 PEXT for slider attacks", /*affects_build_dir=*/true);

    // ------------------------------------------------------------------ Engine
    auto core = b.static_lib("chess_core", "chess_core/src");
    core->include_dir("chess_core/include");
    set_warnings(*core);
    if (!nob::target_windows)
    {
        core->public_flags.compile_flags.push_back("-pthread");
        if (native)
        {
            core->public_flags.compile_flags.push_back("-march=native");
        }
    }
    if (pext) // changes inline code in attacks.hpp, so it is public
    {
        core->define("CHESS_USE_PEXT", /*is_public=*/true);
        if (!nob::target_windows)
        {
            core->public_flags.compile_flags.push_back("-mbmi2");
        }
    }

    auto terminal = b.executable("chess_terminal", "chess_terminal/src");
    terminal->link(core);
    set_warnings(*terminal);

    // ------------------------------------------------------------------ Tests
    if (with_tests)
    {
        auto doctest_src = b.fetch("doctest", {.git = "https://github.com/doctest/doctest", .ref = "v2.5.3"});
        auto doctest = b.header_lib("doctest", doctest_src->dir(), /*system=*/true);

        auto tests = b.executable("chess_tests", "chess_core/tests");
        tests->link(core).link(doctest);
        set_warnings(*tests);
    }

    // ------------------------------------------------------------------ ImGui frontend
    if (with_ui)
    {
        auto vulkan = find_vulkan(b);
        auto sdl = b.cmake(b.fetch("SDL3", {.git = "https://github.com/libsdl-org/SDL", .ref = "release-3.4.18"}),
                           {.targets = {"SDL3::SDL3-static"},
                            .options = {"SDL_SHARED=OFF", "SDL_STATIC=ON", "SDL_TEST_LIBRARY=OFF", "SDL_TESTS=OFF",
                                        "SDL_EXAMPLES=OFF"}});

        auto imgui_src = b.fetch("imgui", {.git = "https://github.com/ocornut/imgui", .ref = "v1.93.0-docking"});
        auto imgui = b.static_lib("imgui");
        imgui->add_sources(imgui_src->dir(), /*recursive=*/false)
            .add_source(*imgui_src / "backends/imgui_impl_sdl3.cpp")
            .add_source(*imgui_src / "backends/imgui_impl_vulkan.cpp")
            .system_include_dir(imgui_src->dir())
            .system_include_dir(*imgui_src / "backends");
        imgui->flags.warnings = nob::Warnings::Off; // not our code
        imgui->link(sdl).link(vulkan);

        // Loads the piece images. stb has no releases.
        auto stb_src = b.fetch(
            "stb", {.git = "https://github.com/nothings/stb", .commit = "a7d4c2175630e1ea5b6f8dd00ab96fed0b97b96d"});
        auto stb = b.header_lib("stb", stb_src->dir(), /*system=*/true);

        auto ui = b.executable("chess_ui", "chess_ui/src");
        ui->link(core).link(imgui).link(stb);
        set_warnings(*ui);
        // The assets are next to the executable, the source tree is the fallback if it was moved.
        ui->add_copy("chess_ui/assets", b.output_dir() / "assets");
        ui->define("CHESS_UI_SOURCE_ASSETS=\"" + fs::absolute("chess_ui/assets").generic_string() + "\"");
    }

    return b.run();
}
