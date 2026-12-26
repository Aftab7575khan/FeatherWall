#pragma once

#include "../ui/ThemeAndBrand.hpp"
#include <array>

namespace luminawall {

struct WizardForm {
    bool isUninstall = false;
    bool darkMode = true;
    bool installedOk = false;
    bool alreadyInstalled = false;
    char installDirUtf8[1024]{};
    bool createDesktopShortcut = true;
    bool createStartMenuShortcut = true;
    bool runAtStartup = false;
    bool launchAfterInstall = true;
    bool removeUserData = false;
    std::string statusMessage;
    std::string errorMessage;
    bool resetScroll = true;
};

enum class WizardAction {
    None, Theme, Browse, Install, Portable, Launch, ShowUninstall, Uninstall, Close
};

inline float WizardScale(float dpi, float width, float height) {
    return std::clamp(std::min({dpi, width / 520.f, height / 310.f}), .85f, 2.25f);
}

inline WizardAction DrawWizard(WizardForm& form, const FontSet& fonts, const ThemeColors& th, float s) {
    using Action = WizardAction;
    Action action = Action::None;
    const auto* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {24 * s, 20 * s});
    ImGui::Begin("##SetupRoot", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    const auto start = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const auto& style = ImGui::GetStyle();
    const float gap = style.ItemSpacing.x;
    const float buttonH = std::max(ImGui::GetFrameHeight(), std::round(38 * s));

    DrawFeatherLogo(ImGui::GetWindowDrawList(), {start.x + 20*s, start.y + 20*s}, 40*s, th);
    ImGui::Dummy({40*s, 40*s});
    ImGui::SameLine(0, 14*s);
    ImGui::PushFont(fonts.title);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (40*s - ImGui::GetFontSize()) / 2);
    ImGui::TextUnformatted(form.isUninstall ? "Uninstall FeatherWall" : "FeatherWall Setup");
    ImGui::PopFont();
    ImGui::SameLine();
    const char* theme = form.darkMode ? "Light" : "Dark";
    float themeW = ImGui::CalcTextSize(theme).x + 2 * style.FramePadding.x;
    ImGui::SetCursorScreenPos({start.x + width - themeW, start.y + (40*s - buttonH) / 2});
    if (ImGui::Button(theme, {themeW, buttonH})) action = Action::Theme;
    ImGui::Spacing();

    // Measure the footer before giving the remaining space to the scrollable form.
    struct Button { const char* label; Action command; float width; };
    std::array<Button, 4> buttons{};
    int count = 0;
    float rowWidth = 0;
    auto add = [&](const char* label, Action command) {
        float w = std::ceil(ImGui::CalcTextSize(label).x + 2 * style.FramePadding.x + 6*s);
        if (count) rowWidth += gap;
        rowWidth += w;
        buttons[count++] = {label, command, w};
    };
    if (form.installedOk) {
        if (form.isUninstall) add("Close", Action::Close);
        else if (form.launchAfterInstall) add("Finish and launch", Action::Launch);
        else add("Finish", Action::Close);
    } else if (form.isUninstall) {
        add("Uninstall", Action::Uninstall);
    } else if (form.alreadyInstalled) {
        add("Update / reinstall", Action::Install);
        add("Launch app", Action::Launch);
        add("Uninstall", Action::ShowUninstall);
    } else {
        add("Install FeatherWall", Action::Install);
        add("Run portable", Action::Portable);
    }
    if (!form.installedOk) add("Cancel", Action::Close);
    else if (form.launchAfterInstall && !form.errorMessage.empty() && !form.isUninstall) add("Close", Action::Close);

    const int columns = rowWidth <= width ? count : 2;
    const int rows = (count + columns - 1) / columns;
    const float footerH = rows * buttonH + (rows - 1) * style.ItemSpacing.y;
    const float bodyH = ImGui::GetContentRegionAvail().y - footerH - 2 * style.ItemSpacing.y - 2;
    if (form.resetScroll) {
        ImGui::SetNextWindowScroll({0, 0});
        form.resetScroll = false;
    }
    ImGui::BeginChild("##SetupBody", {0, std::max(1.f, bodyH)}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground);
    ImGui::PushTextWrapPos(0);
    if (!form.errorMessage.empty()) {
        ImGui::TextColored(th.danger, "%s", form.errorMessage.c_str());
        ImGui::Spacing();
    }
    if (form.installedOk) {
        ImGui::TextColored(th.success, "%s", form.statusMessage.c_str());
        if (!form.isUninstall) {
            ImGui::TextUnformatted(form.installDirUtf8);
            ImGui::Spacing();
            ImGui::TextColored(th.textMuted, "You can uninstall FeatherWall in Windows Settings under Apps.");
        }
    } else if (form.isUninstall) {
        ImGui::TextUnformatted("This removes FeatherWall, its shortcuts and its startup entry.");
        ImGui::Spacing();
        ImGui::Checkbox("Also remove my library and settings", &form.removeUserData);
        ImGui::TextColored(th.textMuted, "Your original videos and images stay on disk.");
    } else {
        if (form.alreadyInstalled) {
            ImGui::TextColored(th.textMuted, "FeatherWall is already installed. You can update it or open the installed app.");
            ImGui::Spacing();
        }
        ImGui::PushFont(fonts.semibold);
        ImGui::TextUnformatted("Install location");
        ImGui::PopFont();
        const float browseW = ImGui::CalcTextSize("Browse...").x + 2 * style.FramePadding.x;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - gap - browseW);
        if (ImGui::InputText("##InstDir", form.installDirUtf8, sizeof(form.installDirUtf8)))
            form.errorMessage.clear();
        ImGui::SameLine();
        if (ImGui::Button("Browse...", {browseW, 0})) action = Action::Browse;
        ImGui::Spacing();
        ImGui::PushFont(fonts.semibold);
        ImGui::TextUnformatted("Installation options");
        ImGui::PopFont();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {4*s, 4*s});
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7*s);
        ImGui::Checkbox("Create a desktop shortcut", &form.createDesktopShortcut);
        ImGui::Checkbox("Add a Start menu shortcut", &form.createStartMenuShortcut);
        ImGui::Checkbox("Start FeatherWall with Windows", &form.runAtStartup);
        ImGui::Checkbox("Launch FeatherWall after setup", &form.launchAfterInstall);
        ImGui::PopStyleVar(2);
    }
    ImGui::PopTextWrapPos();
    ImGui::EndChild();

    ImGui::Separator();
    for (int i = 0; i < count; ++i) {
        if (i % columns) ImGui::SameLine();
        const Button& button = buttons[i];
        const bool destructive = button.command == Action::Uninstall;
        if (i == 0) {
            ImVec4 fill = destructive ? ImVec4(.76f, .13f, .13f, 1) : th.textPrimary;
            ImGui::PushStyleColor(ImGuiCol_Button, fill);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImLerp(fill, th.canvas, .12f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImLerp(fill, th.canvas, .2f));
            ImGui::PushStyleColor(ImGuiCol_Text, destructive ? ImVec4(1,1,1,1) : th.canvas);
        }
        if (ImGui::Button(button.label, {button.width, buttonH})) action = button.command;
        if (i == 0) ImGui::PopStyleColor(4);
    }
    ImGui::End();
    return action;
}

} // namespace luminawall
