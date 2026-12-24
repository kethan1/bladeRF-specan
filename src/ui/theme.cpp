#include "ui/theme.hpp"

#include "specan_assets.hpp"

namespace specan::theme {
namespace {

constexpr float kFontSize = 15.0F;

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
                                               static_cast<int>(font.size()), kFontSize, &config);
}

}  // namespace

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

    constexpr ImU32 kControl = IM_COL32(0x2a, 0x2c, 0x31, 0xff);
    constexpr ImU32 kControlHovered = IM_COL32(0x38, 0x3b, 0x42, 0xff);
    constexpr ImU32 kAccent = IM_COL32(0x33, 0x8c, 0xed, 0xff);
    const auto set = [&](ImGuiCol target, ImU32 color, float alpha = 1.0F) {
        style.Colors[target] = with_alpha(color, alpha);
    };
    set(ImGuiCol_Text, kLabel);
    set(ImGuiCol_TextDisabled, kMuted);
    set(ImGuiCol_WindowBg, kSurface);
    set(ImGuiCol_ChildBg, kPanel);
    set(ImGuiCol_PopupBg, kPanel);
    set(ImGuiCol_FrameBg, kControl);
    set(ImGuiCol_FrameBgHovered, kControlHovered);
    set(ImGuiCol_FrameBgActive, kControlHovered);
    set(ImGuiCol_Button, kControl);
    set(ImGuiCol_ButtonHovered, kControlHovered);
    set(ImGuiCol_ButtonActive, kAccent, 0.6F);
    set(ImGuiCol_Header, kAccent, 0.35F);
    set(ImGuiCol_HeaderHovered, kAccent, 0.5F);
    set(ImGuiCol_HeaderActive, kAccent, 0.6F);
    set(ImGuiCol_CheckMark, kInk);
    set(ImGuiCol_SliderGrab, IM_COL32(0x55, 0x5a, 0x64, 0xff));
    set(ImGuiCol_SliderGrabActive, IM_COL32(0x6a, 0x70, 0x7c, 0xff));
    set(ImGuiCol_ScrollbarBg, kPanel);
    set(ImGuiCol_NavCursor, kAccent);
}

}  // namespace specan::theme
