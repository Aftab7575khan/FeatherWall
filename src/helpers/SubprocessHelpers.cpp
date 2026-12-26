#include "SubprocessHelpers.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <sstream>

#ifdef _WIN32
#include <mutex>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <shobjidl.h>
#include <wincodec.h>

namespace luminawall {

namespace {

constexpr int kThumbW = 320;
constexpr int kThumbH = 180;

#pragma pack(push, 1)
struct BmpFileHeader {
    uint16_t bfType = 0x4D42; // "BM"
    uint32_t bfSize = 0;
    uint16_t bfReserved1 = 0;
    uint16_t bfReserved2 = 0;
    uint32_t bfOffBits = 54;
};

struct BmpInfoHeader {
    uint32_t biSize = 40;
    int32_t biWidth = 0;
    int32_t biHeight = 0; // negative = top-down
    uint16_t biPlanes = 1;
    uint16_t biBitCount = 32;
    uint32_t biCompression = 0; // BI_RGB
    uint32_t biSizeImage = 0;
    int32_t biXPelsPerMeter = 0;
    int32_t biYPelsPerMeter = 0;
    uint32_t biClrUsed = 0;
    uint32_t biClrImportant = 0;
};
#pragma pack(pop)

bool WriteBgraBmpTopDown(const std::wstring& outPath, int w, int h, const uint8_t* bgra) {
    if (w <= 0 || h <= 0 || !bgra) return false;
    FILE* fp = _wfopen(outPath.c_str(), L"wb");
    if (!fp) return false;

    uint32_t pixelBytes = static_cast<uint32_t>(w) * static_cast<uint32_t>(h) * 4u;
    BmpFileHeader fh{};
    fh.bfSize = sizeof(BmpFileHeader) + sizeof(BmpInfoHeader) + pixelBytes;
    fh.bfOffBits = sizeof(BmpFileHeader) + sizeof(BmpInfoHeader);

    BmpInfoHeader ih{};
    ih.biWidth = w;
    ih.biHeight = -h;
    ih.biSizeImage = pixelBytes;

    bool ok = std::fwrite(&fh, sizeof(fh), 1, fp) == 1 &&
              std::fwrite(&ih, sizeof(ih), 1, fp) == 1 &&
              std::fwrite(bgra, 1, pixelBytes, fp) == pixelBytes;
    std::fclose(fp);
    return ok;
}

void ScaleCropCoverBgra(
    const uint8_t* src, int srcW, int srcH, int srcPitch,
    uint8_t* dst, int dstW, int dstH)
{
    // Center-crop cover resize with bilinear-style sampling for crisp thumbnails
    float srcAsp = static_cast<float>(srcW) / static_cast<float>(srcH);
    float dstAsp = static_cast<float>(dstW) / static_cast<float>(dstH);

    float cropW = static_cast<float>(srcW);
    float cropH = static_cast<float>(srcH);
    float cropX = 0.0f;
    float cropY = 0.0f;

    if (srcAsp > dstAsp) {
        cropW = cropH * dstAsp;
        cropX = (static_cast<float>(srcW) - cropW) * 0.5f;
    } else {
        cropH = cropW / dstAsp;
        cropY = (static_cast<float>(srcH) - cropH) * 0.5f;
    }

    for (int y = 0; y < dstH; ++y) {
        float sy = cropY + (static_cast<float>(y) + 0.5f) * (cropH / static_cast<float>(dstH));
        int iy = std::clamp(static_cast<int>(sy), 0, srcH - 1);
        const uint8_t* row = src + static_cast<size_t>(iy) * srcPitch;
        uint8_t* outRow = dst + static_cast<size_t>(y) * dstW * 4;
        for (int x = 0; x < dstW; ++x) {
            float sx = cropX + (static_cast<float>(x) + 0.5f) * (cropW / static_cast<float>(dstW));
            int ix = std::clamp(static_cast<int>(sx), 0, srcW - 1);
            outRow[x * 4 + 0] = row[ix * 4 + 0];
            outRow[x * 4 + 1] = row[ix * 4 + 1];
            outRow[x * 4 + 2] = row[ix * 4 + 2];
            outRow[x * 4 + 3] = 255;
        }
    }
}

bool SpawnSelfAndCapture(const std::wstring& args, std::string& outStdout, bool thumbnail = false) {
    outStdout.clear();

    wchar_t exePath[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0) return false;

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    // Pickers and the preview worker must not inherit one another's write handles.
    static std::mutex spawnMutex;
    std::unique_lock lock(spawnMutex);
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) return false;
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = writePipe;
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    si.hStdInput = nullptr;

