#include "installer/WizardView.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace luminawall;

// Render the same ImGui form without a desktop, file picker or installer actions.
static void Check(bool ok, const char* reason) {
    if (!ok) {
        std::fprintf(stderr, "Setup layout failed: %s\n", reason);
        std::exit(1);
    }
}

static void TestSize(int width, int height, float dpi, bool dark) {
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {float(width), float(height)};
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    const float scale = WizardScale(dpi, io.DisplaySize.x, io.DisplaySize.y);
    auto font = [&](float size) {
        ImFontConfig config;
        config.SizePixels = std::round(size * scale);
        return io.Fonts->AddFontDefault(&config);
    };
    FontSet fonts{font(18), font(18), font(29), font(16)};
    io.Fonts->Build();
    ApplyModernTheme(dark, .22f, .58f, .98f, scale);
    const auto th = GetThemeColors(dark, .22f, .58f, .98f);
    WizardForm form;
    form.darkMode = dark;
    auto tick = [&]() {
        ImGui::NewFrame();
        auto result = DrawWizard(form, fonts, th, scale);
        ImGui::Render();
        return result;
    };
    for (int page = 0; page < 6; ++page) {
        form.alreadyInstalled = page != 0;
        form.isUninstall = page == 2 || page == 4;
        form.installedOk = page == 3 || page == 4;
        form.resetScroll = true;
        form.statusMessage = "Finished";
        form.errorMessage = page == 5 ? std::string(240, 'x') : "";
        std::memset(form.installDirUtf8, 'a', 230);
        for (int i = 0; i < 4; ++i) tick();

        auto* root = ImGui::FindWindowByName("##SetupRoot");
        Check(root && root->DC.ChildWindows.Size == 1, "missing form");
        auto* body = root->DC.ChildWindows[0];
        Check(root->ScrollMax.x == 0 && root->ScrollMax.y == 0, "footer overflow");
        Check(body->ScrollMax.x == 0, "horizontal form overflow");
        Check(body->Pos.y + body->Size.y < root->DC.CursorPosPrevLine.y, "footer overlaps form");
        if (page != 1) continue;
        if (width == 660 && height == 480)
            Check(body->ScrollMax.y == 0, "options clipped at original window size");

        // Scroll to the final checkbox on a short screen, then toggle it.
        io.AddMousePosEvent(body->Pos.x + 8, body->Pos.y + 8);
        tick();
        io.AddMouseWheelEvent(0, -20);
        tick();
        tick();
        Check(body->Scroll.y == body->ScrollMax.y, "last option unreachable");
        io.AddMousePosEvent(body->Pos.x + 10 * scale, body->DC.CursorMaxPos.y - 12 * scale);
        tick();
        io.AddMouseButtonEvent(0, true);
        Check(tick() == WizardAction::None, "option pressed footer");
        io.AddMouseButtonEvent(0, false);
        Check(tick() == WizardAction::None && !form.launchAfterInstall, "last option not clickable");
        io.AddMousePosEvent(root->DC.CursorPosPrevLine.x - 15 * scale, root->DC.CursorPosPrevLine.y + 15 * scale);
        tick();
        io.AddMouseButtonEvent(0, true);
        tick();
        io.AddMouseButtonEvent(0, false);
        Check(tick() == WizardAction::Close, "Cancel not clickable");
    }
    ImGui::DestroyContext();
}

int main() {
    for (bool dark : {false, true}) {
        TestSize(660, 480, 1, dark);
        TestSize(825, 600, 1.25f, dark);
        TestSize(990, 720, 1.5f, dark);
        TestSize(1320, 960, 2, dark);
        TestSize(800, 500, 2, dark);
        TestSize(520, 310, 1, dark);
    }
    std::puts("ALL_WIZARD_TESTS_PASSED");
}
