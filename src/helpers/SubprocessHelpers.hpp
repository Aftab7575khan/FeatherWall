#pragma once

#include "../core/LayoutMath.hpp"

#ifdef _WIN32
#include "../core/WinUtils.hpp"
#include <d3d11.h>
#endif

#include <string>
#include <vector>

namespace luminawall {

struct MediaProbeInfo {
    int width = 0;
    int height = 0;
    double fps = 0.0;
    double durationSec = 0.0;
};

// Child-mode entry points (run inside short-lived subprocesses)
int ExecutePickerSubprocess(bool folderOnly);
int ExecuteThumbSubprocess(const std::string& inputPathUtf8, const std::string& outBmpPathUtf8);

// Parent-side helpers (spawn short-lived subprocesses to prevent Shell/Codec RAM bloat)
std::vector<std::string> PickMediaFilesOutOfProcess();
std::string PickFolderOutOfProcess();
bool GenerateThumbnailOutOfProcess(
    const std::string& inputPathUtf8,
    const std::string& outBmpPathUtf8,
    MediaProbeInfo& outProbe);

std::vector<std::string> ScanFolderForMedia(const std::string& folderUtf8);

#ifdef _WIN32
bool LoadBmpThumbnailToSrv(
    ID3D11Device* device,
    const std::string& bmpPathUtf8,
    ComPtr<ID3D11ShaderResourceView>& outSrv);
#endif

} // namespace luminawall
