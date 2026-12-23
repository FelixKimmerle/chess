#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_vulkan.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

#include "app.hpp"
#include "selftest.hpp"
#include "vulkan_context.hpp"

namespace
{

// Assets are copied next to the executable by nobcpp.cpp; fall back to the source
// tree so running from an IDE build directory works too.
std::filesystem::path find_assets()
{
    std::vector<std::filesystem::path> candidates;
    if (const char* env = std::getenv("CHESS_ASSETS"))
        candidates.emplace_back(env);
    if (const char* base = SDL_GetBasePath())
        candidates.emplace_back(std::filesystem::path(base) / "assets");
#ifdef CHESS_UI_SOURCE_ASSETS
    candidates.emplace_back(CHESS_UI_SOURCE_ASSETS);
#endif
    for (const auto& c : candidates)
        if (std::filesystem::exists(c / "pieces"))
            return c;
    return candidates.empty() ? std::filesystem::path("assets") : candidates.front();
}

} // namespace

constexpr const char* Usage = R"(usage: chess_ui [options]
  --fen "<FEN>"       start from this position
  --analyze           start with engine analysis enabled
  --flip              black at the bottom
  --debug             open the bitboard and perft windows
  --selftest          run a scripted UI test with synthetic input and exit
  --validation        enable the Vulkan validation layer (default in debug builds)
  --no-validation     disable it
)";

int main(int argc, char** argv)
{
    bool validation = false;
#ifndef NDEBUG
    validation = true;
#endif
    ui::StartupOptions options;
    std::unique_ptr<ui::SelfTest> selftest;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--validation")
            validation = true;
        else if (arg == "--no-validation")
            validation = false;
        else if (arg == "--fen" && i + 1 < argc)
            options.fen = argv[++i];
        else if (arg == "--analyze")
            options.analyze = true;
        else if (arg == "--flip")
            options.flipped = true;
        else if (arg == "--debug")
            options.show_debug = true;
        else if (arg == "--selftest")
            selftest = std::make_unique<ui::SelfTest>();
        else
        {
            std::fprintf(stderr, "%s", Usage);
            return arg == "-h" || arg == "--help" ? 0 : 1;
        }
    }

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    const float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    const SDL_WindowFlags flags =
        SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    SDL_Window* window =
        SDL_CreateWindow("Chess", static_cast<int>(1400 * scale), static_cast<int>(900 * scale), flags);
    if (!window)
    {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return 1;
    }

    {
        ui::VulkanContext vulkan;
        if (!vulkan.init(window, validation))
        {
            SDL_DestroyWindow(window);
            SDL_Quit();
            return 1;
        }
        SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        SDL_ShowWindow(window);

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
        // Multi-viewports are left off: SDL3 cannot position windows on Wayland.

        // Keep imgui.ini in the per user config dir instead of the working directory.
        std::string ini_path;
        if (char* pref = SDL_GetPrefPath("chess", "chess_ui"))
        {
            ini_path = std::string(pref) + "imgui.ini";
            SDL_free(pref);
            io.IniFilename = ini_path.c_str();
        }

        ImGui::StyleColorsDark();
        ImGuiStyle& style = ImGui::GetStyle();
        style.FontSizeBase = 16.0f;
        style.FrameRounding = 3.0f;
        style.GrabRounding = 3.0f;
        style.TabRounding = 3.0f;
        style.ScaleAllSizes(scale);
        style.FontScaleDpi = scale;
        io.ConfigDpiScaleFonts = true;

        ImGui_ImplSDL3_InitForVulkan(window);
        ImGui_ImplVulkan_InitInfo init_info = vulkan.imgui_init_info();
        ImGui_ImplVulkan_Init(&init_info);

        {
            ui::App app(find_assets(), options);

            bool done = false;
            while (!done)
            {
                SDL_Event event;
                while (SDL_PollEvent(&event))
                {
                    ImGui_ImplSDL3_ProcessEvent(&event);
                    if (event.type == SDL_EVENT_QUIT)
                        done = true;
                    if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                        event.window.windowID == SDL_GetWindowID(window))
                        done = true;
                }
                if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)
                {
                    SDL_Delay(10);
                    continue;
                }

                vulkan.update_swapchain(window);

                ImGui_ImplVulkan_NewFrame();
                ImGui_ImplSDL3_NewFrame();
                if (selftest && !selftest->step(app))
                    done = true;
                ImGui::NewFrame();
                app.frame();
                ImGui::Render();
                vulkan.render(ImGui::GetDrawData(), app.clear_color());

                done = done || app.quit_requested();
            }

            vulkan.wait_idle();
            ImGui_ImplVulkan_Shutdown(); // also frees the piece textures on the GPU
            app.release_textures();
        }
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        vulkan.shutdown();
    }

    SDL_DestroyWindow(window);
    SDL_Quit();
    return selftest && !selftest->passed() ? 1 : 0;
}