    std::wstring cmdLine = std::wstring(L"\"") + exePath + L"\" " + args;
    PROCESS_INFORMATION pi{};
    BOOL created = CreateProcessW(
        exePath,
        cmdLine.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        nullptr,
        &si,
        &pi);

    CloseHandle(writePipe);
    lock.unlock();
    if (!created) {
        CloseHandle(readPipe);
        return false;
    }

    // Thumbnail helpers only print one short line. Bound their lifetime before
    // blocking on the pipe. Interactive pickers may stream many paths.
    if (thumbnail && WaitForSingleObject(pi.hProcess, 15000) != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        CloseHandle(readPipe);
        return false;
    }
    char buf[1024];
    DWORD bytesRead = 0;
    while (ReadFile(readPipe, buf, sizeof(buf), &bytesRead, nullptr) && bytesRead > 0) {
        outStdout.append(buf, bytesRead);
    }

    WaitForSingleObject(pi.hProcess, 15000);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(readPipe);
    return exitCode == 0;
}

std::wstring QuoteArg(const std::wstring& s) {
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : s) {
        if (c == L'\\') {
            ++slashes;
        } else if (c == L'"') {
            out.append(slashes * 2 + 1, L'\\');
            out.push_back(L'"');
            slashes = 0;
        } else {
            out.append(slashes, L'\\');
            out.push_back(c);
            slashes = 0;
        }
    }
    out.append(slashes * 2, L'\\');
    out += L"\"";
    return out;
}

} // namespace

int ExecutePickerSubprocess(bool folderOnly) {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(hr)) return 1;

    int exitCode = 1;
    {
        ComPtr<IFileOpenDialog> dlg;
        hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dlg.Put()));
        if (SUCCEEDED(hr) && dlg) {
            DWORD opts = 0;
            dlg->GetOptions(&opts);
            if (folderOnly) {
                dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
                dlg->SetTitle(L"Select Wallpaper Folder");
            } else {
                dlg->SetOptions(opts | FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM);
                dlg->SetTitle(L"Add Live Wallpapers (Video, GIF, or Image)");
                COMDLG_FILTERSPEC filters[] = {
                    {L"All Supported Media", L"*.mp4;*.mkv;*.webm;*.mov;*.avi;*.wmv;*.m4v;*.gif;*.png;*.jpg;*.jpeg;*.bmp"},
                    {L"Video Files", L"*.mp4;*.mkv;*.webm;*.mov;*.avi;*.wmv;*.m4v"},
                    {L"Images & Animated GIF", L"*.gif;*.png;*.jpg;*.jpeg;*.bmp;*.webp"},
                    {L"All Files", L"*.*"}
                };
                dlg->SetFileTypes(ARRAYSIZE(filters), filters);
                dlg->SetFileTypeIndex(1);
            }

            if (SUCCEEDED(dlg->Show(nullptr))) {
                ComPtr<IShellItemArray> items;
                if (SUCCEEDED(dlg->GetResults(items.Put())) && items) {
                    DWORD count = 0;
                    items->GetCount(&count);
                    for (DWORD i = 0; i < count; ++i) {
                        ComPtr<IShellItem> item;
                        if (SUCCEEDED(items->GetItemAt(i, item.Put())) && item) {
                            PWSTR path = nullptr;
                            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                                std::string utf8 = WideToUtf8(path);
                                std::fwrite(utf8.data(), 1, utf8.size(), stdout);
                                std::fwrite("\n", 1, 1, stdout);
                                CoTaskMemFree(path);
                                exitCode = 0;
                            }
                        }
                    }
                }
            }
        }
    }

    CoUninitialize();
    return exitCode;
}

