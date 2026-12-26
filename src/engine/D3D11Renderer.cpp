#include "D3D11Renderer.hpp"
#include "ShaderSources.hpp"

#ifdef _WIN32
#include <d3d10.h>
#include <d3dcompiler.h>
#include <cmath>
#include <cstring>

#ifndef DXGI_PRESENT_DO_NOT_WAIT
#define DXGI_PRESENT_DO_NOT_WAIT 0x00000008UL
#endif

#ifndef _MSC_VER
// Provides D3DCompile for Dear ImGui's DX11 backend and D3D11Renderer without keeping d3dcompiler_47.dll resident in RAM.
// Copies the compiled bytecode into a self-owned ID3DBlob before FreeLibrary() so vtables never point to an unloaded DLL.
namespace {

class OwnedD3DBlob final : public ID3DBlob {
public:
    OwnedD3DBlob(const void* data, SIZE_T size) {
        if (data && size > 0) {
            bytes_.resize(size);
            std::memcpy(bytes_.data(), data, size);
        }
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ID3D10Blob)) {
            *ppv = static_cast<ID3DBlob*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&refCount_));
    }

    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&refCount_);
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }

    LPVOID STDMETHODCALLTYPE GetBufferPointer() override {
        return bytes_.empty() ? nullptr : bytes_.data();
    }

    SIZE_T STDMETHODCALLTYPE GetBufferSize() override {
        return bytes_.size();
    }

private:
    ~OwnedD3DBlob() = default;
    volatile LONG refCount_ = 1;
    std::vector<uint8_t> bytes_;
};

} // namespace

extern "C" HRESULT WINAPI D3DCompile(
    LPCVOID pSrcData,
    SIZE_T SrcDataSize,
    LPCSTR pSourceName,
    const D3D_SHADER_MACRO* pDefines,
    ID3DInclude* pInclude,
    LPCSTR pEntrypoint,
    LPCSTR pTarget,
    UINT Flags1,
    UINT Flags2,
    ID3DBlob** ppCode,
    ID3DBlob** ppErrorMsgs)
{
    if (ppCode) *ppCode = nullptr;
    if (ppErrorMsgs) *ppErrorMsgs = nullptr;

    using PFN_D3DCompile = HRESULT(WINAPI*)(
        LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*,
        LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);

    HMODULE dll = LoadLibraryW(L"d3dcompiler_47.dll");
    if (!dll) dll = LoadLibraryW(L"d3dcompiler_46.dll");
    if (!dll) dll = LoadLibraryW(L"d3dcompiler_43.dll");
    if (!dll) return E_FAIL;

    auto fn = reinterpret_cast<PFN_D3DCompile>(reinterpret_cast<void*>(GetProcAddress(dll, "D3DCompile")));
    if (!fn) {
        FreeLibrary(dll);
        return E_FAIL;
    }

    ID3DBlob* rawCode = nullptr;
    ID3DBlob* rawErr = nullptr;
    HRESULT hr = fn(
        pSrcData, SrcDataSize, pSourceName, pDefines, pInclude, pEntrypoint, pTarget, Flags1, Flags2,
        ppCode ? &rawCode : nullptr,
        ppErrorMsgs ? &rawErr : nullptr);

    if (rawCode) {
        if (ppCode) {
            *ppCode = new OwnedD3DBlob(rawCode->GetBufferPointer(), rawCode->GetBufferSize());
        }
        rawCode->Release();
        rawCode = nullptr;
    }
    if (rawErr) {
        if (ppErrorMsgs) {
            *ppErrorMsgs = new OwnedD3DBlob(rawErr->GetBufferPointer(), rawErr->GetBufferSize());
        }
        rawErr->Release();
        rawErr = nullptr;
    }

    // All d3dcompiler COM blobs have been copied & released; safe to unload DLL cleanly.
    FreeLibrary(dll);
    return hr;
}
#endif

