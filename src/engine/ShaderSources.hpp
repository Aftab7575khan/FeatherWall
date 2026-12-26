#pragma once

namespace luminawall {

inline const char* kWallpaperVertexShaderHLSL = R"(
struct VSOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOut main(uint vid : SV_VertexID) {
    VSOut o;
    // Full-screen triangle with zero vertex buffer allocation
    float2 grid = float2((vid << 1) & 2, vid & 2);
    o.pos = float4(grid * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    o.uv = grid;
    return o;
}
)";

inline const char* kWallpaperPixelShaderHLSL = R"(
Texture2D<float>  texY    : register(t0);
Texture2D<float2> texUV   : register(t1);
Texture2D<float4> texBGRA : register(t2);
SamplerState      sampLin : register(s0);

cbuffer WallpaperParams : register(b0) {
    float4 uvXform;      // x: offsetX, y: offsetY, z: scaleX, w: scaleY
    float4 spanXform;    // x: spanOriginX, y: spanOriginY, z: spanSizeX, w: spanSizeY
    float4 srcCrop;      // x: visibleMaxU, y: visibleMaxV, z: texelW, w: texelH
    float4 colorBasic;   // x: brightness, y: contrast, z: saturation, w: gamma
    float4 colorExtra;   // x: hueRad, y: vignette, z: blur, w: tintStrength
    float4 tintAndFlags; // xyz: tintRGB, w: packed flags (bit0=BGRA, bit1=BT709, bit2=LimitedRange, bit3=FlipH, bit4=FlipV)
};

float3 DecodeSample(float2 uv, int flags) {
    float2 clampedUv = saturate(uv) * srcCrop.xy;
    if ((flags & 1) != 0) {
        return texBGRA.SampleLevel(sampLin, clampedUv, 0).rgb;
    }

    float y = texY.SampleLevel(sampLin, clampedUv, 0);
    float2 cbcr = texUV.SampleLevel(sampLin, clampedUv, 0);

    float cb = cbcr.x - 0.5f;
    float cr = cbcr.y - 0.5f;

    if ((flags & 4) != 0) {
        // Studio / Limited range (Y: 16..235, UV: 16..240)
        y = (y - (16.0f / 255.0f)) * (255.0f / 219.0f);
        cb *= (255.0f / 224.0f);
        cr *= (255.0f / 224.0f);
    }

    float3 rgb;
    if ((flags & 2) != 0) {
        // BT.709 (HD / 1080p)
        rgb.r = y + 1.5748f * cr;
        rgb.g = y - 0.187324f * cb - 0.468124f * cr;
        rgb.b = y + 1.8556f * cb;
    } else {
        // BT.601 (SD)
        rgb.r = y + 1.402f * cr;
        rgb.g = y - 0.344136f * cb - 0.714136f * cr;
        rgb.b = y + 1.772f * cb;
    }
    return saturate(rgb);
}

float3 RotateHue(float3 col, float angleRad) {
    const float3 k = float3(0.57735027f, 0.57735027f, 0.57735027f);
    float cosA = cos(angleRad);
    float sinA = sin(angleRad);
    return col * cosA + cross(k, col) * sinA + k * dot(k, col) * (1.0f - cosA);
}

float4 main(float4 pos : SV_Position, float2 screenUv : TEXCOORD0) : SV_Target {
    int flags = (int)(tintAndFlags.w + 0.5f);

    // Apply multi-monitor span sub-rectangle
    float2 normUv = spanXform.xy + screenUv * spanXform.zw;
    if ((flags & 8) != 0)  normUv.x = 1.0f - normUv.x;
    if ((flags & 16) != 0) normUv.y = 1.0f - normUv.y;

    float2 srcUv = uvXform.xy + normUv * uvXform.zw;

    // Letterbox / Pillarbox clean black border
    if (srcUv.x < 0.0f || srcUv.x > 1.0f || srcUv.y < 0.0f || srcUv.y > 1.0f) {
        return float4(0.0f, 0.0f, 0.0f, 1.0f);
    }

    float3 rgb = DecodeSample(srcUv, flags);

    // Optional soft Gaussian-like 5-tap blur on GPU
    float blurAmt = colorExtra.z;
    if (blurAmt > 0.005f) {
        float2 d = srcCrop.zw * (blurAmt * 14.0f);
        float3 accum = rgb * 0.30f;
        accum += DecodeSample(srcUv + float2( d.x,  d.y), flags) * 0.175f;
        accum += DecodeSample(srcUv + float2(-d.x,  d.y), flags) * 0.175f;
        accum += DecodeSample(srcUv + float2( d.x, -d.y), flags) * 0.175f;
        accum += DecodeSample(srcUv + float2(-d.x, -d.y), flags) * 0.175f;
        rgb = accum;
    }

    // Contrast & Brightness
    rgb = (rgb - 0.5f) * colorBasic.y + 0.5f + colorBasic.x;
    rgb = saturate(rgb);

    // Saturation
    float luma = dot(rgb, float3(0.2126f, 0.7152f, 0.0722f));
    rgb = lerp(float3(luma, luma, luma), rgb, colorBasic.z);
    rgb = saturate(rgb);

    // Hue shift
    if (abs(colorExtra.x) > 0.001f) {
        rgb = saturate(RotateHue(rgb, colorExtra.x));
    }

    // Gamma
    float invGamma = 1.0f / max(colorBasic.w, 0.1f);
    rgb = pow(max(rgb, 0.0001f), invGamma);

    // Color Tint
    if (colorExtra.w > 0.001f) {
        rgb = lerp(rgb, tintAndFlags.xyz * luma * 1.35f + tintAndFlags.xyz * 0.25f, colorExtra.w);
    }

    // Vignette
    float vig = colorExtra.y;
    if (vig > 0.001f) {
        float2 centered = screenUv - 0.5f;
        float distSq = dot(centered, centered) * 2.4f;
        float mask = saturate(1.0f - distSq * vig);
        rgb *= mask;
    }

    return float4(saturate(rgb), 1.0f);
}
)";

} // namespace luminawall