int ExecuteThumbSubprocess(const std::string& inputPathUtf8, const std::string& outBmpPathUtf8) {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) return 1;

    std::wstring wIn = Utf8ToWide(inputPathUtf8);
    std::wstring wOut = Utf8ToWide(outBmpPathUtf8);
    MediaKind kind = DetectMediaKindFromExtension(inputPathUtf8);

    int width = 0;
    int height = 0;
    double fps = 0.0;
    double duration = 0.0;
    bool wroteThumb = false;
    std::vector<uint8_t> dst(static_cast<size_t>(kThumbW) * kThumbH * 4, 0);

    if (kind == MediaKind::Image || kind == MediaKind::AnimatedGif) {
        ComPtr<IWICImagingFactory> factory;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.Put())))) {
            ComPtr<IWICBitmapDecoder> decoder;
            if (SUCCEEDED(factory->CreateDecoderFromFilename(
                    wIn.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.Put()))) {
                ComPtr<IWICBitmapFrameDecode> frame;
                if (SUCCEEDED(decoder->GetFrame(0, frame.Put()))) {
                    UINT fw = 0, fh = 0;
                    frame->GetSize(&fw, &fh);
                    width = static_cast<int>(fw);
                    height = static_cast<int>(fh);
                    ComPtr<IWICFormatConverter> conv;
                    if (SUCCEEDED(factory->CreateFormatConverter(conv.Put())) &&
                        SUCCEEDED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                        std::vector<uint8_t> src(static_cast<size_t>(fw) * fh * 4);
                        if (SUCCEEDED(conv->CopyPixels(nullptr, fw * 4, static_cast<UINT>(src.size()), src.data()))) {
                            ScaleCropCoverBgra(src.data(), width, height, width * 4, dst.data(), kThumbW, kThumbH);
                            wroteThumb = WriteBgraBmpTopDown(wOut, kThumbW, kThumbH, dst.data());
                        }
                    }
                }
            }
        }
    } else {
        if (SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
            ComPtr<IMFAttributes> attrs;
            if (SUCCEEDED(MFCreateAttributes(attrs.Put(), 2))) {
                attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
                ComPtr<IMFSourceReader> reader;
                if (SUCCEEDED(MFCreateSourceReaderFromURL(wIn.c_str(), attrs.Get(), reader.Put())) && reader) {
                    ComPtr<IMFMediaType> native;
                    if (SUCCEEDED(reader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, native.Put()))) {
                        UINT32 w = 0, h = 0, num = 0, den = 1;
                        if (SUCCEEDED(MFGetAttributeSize(native.Get(), MF_MT_FRAME_SIZE, &w, &h))) {
                            width = static_cast<int>(w);
                            height = static_cast<int>(h);
                        }
                        if (SUCCEEDED(MFGetAttributeRatio(native.Get(), MF_MT_FRAME_RATE, &num, &den)) && den > 0) {
                            fps = static_cast<double>(num) / static_cast<double>(den);
                        }
                    }

                    PROPVARIANT durVar;
                    PropVariantInit(&durVar);
                    if (SUCCEEDED(reader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &durVar))) {
                        if (durVar.vt == VT_UI8) duration = static_cast<double>(durVar.uhVal.QuadPart) / 10000000.0;
                        else if (durVar.vt == VT_I8) duration = static_cast<double>(durVar.hVal.QuadPart) / 10000000.0;
                        PropVariantClear(&durVar);
                    }

                    ComPtr<IMFMediaType> rgbType;
                    if (SUCCEEDED(MFCreateMediaType(rgbType.Put()))) {
                        rgbType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
                        rgbType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
                        if (SUCCEEDED(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, rgbType.Get()))) {
                            if (duration > 1.2) {
                                PROPVARIANT seekVar;
                                PropVariantInit(&seekVar);
                                seekVar.vt = VT_I8;
                                seekVar.hVal.QuadPart = static_cast<LONGLONG>(std::min(1.5, duration * 0.15) * 10000000.0);
                                reader->SetCurrentPosition(GUID_NULL, seekVar);
                                PropVariantClear(&seekVar);
                            }

                            for (int tries = 0; tries < 6; ++tries) {
                                DWORD flags = 0;
                                LONGLONG ts = 0;
                                ComPtr<IMFSample> sample;
                                if (FAILED(reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &ts, sample.Put()))) break;
                                if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
                                if (sample && width > 0 && height > 0) {
                                    ComPtr<IMFMediaBuffer> buf;
                                    if (SUCCEEDED(sample->ConvertToContiguousBuffer(buf.Put())) && buf) {
                                        ComPtr<IMF2DBuffer> buf2d;
                                        if (SUCCEEDED(buf->QueryInterface(IID_PPV_ARGS(buf2d.Put()))) && buf2d) {
                                            BYTE* scan0 = nullptr;
                                            LONG pitch = 0;
                                            if (SUCCEEDED(buf2d->Lock2D(&scan0, &pitch)) && scan0) {
                                                if (pitch < 0) {
                                                    // Bottom-up RGB32: copy flipped into temporary buffer
                                                    LONG absPitch = -pitch;
                                                    std::vector<uint8_t> flipped(static_cast<size_t>(width) * height * 4);
                                                    for (int y = 0; y < height; ++y) {
                                                        std::memcpy(
                                                            flipped.data() + static_cast<size_t>(y) * width * 4,
                                                            scan0 + static_cast<size_t>(y) * pitch,
                                                            static_cast<size_t>(std::min<LONG>(absPitch, width * 4)));
                                                    }
                                                    ScaleCropCoverBgra(flipped.data(), width, height, width * 4, dst.data(), kThumbW, kThumbH);
                                                } else {
                                                    ScaleCropCoverBgra(scan0, width, height, pitch, dst.data(), kThumbW, kThumbH);
                                                }
                                                wroteThumb = WriteBgraBmpTopDown(wOut, kThumbW, kThumbH, dst.data());
                                                buf2d->Unlock2D();
                                                break;
                                            }
                                        }
                                        BYTE* ptr = nullptr;
                                        DWORD len = 0;
                                        if (SUCCEEDED(buf->Lock(&ptr, nullptr, &len)) && ptr &&
                                            len >= static_cast<DWORD>(width * height * 4)) {
                                            ScaleCropCoverBgra(ptr, width, height, width * 4, dst.data(), kThumbW, kThumbH);
                                            wroteThumb = WriteBgraBmpTopDown(wOut, kThumbW, kThumbH, dst.data());
                                            buf->Unlock();
                                            break;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            MFShutdown();
        }
    }

    std::printf("%d %d %.3f %.3f %d\n", width, height, fps, duration, wroteThumb ? 1 : 0);
    CoUninitialize();
    return (width > 0 && height > 0) ? 0 : 1;
}

std::vector<std::string> PickMediaFilesOutOfProcess() {
    std::string out;
    SpawnSelfAndCapture(L"--pick-file", out);

    std::vector<std::string> paths;
    std::istringstream iss(out);
    std::string line;
    while (std::getline(iss, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (!line.empty()) paths.push_back(line);
    }
    return paths;
}

std::string PickFolderOutOfProcess() {
    std::string out;
    SpawnSelfAndCapture(L"--pick-folder", out);
    while (!out.empty() && (out.back() == '\r' || out.back() == '\n')) out.pop_back();
    return out;
}

bool GenerateThumbnailOutOfProcess(
    const std::string& inputPathUtf8,
    const std::string& outBmpPathUtf8,
    MediaProbeInfo& outProbe)
{
    std::wstring args = L"--make-thumb " + QuoteArg(Utf8ToWide(inputPathUtf8)) + L" " + QuoteArg(Utf8ToWide(outBmpPathUtf8));
    std::string out;
    if (!SpawnSelfAndCapture(args, out, true)) {
        return false;
    }
    int okThumb = 0;
    if (std::sscanf(out.c_str(), "%d %d %lf %lf %d",
                    &outProbe.width, &outProbe.height, &outProbe.fps, &outProbe.durationSec, &okThumb) == 5 && okThumb) {
        return true;
    }
    return false;
}

bool LoadBmpThumbnailToSrv(
    ID3D11Device* device,
    const std::string& bmpPathUtf8,
    ComPtr<ID3D11ShaderResourceView>& outSrv)
{
    outSrv.Reset();
    if (!device || bmpPathUtf8.empty()) return false;

    std::wstring wpath = Utf8ToWide(bmpPathUtf8);
    FILE* fp = _wfopen(wpath.c_str(), L"rb");
    if (!fp) return false;

    BmpFileHeader fh{};
    BmpInfoHeader ih{};
    if (std::fread(&fh, sizeof(fh), 1, fp) != 1 ||
        std::fread(&ih, sizeof(ih), 1, fp) != 1 ||
        fh.bfType != 0x4D42 ||
        ih.biBitCount != 32 ||
        ih.biWidth <= 0 || ih.biWidth > 1024 ||
        ih.biHeight == 0 || std::abs(ih.biHeight) > 1024) {
        std::fclose(fp);
        return false;
    }

    int w = ih.biWidth;
    int h = std::abs(ih.biHeight);
    bool topDown = (ih.biHeight < 0);
    size_t rowBytes = static_cast<size_t>(w) * 4;
    std::vector<uint8_t> pixels(rowBytes * h);

    std::fseek(fp, static_cast<long>(fh.bfOffBits), SEEK_SET);
    if (topDown) {
        if (std::fread(pixels.data(), 1, pixels.size(), fp) != pixels.size()) {
            std::fclose(fp);
            return false;
        }
    } else {
        for (int y = h - 1; y >= 0; --y) {
            if (std::fread(pixels.data() + static_cast<size_t>(y) * rowBytes, 1, rowBytes, fp) != rowBytes) {
                std::fclose(fp);
                return false;
            }
        }
    }
    std::fclose(fp);

    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = pixels.data();
    init.SysMemPitch = static_cast<UINT>(rowBytes);

    ComPtr<ID3D11Texture2D> tex;
    if (FAILED(device->CreateTexture2D(&td, &init, tex.Put())) || !tex) {
        return false;
    }

    D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
    srvd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvd.Texture2D.MipLevels = 1;

    return SUCCEEDED(device->CreateShaderResourceView(tex.Get(), &srvd, outSrv.Put()));
}

std::vector<std::string> ScanFolderForMedia(const std::string& folderUtf8) {
    std::vector<std::string> results;
    std::error_code ec;
    std::filesystem::path dir(Utf8ToWide(folderUtf8));
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
        return results;
    }
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::string utf8 = WideToUtf8(entry.path().wstring());
        if (DetectMediaKindFromExtension(utf8) != MediaKind::Unknown) {
            results.push_back(std::move(utf8));
        }
    }
    std::sort(results.begin(), results.end());
    return results;
}

} // namespace luminawall

#else

namespace luminawall {
int ExecutePickerSubprocess(bool) { return 0; }
int ExecuteThumbSubprocess(const std::string&, const std::string&) { return 0; }
std::vector<std::string> PickMediaFilesOutOfProcess() { return {}; }
std::string PickFolderOutOfProcess() { return {}; }
bool GenerateThumbnailOutOfProcess(const std::string&, const std::string&, MediaProbeInfo&) { return false; }
std::vector<std::string> ScanFolderForMedia(const std::string& folderUtf8) {
    std::vector<std::string> results;
    std::error_code ec;
    std::filesystem::path dir(folderUtf8);
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) return results;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::string p = entry.path().string();
        if (DetectMediaKindFromExtension(p) != MediaKind::Unknown) results.push_back(std::move(p));
    }
    std::sort(results.begin(), results.end());
    return results;
}
} // namespace luminawall

#endif
