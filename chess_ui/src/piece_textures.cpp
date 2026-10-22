#include "piece_textures.hpp"

#include <cstring>
#include <vector>

#include <imgui_internal.h> // RegisterUserTexture

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include <stb_image.h>

namespace ui
{

namespace
{

constexpr const char* PieceNames[6] = {"pawn", "knight", "bishop", "rook", "queen", "king"};
constexpr int BaseCell = 256;

struct Image
{
    int width = 0;
    int height = 0;
    std::vector<unsigned char> rgba;
};

// Halves an RGBA image with a 2x2 box filter. Colours are averaged with
// alpha weighting so transparent pixels do not darken the edges.
Image downsample(const Image& src)
{
    Image dst;
    dst.width = src.width / 2;
    dst.height = src.height / 2;
    dst.rgba.resize(static_cast<std::size_t>(dst.width * dst.height * 4));
    for (int y = 0; y < dst.height; ++y)
    {
        for (int x = 0; x < dst.width; ++x)
        {
            float rgb[3] = {0, 0, 0};
            float alpha = 0;
            for (int dy = 0; dy < 2; ++dy)
            {
                for (int dx = 0; dx < 2; ++dx)
                {
                    const auto* p = &src.rgba[static_cast<std::size_t>(((2 * y + dy) * src.width + 2 * x + dx) * 4)];
                    const float a = p[3] / 255.0f;
                    for (int c = 0; c < 3; ++c)
                        rgb[c] += p[c] * a;
                    alpha += a;
                }
            }
            auto* d = &dst.rgba[static_cast<std::size_t>((y * dst.width + x) * 4)];
            for (int c = 0; c < 3; ++c)
                d[c] = static_cast<unsigned char>(alpha > 0 ? rgb[c] / alpha + 0.5f : 0);
            d[3] = static_cast<unsigned char>(alpha / 4.0f * 255.0f + 0.5f);
        }
    }
    return dst;
}

// Loads a piece image and fits it (centred, unscaled) into a BaseCell square.
bool load_cell(const std::filesystem::path& file, Image& out, std::string& error)
{
    int w = 0;
    int h = 0;
    int channels = 0;
    unsigned char* data = stbi_load(file.string().c_str(), &w, &h, &channels, 4);
    if (!data)
    {
        error = "cannot load " + file.string() + ": " + stbi_failure_reason();
        return false;
    }
    out.width = BaseCell;
    out.height = BaseCell;
    out.rgba.assign(static_cast<std::size_t>(BaseCell * BaseCell * 4), 0);
    const int ox = (BaseCell - std::min(w, BaseCell)) / 2;
    const int oy = (BaseCell - std::min(h, BaseCell)) / 2;
    for (int y = 0; y < std::min(h, BaseCell); ++y)
        std::memcpy(&out.rgba[static_cast<std::size_t>(((oy + y) * BaseCell + ox) * 4)],
                    &data[static_cast<std::size_t>(y * w * 4)], static_cast<std::size_t>(std::min(w, BaseCell) * 4));
    stbi_image_free(data);
    return true;
}

} // namespace

PieceTextures::PieceTextures() = default;

PieceTextures::~PieceTextures()
{
    release();
}

bool PieceTextures::load(const std::filesystem::path& dir)
{
    // 12 cells per level: index = color * 6 + type (same as chess::Piece).
    std::array<Image, 12> cells;
    for (int c = 0; c < 2; ++c)
    {
        for (int t = 0; t < 6; ++t)
        {
            const auto file = dir / (std::string(c == 0 ? "w_" : "b_") + PieceNames[t] + ".png");
            if (!load_cell(file, cells[static_cast<std::size_t>(c * 6 + t)], error_))
                return false;
        }
    }

    int cell = BaseCell;
    for (auto& level : levels_)
    {
        // Atlas: 6 columns (piece types) x 2 rows (colours).
        auto tex = std::make_unique<ImTextureData>();
        tex->Create(ImTextureFormat_RGBA32, cell * 6, cell * 2);
        tex->UseColors = true;
        for (std::size_t i = 0; i < cells.size(); ++i)
        {
            const int col = static_cast<int>(i % 6);
            const int row = static_cast<int>(i / 6);
            for (int y = 0; y < cell; ++y)
                std::memcpy(tex->GetPixelsAt(col * cell, row * cell + y),
                            &cells[i].rgba[static_cast<std::size_t>(y * cell * 4)], static_cast<std::size_t>(cell * 4));
        }
        ImGui::RegisterUserTexture(tex.get());
        level.texture = std::move(tex);
        level.cell = cell;

        cell /= 2;
        for (auto& img : cells)
            img = downsample(img);
    }
    loaded_ = true;
    return true;
}

const PieceTextures::Level& PieceTextures::level_for(float size) const
{
    // Smallest level that is still at least as large as the target.
    const Level* level = &levels_[0];
    for (const auto& l : levels_)
        if (static_cast<float>(l.cell) >= size)
            level = &l;
    return *level;
}

void PieceTextures::uv(chess::Piece piece, ImVec2& uv0, ImVec2& uv1)
{
    const float u = static_cast<float>(chess::type_of(piece)) / 6.0f;
    const float v = static_cast<float>(chess::color_of(piece)) / 2.0f;
    uv0 = ImVec2(u, v);
    uv1 = ImVec2(u + 1.0f / 6.0f, v + 0.5f);
}

void PieceTextures::draw(ImDrawList* list, chess::Piece piece, ImVec2 min, ImVec2 max, ImU32 tint) const
{
    if (!loaded_ || piece == chess::NoPiece)
        return;
    ImVec2 uv0, uv1;
    uv(piece, uv0, uv1);
    list->AddImage(level_for(max.x - min.x).texture->GetTexRef(), min, max, uv0, uv1, tint);
}

bool PieceTextures::button(const char* id, chess::Piece piece, float size) const
{
    if (!loaded_)
    {
        constexpr const char* Letters = "PNBRQKpnbrqk";
        return ImGui::Button(std::string(1, Letters[piece]).append("##").append(id).c_str(), ImVec2(size, size));
    }
    ImVec2 uv0, uv1;
    uv(piece, uv0, uv1);
    return ImGui::ImageButton(id, level_for(size).texture->GetTexRef(), ImVec2(size, size), uv0, uv1);
}

void PieceTextures::release()
{
    for (auto& level : levels_)
    {
        if (level.texture && ImGui::GetCurrentContext())
        {
            ImGui::UnregisterUserTexture(level.texture.get());
            // GPU resources were already freed by ImGui_ImplVulkan_Shutdown(), which
            // destroys every registered texture - call release() after it.
        }
        level.texture.reset();
    }
    loaded_ = false;
}

} // namespace ui
