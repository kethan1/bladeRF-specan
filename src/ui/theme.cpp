#include "ui/theme.hpp"

#include "specan_assets.hpp"

namespace specan::theme {
namespace {

constexpr float FONT_SIZE = 15.0F;

ImVec4 with_alpha(ImU32 color, float alpha) {
    ImVec4 result = ImGui::ColorConvertU32ToFloat4(color);
    result.w = alpha;
    return result;
}

void load_font() {
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    const auto font = specan_assets::Roboto_Regular_ttf;
    ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(font.data()),
                                               static_cast<int>(font.size()), FONT_SIZE, &config);
}

} // namespace

void apply(float scale) {
    load_font();
    ImGui::StyleColorsDark();

    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = {12.0F, 8.0F};
    style.FramePadding = {8.0F, 3.0F};
    style.ItemSpacing = {8.0F, 6.0F};
    style.WindowBorderSize = 0.0F;
    style.ChildBorderSize = 0.0F;
    style.FrameRounding = 3.0F;
    style.GrabRounding = 3.0F;
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;

    constexpr ImU32 CONTROL = IM_COL32(0x2a, 0x2c, 0x31, 0xff);
    constexpr ImU32 CONTROL_HOVERED = IM_COL32(0x38, 0x3b, 0x42, 0xff);
    constexpr ImU32 ACCENT = IM_COL32(0x33, 0x8c, 0xed, 0xff);
    const auto set = [&](ImGuiCol target, ImU32 color, float alpha = 1.0F) {
        style.Colors[target] = with_alpha(color, alpha);
    };
    set(ImGuiCol_Text, LABEL);
    set(ImGuiCol_TextDisabled, MUTED);
    set(ImGuiCol_WindowBg, SURFACE);
    set(ImGuiCol_ChildBg, PANEL);
    set(ImGuiCol_PopupBg, PANEL);
    set(ImGuiCol_FrameBg, CONTROL);
    set(ImGuiCol_FrameBgHovered, CONTROL_HOVERED);
    set(ImGuiCol_FrameBgActive, CONTROL_HOVERED);
    set(ImGuiCol_Button, CONTROL);
    set(ImGuiCol_ButtonHovered, CONTROL_HOVERED);
    set(ImGuiCol_ButtonActive, ACCENT, 0.6F);
    set(ImGuiCol_Header, ACCENT, 0.35F);
    set(ImGuiCol_HeaderHovered, ACCENT, 0.5F);
    set(ImGuiCol_HeaderActive, ACCENT, 0.6F);
    set(ImGuiCol_CheckMark, INK);
    set(ImGuiCol_SliderGrab, IM_COL32(0x55, 0x5a, 0x64, 0xff));
    set(ImGuiCol_SliderGrabActive, IM_COL32(0x6a, 0x70, 0x7c, 0xff));
    set(ImGuiCol_ScrollbarBg, PANEL);
    set(ImGuiCol_NavCursor, ACCENT);
}

} // namespace specan::theme
