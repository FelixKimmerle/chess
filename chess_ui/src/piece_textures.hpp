#pragma once

#include <array>
#include <filesystem>
#include <memory>
#include <string>

#include <imgui.h>

#include "chess/types.hpp"

namespace ui
{

// Piece images packed into texture atlases at several resolutions (a manual
// mip chain), uploaded through Dear ImGui's user texture mechanism so the
// renderer backend handles the GPU side.
class PieceTextures
{
  public:
    PieceTextures();
    ~PieceTextures();
    PieceTextures(const PieceTextures&) = delete;
    PieceTextures& operator=(const PieceTextures&) = delete;

    // Loads <dir>/{w,b}_{pawn,knight,...}.png. Returns false (with a message
    // in error()) if any file is missing; the board then falls back to letters.
    bool load(const std::filesystem::path& dir);
    [[nodiscard]] bool loaded() const noexcept { return loaded_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }

    // Draws a piece into the rectangle [min, max].
    void draw(ImDrawList* list, chess::Piece piece, ImVec2 min, ImVec2 max, ImU32 tint = IM_COL32_WHITE) const;

    // ImGui::ImageButton showing a piece. Returns true when clicked.
    bool button(const char* id, chess::Piece piece, float size) const;

    // Call after ImGui_ImplVulkan_Shutdown() and before ImGui::DestroyContext().
    void release();

  private:
    static constexpr int Levels = 3; // 256, 128, 64 px per piece

    struct Level
    {
        std::unique_ptr<ImTextureData> texture;
        int cell = 0; // pixel size of one piece cell
    };

    [[nodiscard]] const Level& level_for(float size) const;
    static void uv(chess::Piece piece, ImVec2& uv0, ImVec2& uv1);

    std::array<Level, Levels> levels_;
    bool loaded_ = false;
    std::string error_;
};

} // namespace ui
