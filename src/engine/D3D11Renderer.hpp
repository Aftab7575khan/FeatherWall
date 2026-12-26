#pragma once

#include "../core/LayoutMath.hpp"

#ifdef _WIN32
#include "../core/WinUtils.hpp"
#include <d3d11_4.h>
#include <dcomp.h>
#include <dxgi1_3.h>
#endif

#include <cstdint>
#include <string>
#include <vector>

namespace luminawall {

struct FrameDescriptor {
    int texWidth = 0;
    int texHeight = 0;
    int visibleWidth = 0;
    int visibleHeight = 0;
    bool isBgra = false;
    bool isBt709 = true;
    bool isLimitedRange = true;
};

struct RenderTargetConfig {
    std::string deviceName;
    RectI screenRect{};
    RectI virtualDesktop{};
    int renderWidth = 0;  // Scaled swapchain width (0 = match screenRect.Width())
    int renderHeight = 0; // Scaled swapchain height (0 = match screenRect.Height())
    FitMode fitMode = FitMode::Fill;
    ColorAdjustments adjustments{};
    int sourceSlot = 0;
#ifdef _WIN32
    HWND hwnd = nullptr;
#else
    void* hwnd = nullptr;
#endif
};

class D3D11Renderer {
public:
    D3D11Renderer() = default;
    ~D3D11Renderer();

    D3D11Renderer(const D3D11Renderer&) = delete;
    D3D11Renderer& operator=(const D3D11Renderer&) = delete;

    bool Initialize();
    void Shutdown();

    bool IsDirectCompositionActive() const { return useDComp_; }
    bool SupportsVideoDecoding() const { return hasVideoSupport_; }
    const std::string& AdapterName() const { return adapterName_; }
    double DedicatedVramMB() const { return dedicatedVramMb_; }

    bool SyncSwapChains(const std::vector<RenderTargetConfig>& targets);
    void TrimGpuCaches();

#ifdef _WIN32
    ID3D11Device* Device() const { return device_.Get(); }
    ID3D11DeviceContext* Context() const { return context_.Get(); }
    IDXGIFactory2* DxgiFactory() const { return dxgiFactory_.Get(); }

    void LockContext() { EnterCriticalSection(&ctxLock_); }
    void UnlockContext() { LeaveCriticalSection(&ctxLock_); }

    bool UploadGpuTexture(int slot, ID3D11Texture2D* srcTex, UINT subresourceIdx, const FrameDescriptor& desc);
    bool UploadCpuPixels(int slot, const void* data, int rowPitch, int uvRowPitch, const FrameDescriptor& desc);
    void ReleaseSourceSlot(int slot);

    void RenderTargets(const std::vector<RenderTargetConfig>& targets);
#endif

private:
#ifdef _WIN32
    struct SwapTarget {
        HWND hwnd = nullptr;
        int width = 0;
        int height = 0;
        ComPtr<IDXGISwapChain1> swapChain;
        ComPtr<ID3D11RenderTargetView> rtv;
        ComPtr<IDCompositionTarget> dcompTarget;
        ComPtr<IDCompositionVisual> dcompVisual;
    };

    struct FrameSlot {
        FrameDescriptor desc{};
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> srvPrimary;
        ComPtr<ID3D11ShaderResourceView> srvSecondary;
    };

    struct alignas(16) ShaderParamsCB {
        float uvXform[4];
        float spanXform[4];
        float srcCrop[4];
        float colorBasic[4];
        float colorExtra[4];
        float tintAndFlags[4];
    };

    bool CompileShaders();
    bool EnsureSlotTexture(int slot, const FrameDescriptor& desc);
    bool CreateOrResizeSwapTarget(SwapTarget& target, HWND hwnd, int width, int height);

    CRITICAL_SECTION ctxLock_{};
    bool lockInit_ = false;
    bool useDComp_ = false;
    bool hasVideoSupport_ = false;
    std::string adapterName_;
    double dedicatedVramMb_ = 0.0;

    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<IDXGIFactory2> dxgiFactory_;
    ComPtr<IDCompositionDevice> dcompDevice_;

    ComPtr<ID3D11VertexShader> vs_;
    ComPtr<ID3D11PixelShader> ps_;
    ComPtr<ID3D11SamplerState> sampler_;
    ComPtr<ID3D11Buffer> cbuffer_;

    std::vector<SwapTarget> swapTargets_;
    std::vector<FrameSlot> slots_;
#else
    bool useDComp_ = false;
    bool hasVideoSupport_ = false;
    std::string adapterName_ = "Stub";
    double dedicatedVramMb_ = 0.0;
#endif
};

} // namespace luminawall