namespace luminawall {

namespace {

constexpr float kPi = 3.14159265358979323846f;

} // namespace

D3D11Renderer::~D3D11Renderer() {
    Shutdown();
}

bool D3D11Renderer::Initialize() {
    if (!lockInit_) {
        InitializeCriticalSection(&ctxLock_);
        lockInit_ = true;
    }

    D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0
    };
    D3D_FEATURE_LEVEL createdLevel = D3D_FEATURE_LEVEL_11_0;

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
    HRESULT hr = D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        flags,
        levels,
        ARRAYSIZE(levels),
        D3D11_SDK_VERSION,
        device_.Put(),
        &createdLevel,
        context_.Put());

    if (SUCCEEDED(hr)) {
        hasVideoSupport_ = true;
    } else {
        hasVideoSupport_ = false;
        hr = D3D11CreateDevice(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            levels,
            ARRAYSIZE(levels),
            D3D11_SDK_VERSION,
            device_.Put(),
            &createdLevel,
            context_.Put());
        if (FAILED(hr)) {
            hr = D3D11CreateDevice(
                nullptr,
                D3D_DRIVER_TYPE_WARP,
                nullptr,
                D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                levels,
                ARRAYSIZE(levels),
                D3D11_SDK_VERSION,
                device_.Put(),
                &createdLevel,
                context_.Put());
        }
    }
    if (FAILED(hr) || !device_ || !context_) {
        return false;
    }

    ComPtr<ID3D10Multithread> mt;
    if (SUCCEEDED(device_->QueryInterface(IID_PPV_ARGS(mt.Put())))) {
        mt->SetMultithreadProtected(TRUE);
    }

    ComPtr<IDXGIDevice> dxgiDevice;
    if (FAILED(device_->QueryInterface(IID_PPV_ARGS(dxgiDevice.Put())))) {
        return false;
    }

    ComPtr<IDXGIAdapter> adapter;
    if (SUCCEEDED(dxgiDevice->GetAdapter(adapter.Put()))) {
        DXGI_ADAPTER_DESC desc{};
        if (SUCCEEDED(adapter->GetDesc(&desc))) {
            adapterName_ = WideToUtf8(desc.Description);
            dedicatedVramMb_ = static_cast<double>(desc.DedicatedVideoMemory) / (1024.0 * 1024.0);
        }
        ComPtr<IDXGIFactory2> fac;
        if (SUCCEEDED(adapter->GetParent(IID_PPV_ARGS(fac.Put())))) {
            dxgiFactory_ = fac;
        }
    }
    if (!dxgiFactory_) return false;

    hr = DCompositionCreateDevice(dxgiDevice.Get(), IID_PPV_ARGS(dcompDevice_.Put()));
    useDComp_ = SUCCEEDED(hr) && dcompDevice_;

    if (!CompileShaders()) {
        return false;
    }

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(device_->CreateSamplerState(&sd, sampler_.Put()))) {
        return false;
    }

    D3D11_BUFFER_DESC cbd{};
    cbd.ByteWidth = sizeof(ShaderParamsCB);
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device_->CreateBuffer(&cbd, nullptr, cbuffer_.Put()))) {
        return false;
    }

    return true;
}

bool D3D11Renderer::CompileShaders() {
    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    ComPtr<ID3DBlob> errBlob;

    UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    HRESULT hrVs = D3DCompile(
        kWallpaperVertexShaderHLSL,
        std::strlen(kWallpaperVertexShaderHLSL),
        "WallpaperVS",
        nullptr,
        nullptr,
        "main",
        "vs_4_0",
        flags,
        0,
        vsBlob.Put(),
        errBlob.Put());

    HRESULT hrPs = D3DCompile(
        kWallpaperPixelShaderHLSL,
        std::strlen(kWallpaperPixelShaderHLSL),
        "WallpaperPS",
        nullptr,
        nullptr,
        "main",
        "ps_4_0",
        flags,
        0,
        psBlob.Put(),
        errBlob.Put());

    bool ok = false;
    if (SUCCEEDED(hrVs) && SUCCEEDED(hrPs) && vsBlob && psBlob) {
        ok = SUCCEEDED(device_->CreateVertexShader(
                 vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, vs_.Put())) &&
             SUCCEEDED(device_->CreatePixelShader(
                 psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, ps_.Put()));
    }
    return ok;
}

