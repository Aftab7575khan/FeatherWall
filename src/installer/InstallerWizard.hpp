#pragma once

namespace luminawall {

enum class WizardOutcome {
    ExitProcess = 0,
    RunPortable = 1
};

WizardOutcome RunInstallSetupWizard(bool defaultDarkMode);
int RunUninstallWizard(bool defaultDarkMode);

} // namespace luminawall