void D3D11Renderer::TrimGpuCaches() {
    if (!device_) return;
    LockContext();
    ComPtr<IDXGIDevice3> dxgi3;
    if (SUCCEEDED(device_->QueryInterface(IID_PPV_ARGS(dxgi3.Put()))) && dxgi3) {
        dxgi3->Trim();
    }
    UnlockContext();
}

bool D3D11Renderer::CreateOrResizeSwapTarget(SwapTarget& target, HWND hwnd, int width, int height) {
    if (!hwnd || width <= 0 || height <= 0) return false;

    if (target.swapChain && target.hwnd == hwnd) {
        if (target.width == width && target.height == height) {
            return true;
        }
        target.rtv.Reset();
        HRESULT hr = target.swapChain->ResizeBuffers(
            2,
            static_cast<UINT>(width),
            static_cast<UINT>(height),
            DXGI_FORMAT_B8G8R8A8_UNORM,
            0);
        if (SUCCEEDED(hr)) {
            target.width = width;
            target.height = height;
            ComPtr<ID3D11Texture2D> backBuf;
            if (SUCCEEDED(target.swapChain->GetBuffer(0, IID_PPV_ARGS(backBuf.Put())))) {
                hr = device_->CreateRenderTargetView(backBuf.Get(), nullptr, target.rtv.Put());
                if (SUCCEEDED(hr)) return true;
            }
        }
        target.swapChain.Reset();
        target.dcompVisual.Reset();
        target.dcompTarget.Reset();
    }

    target.hwnd = hwnd;
    target.width = width;
    target.height = height;
    target.rtv.Reset();
    target.swapChain.Reset();
    target.dcompVisual.Reset();
    target.dcompTarget.Reset();

    DXGI_SWAP_CHAIN_DESC1 scd{};
    scd.Width = static_cast<UINT>(width);
    scd.Height = static_cast<UINT>(height);
    scd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scd.SampleDesc.Count = 1;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.BufferCount = 2;
    scd.Scaling = DXGI_SCALING_STRETCH;
    scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    scd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

    if (useDComp_ && dcompDevice_) {
        HRESULT hr = dxgiFactory_->CreateSwapChainForComposition(
            device_.Get(), &scd, nullptr, target.swapChain.Put());
        if (SUCCEEDED(hr) && target.swapChain) {
            if (SUCCEEDED(dcompDevice_->CreateTargetForHwnd(hwnd, TRUE, target.dcompTarget.Put())) &&
                SUCCEEDED(dcompDevice_->CreateVisual(target.dcompVisual.Put()))) {
                target.dcompVisual->SetContent(target.swapChain.Get());
                target.dcompTarget->SetRoot(target.dcompVisual.Get());
                dcompDevice_->Commit();
            } else {
                target.swapChain.Reset();
            }
        }
    }

    if (!target.swapChain) {
        scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        HRESULT hr = dxgiFactory_->CreateSwapChainForHwnd(
            device_.Get(), hwnd, &scd, nullptr, nullptr, target.swapChain.Put());
        if (FAILED(hr)) {
            scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
            hr = dxgiFactory_->CreateSwapChainForHwnd(
                device_.Get(), hwnd, &scd, nullptr, nullptr, target.swapChain.Put());
            if (FAILED(hr)) return false;
        }
        dxgiFactory_->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    }

    ComPtr<ID3D11Texture2D> backBuf;
    if (FAILED(target.swapChain->GetBuffer(0, IID_PPV_ARGS(backBuf.Put())))) {
        return false;
    }
    if (FAILED(device_->CreateRenderTargetView(backBuf.Get(), nullptr, target.rtv.Put()))) {
        return false;
    }
    return true;
}

bool D3D11Renderer::SyncSwapChains(const std::vector<RenderTargetConfig>& targets) {
    LockContext();
    while (swapTargets_.size() > targets.size()) {
        swapTargets_.pop_back();
    }
    swapTargets_.resize(targets.size());

    bool allOk = true;
    for (size_t i = 0; i < targets.size(); ++i) {
        int rw = targets[i].renderWidth > 0 ? targets[i].renderWidth : targets[i].screenRect.Width();
        int rh = targets[i].renderHeight > 0 ? targets[i].renderHeight : targets[i].screenRect.Height();
        if (!CreateOrResizeSwapTarget(swapTargets_[i], targets[i].hwnd, rw, rh)) {
            allOk = false;
        }
    }
    if (useDComp_ && dcompDevice_) {
        dcompDevice_->Commit();
    }
    UnlockContext();
    return allOk;
}

bool D3D11Renderer::EnsureSlotTexture(int slot, const FrameDescriptor& desc) {
    if (slot < 0 || slot >= 16 || desc.texWidth <= 0 || desc.texHeight <= 0) return false;
    if (static_cast<size_t>(slot) >= slots_.size()) {
        slots_.resize(static_cast<size_t>(slot) + 1);
    }

    FrameSlot& fs = slots_[static_cast<size_t>(slot)];
    int allocW = desc.isBgra ? desc.texWidth : ((desc.texWidth + 1) & ~1);
    int allocH = desc.isBgra ? desc.texHeight : ((desc.texHeight + 1) & ~1);

    if (fs.texture &&
        fs.desc.texWidth == allocW &&
        fs.desc.texHeight == allocH &&
        fs.desc.isBgra == desc.isBgra) {
        fs.desc.visibleWidth = desc.visibleWidth;
        fs.desc.visibleHeight = desc.visibleHeight;
        fs.desc.isBt709 = desc.isBt709;
        fs.desc.isLimitedRange = desc.isLimitedRange;
        return true;
    }

    fs.srvPrimary.Reset();
    fs.srvSecondary.Reset();
    fs.texture.Reset();

    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(allocW);
    td.Height = static_cast<UINT>(allocH);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = desc.isBgra ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_NV12;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    if (FAILED(device_->CreateTexture2D(&td, nullptr, fs.texture.Put()))) {
        return false;
    }

    if (desc.isBgra) {
        D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
        srvd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvd.Texture2D.MipLevels = 1;
        if (FAILED(device_->CreateShaderResourceView(fs.texture.Get(), &srvd, fs.srvPrimary.Put()))) {
            fs.texture.Reset();
            return false;
        }
    } else {
        D3D11_SHADER_RESOURCE_VIEW_DESC yDesc{};
        yDesc.Format = DXGI_FORMAT_R8_UNORM;
        yDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        yDesc.Texture2D.MipLevels = 1;
        if (FAILED(device_->CreateShaderResourceView(fs.texture.Get(), &yDesc, fs.srvPrimary.Put()))) {
            fs.texture.Reset();
            return false;
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC uvDesc{};
        uvDesc.Format = DXGI_FORMAT_R8G8_UNORM;
        uvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        uvDesc.Texture2D.MipLevels = 1;
        if (FAILED(device_->CreateShaderResourceView(fs.texture.Get(), &uvDesc, fs.srvSecondary.Put()))) {
            fs.srvPrimary.Reset();
            fs.texture.Reset();
            return false;
        }
    }

    fs.desc = desc;
    fs.desc.texWidth = allocW;
    fs.desc.texHeight = allocH;
    return true;
}

bool D3D11Renderer::UploadGpuTexture(
    int slot,
    ID3D11Texture2D* srcTex,
    UINT subresourceIdx,
    const FrameDescriptor& desc)
{
    if (!srcTex || !device_ || !context_) return false;

    D3D11_TEXTURE2D_DESC srcDesc{};
    srcTex->GetDesc(&srcDesc);

    FrameDescriptor normalized = desc;
    normalized.isBgra = (srcDesc.Format == DXGI_FORMAT_B8G8R8A8_UNORM ||
                         srcDesc.Format == DXGI_FORMAT_B8G8R8X8_UNORM);
    normalized.texWidth = static_cast<int>(srcDesc.Width);
    normalized.texHeight = static_cast<int>(srcDesc.Height);
    if (normalized.visibleWidth <= 0) normalized.visibleWidth = normalized.texWidth;
    if (normalized.visibleHeight <= 0) normalized.visibleHeight = normalized.texHeight;

    LockContext();
    if (!EnsureSlotTexture(slot, normalized)) {
        UnlockContext();
        return false;
    }

    FrameSlot& fs = slots_[static_cast<size_t>(slot)];
    UINT copyW = static_cast<UINT>(std::min(normalized.texWidth, fs.desc.texWidth));
    UINT copyH = static_cast<UINT>(std::min(normalized.texHeight, fs.desc.texHeight));
    if (!fs.desc.isBgra) {
        copyW &= ~1u;
        copyH &= ~1u;
    }

    D3D11_BOX box{0, 0, 0, copyW, copyH, 1};
    context_->CopySubresourceRegion(
        fs.texture.Get(),
        0,
        0, 0, 0,
        srcTex,
        subresourceIdx,
        &box);
    UnlockContext();
    return true;
}

bool D3D11Renderer::UploadCpuPixels(
    int slot,
    const void* data,
    int rowPitch,
    int uvRowPitch,
    const FrameDescriptor& desc)
{
    if (!data || rowPitch <= 0 || !device_ || !context_) return false;
    (void)uvRowPitch;

    LockContext();
    if (!EnsureSlotTexture(slot, desc)) {
        UnlockContext();
        return false;
    }
    FrameSlot& fs = slots_[static_cast<size_t>(slot)];
    context_->UpdateSubresource(fs.texture.Get(), 0, nullptr, data, static_cast<UINT>(rowPitch), 0);
    UnlockContext();
    return true;
}

void D3D11Renderer::ReleaseSourceSlot(int slot) {
    LockContext();
    if (slot >= 0 && static_cast<size_t>(slot) < slots_.size()) {
        slots_[static_cast<size_t>(slot)] = FrameSlot{};
    }
    UnlockContext();
}

void D3D11Renderer::RenderTargets(const std::vector<RenderTargetConfig>& targets) {
    if (!device_ || !context_ || !vs_ || !ps_) return;

    LockContext();
    bool anyPresented = false;

    for (size_t i = 0; i < targets.size() && i < swapTargets_.size(); ++i) {
        const auto& cfg = targets[i];
        SwapTarget& st = swapTargets_[i];
        if (!st.swapChain || !st.rtv) continue;
        if (cfg.sourceSlot < 0 || static_cast<size_t>(cfg.sourceSlot) >= slots_.size()) continue;

        const FrameSlot& fs = slots_[static_cast<size_t>(cfg.sourceSlot)];
        if (!fs.texture || !fs.srvPrimary) continue;

        int srcW = fs.desc.visibleWidth > 0 ? fs.desc.visibleWidth : fs.desc.texWidth;
        int srcH = fs.desc.visibleHeight > 0 ? fs.desc.visibleHeight : fs.desc.texHeight;
        // Use physical monitor aspect ratio for undistorted layout even when swapchain is resolution-scaled
        UvViewportTransform uv = ComputeUvTransform(
            srcW,
            srcH,
            cfg.screenRect.Width() > 0 ? cfg.screenRect.Width() : st.width,
            cfg.screenRect.Height() > 0 ? cfg.screenRect.Height() : st.height,
            cfg.fitMode,
            &cfg.screenRect,
            &cfg.virtualDesktop);

        ColorAdjustments adj = cfg.adjustments;
        adj.Clamp();

        ShaderParamsCB cb{};
        cb.uvXform[0] = uv.uvOffsetX;
        cb.uvXform[1] = uv.uvOffsetY;
        cb.uvXform[2] = uv.uvScaleX;
        cb.uvXform[3] = uv.uvScaleY;

        cb.spanXform[0] = uv.spanOriginX;
        cb.spanXform[1] = uv.spanOriginY;
        cb.spanXform[2] = uv.spanSizeX;
        cb.spanXform[3] = uv.spanSizeY;

        cb.srcCrop[0] = static_cast<float>(srcW) / static_cast<float>(std::max(1, fs.desc.texWidth));
        cb.srcCrop[1] = static_cast<float>(srcH) / static_cast<float>(std::max(1, fs.desc.texHeight));
        cb.srcCrop[2] = 1.0f / static_cast<float>(std::max(1, fs.desc.texWidth));
        cb.srcCrop[3] = 1.0f / static_cast<float>(std::max(1, fs.desc.texHeight));

        cb.colorBasic[0] = adj.brightness;
        cb.colorBasic[1] = adj.contrast;
        cb.colorBasic[2] = adj.saturation;
        cb.colorBasic[3] = adj.gamma;

        cb.colorExtra[0] = adj.hueShiftDeg * (kPi / 180.0f);
        cb.colorExtra[1] = adj.vignette;
        cb.colorExtra[2] = adj.blur;
        cb.colorExtra[3] = adj.tintStrength;

        int flags = 0;
        if (fs.desc.isBgra) flags |= 1;
        if (fs.desc.isBt709) flags |= 2;
        if (fs.desc.isLimitedRange) flags |= 4;
        if (adj.flipH) flags |= 8;
        if (adj.flipV) flags |= 16;

        cb.tintAndFlags[0] = adj.tintR;
        cb.tintAndFlags[1] = adj.tintG;
        cb.tintAndFlags[2] = adj.tintB;
        cb.tintAndFlags[3] = static_cast<float>(flags);

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(context_->Map(cbuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            std::memcpy(mapped.pData, &cb, sizeof(cb));
            context_->Unmap(cbuffer_.Get(), 0);
        }

        ID3D11RenderTargetView* rtvs[] = {st.rtv.Get()};
        context_->OMSetRenderTargets(1, rtvs, nullptr);

        D3D11_VIEWPORT vp{};
        vp.Width = static_cast<float>(st.width);
        vp.Height = static_cast<float>(st.height);
        vp.MaxDepth = 1.0f;
        context_->RSSetViewports(1, &vp);

        context_->IASetInputLayout(nullptr);
        context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context_->VSSetShader(vs_.Get(), nullptr, 0);
        context_->PSSetShader(ps_.Get(), nullptr, 0);

        ID3D11Buffer* cbs[] = {cbuffer_.Get()};
        context_->PSSetConstantBuffers(0, 1, cbs);
        ID3D11SamplerState* samps[] = {sampler_.Get()};
        context_->PSSetSamplers(0, 1, samps);

        ID3D11ShaderResourceView* srvs[3] = {
            fs.desc.isBgra ? nullptr : fs.srvPrimary.Get(),
            fs.desc.isBgra ? nullptr : fs.srvSecondary.Get(),
            fs.desc.isBgra ? fs.srvPrimary.Get() : nullptr
        };
        context_->PSSetShaderResources(0, 3, srvs);

        context_->Draw(3, 0);

        ID3D11ShaderResourceView* nullSrvs[3] = {nullptr, nullptr, nullptr};
        context_->PSSetShaderResources(0, 3, nullSrvs);

        HRESULT pHr = st.swapChain->Present(0, DXGI_PRESENT_DO_NOT_WAIT);
        if (pHr == DXGI_ERROR_WAS_STILL_DRAWING) {
            st.swapChain->Present(0, 0);
        }
        anyPresented = true;
    }

    if (anyPresented && useDComp_ && dcompDevice_) {
        dcompDevice_->Commit();
    }
    UnlockContext();
}

void D3D11Renderer::Shutdown() {
    if (lockInit_) LockContext();
    slots_.clear();
    swapTargets_.clear();
    cbuffer_.Reset();
    sampler_.Reset();
    ps_.Reset();
    vs_.Reset();
    dcompDevice_.Reset();
    dxgiFactory_.Reset();
    if (context_) {
        context_->ClearState();
        context_->Flush();
    }
    context_.Reset();
    device_.Reset();
    if (lockInit_) {
        UnlockContext();
        DeleteCriticalSection(&ctxLock_);
        lockInit_ = false;
    }
}

} // namespace luminawall

#else

namespace luminawall {
D3D11Renderer::~D3D11Renderer() = default;
bool D3D11Renderer::Initialize() { return true; }
void D3D11Renderer::Shutdown() {}
bool D3D11Renderer::SyncSwapChains(const std::vector<RenderTargetConfig>&) { return true; }
void D3D11Renderer::TrimGpuCaches() {}
} // namespace luminawall

#endif
