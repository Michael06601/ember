#include "Renderer.h"
#include "Log.h"
#include <windows.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <dxgi1_5.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <array>
#include <compare>
#include <cstring>
#include <numeric>
#include <tuple>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")

using Microsoft::WRL::ComPtr;

namespace ember {
namespace {

constexpr int ShadowSize = 2048, MaxLights = 16, BloomLevels = 5;
constexpr DXGI_FORMAT HdrFormat = DXGI_FORMAT_R11G11B10_FLOAT;

struct Float4 {
    float x = 0, y = 0, z = 0, w = 0;
};

// Must match VertexIn in scene.hlsl.
struct Instance {
    Mat4 world;
    Color color;
    float roughness, metallic, tiling, checker;
    Float4 glow;
    float normalStrength, alphaCutoff, unused[2];
};

struct Batch {
    MeshId mesh;
    std::array<TextureId, 4> textures;
    bool masked, doubleSided;
    auto operator<=>(const Batch&) const = default;
};

struct DrawItem {
    Batch batch;
    bool castShadow;
    Instance instance;
};

struct UiVertex {
    Vec2 position, uv;
    Color color;
};

// Must match common.hlsli.
struct FrameConstants {
    Mat4 viewProj, lightViewProj, inverseViewProj;
    Float4 cameraPos, sunDirection, sunColor, skyTop, skyHorizon, skyBottom, params;
    Float4 lightPosition[MaxLights], lightColor[MaxLights];
};

// Must match post.hlsl.
struct PostConstants {
    Vec2 texel;
    float threshold, bloomStrength, exposure, unused[3];
};

struct Mesh {
    ComPtr<ID3D11Buffer> vertices, indices;
    UINT indexCount = 0;
};

struct Target {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11ShaderResourceView> srv;
    UINT width = 0, height = 0;
};

struct Glyph {
    float u0, v0, u1, v1, width, advance;
};

void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) fatal("{} failed (error 0x{:08X})", what, static_cast<unsigned>(hr));
}

Float4 linear(Color c, float scale = 1) {
    return {std::pow(c.r, 2.2f) * scale, std::pow(c.g, 2.2f) * scale, std::pow(c.b, 2.2f) * scale, c.a};
}

}

struct Renderer::Impl {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain1> swapChain;
    ComPtr<ID3D11InfoQueue> debugMessages;
    bool vsync = true, tearing = false;
    UINT width = 0, height = 0, samples = 4;

    Target backBuffer, sceneMsaa, scene, bloom[BloomLevels];
    ComPtr<ID3D11DepthStencilView> depth, shadowDepth;
    ComPtr<ID3D11ShaderResourceView> shadowMap, fontAtlas;

    ComPtr<ID3D11VertexShader> sceneVs, shadowVs, skyVs, postVs, uiVs;
    ComPtr<ID3D11PixelShader> scenePs, maskedPs, maskedShadowPs, skyPs, downPs, upPs, finalPs, uiPs;
    ComPtr<ID3D11InputLayout> meshLayout, uiLayout;
    ComPtr<ID3D11RasterizerState> solid, shadowRaster, noCull;
    ComPtr<ID3D11DepthStencilState> depthLess, depthSky, depthOff;
    ComPtr<ID3D11BlendState> additive, alphaBlend;
    ComPtr<ID3D11SamplerState> shadowSampler, linearClamp, materialSampler;
    ComPtr<ID3D11Buffer> frameBuffer, postBuffer, instanceBuffer, uiBuffer;
    UINT instanceCapacity = 0, uiCapacity = 0;

    std::vector<Mesh> meshes;
    std::vector<ComPtr<ID3D11ShaderResourceView>> textures;
    std::vector<DrawItem> items;
    struct QueuedLight {
        Vec3 position;
        PointLight light;
    };
    std::vector<QueuedLight> lights;
    std::vector<UiVertex> ui;
    std::array<Glyph, 128> glyphs{};
    float glyphHeight = 0, glyphPadding = 0, fontEm = 0;
    Vec2 solidUv;
    std::filesystem::path screenshot;

    ComPtr<ID3DBlob> compile(const wchar_t* file, const char* entry, const char* profile) {
        const auto path = exeFolder() / "shaders" / file;
        const UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        ComPtr<ID3DBlob> code, errors;
        const HRESULT hr = D3DCompileFromFile(path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, entry, profile,
                                              flags, 0, &code, &errors);
        if (errors) log("{}", static_cast<const char*>(errors->GetBufferPointer()));
        if (FAILED(hr))
            fatal("Could not compile shader {} ({}).\n{}", toUtf8(path.filename()), entry,
                  errors ? static_cast<const char*>(errors->GetBufferPointer())
                         : "Is the shaders folder beside the .exe?");
        return code;
    }
    ComPtr<ID3DBlob> vertexShader(const wchar_t* file, const char* entry, ComPtr<ID3D11VertexShader>& out) {
        auto code = compile(file, entry, "vs_5_0");
        check(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &out),
              "CreateVertexShader");
        return code;
    }
    void pixelShader(const wchar_t* file, const char* entry, ComPtr<ID3D11PixelShader>& out) {
        auto code = compile(file, entry, "ps_5_0");
        check(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &out),
              "CreatePixelShader");
    }

    ComPtr<ID3D11Buffer> buffer(UINT bytes, UINT bind, const void* data) {
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = bytes;
        desc.BindFlags = bind;
        desc.Usage = data ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DYNAMIC;
        desc.CPUAccessFlags = data ? 0 : D3D11_CPU_ACCESS_WRITE;
        D3D11_SUBRESOURCE_DATA initial{data, 0, 0};
        ComPtr<ID3D11Buffer> result;
        check(device->CreateBuffer(&desc, data ? &initial : nullptr, &result), "CreateBuffer");
        return result;
    }
    void upload(ID3D11Buffer* target, const void* data, size_t bytes) {
        D3D11_MAPPED_SUBRESOURCE mapped;
        check(context->Map(target, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "Map");
        std::memcpy(mapped.pData, data, bytes);
        context->Unmap(target, 0);
    }

    Target target(UINT w, UINT h, DXGI_FORMAT format, UINT sampleCount) {
        Target t;
        t.width = w, t.height = h;
        CD3D11_TEXTURE2D_DESC desc(format, w, h, 1, 1, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
                                   D3D11_USAGE_DEFAULT, 0, sampleCount);
        check(device->CreateTexture2D(&desc, nullptr, &t.texture), "CreateTexture2D");
        check(device->CreateRenderTargetView(t.texture.Get(), nullptr, &t.rtv), "CreateRenderTargetView");
        check(device->CreateShaderResourceView(t.texture.Get(), nullptr, &t.srv), "CreateShaderResourceView");
        return t;
    }

    void createDevice(HWND window);
    void createStates();
    void createShadowMap();
    void createFont();
    void createSizedTargets();
    void begin(const Target& t, ID3D11DepthStencilView* dsv = nullptr);
    void fullscreenPass(const Target& out, ID3D11PixelShader* ps,
                        std::initializer_list<ID3D11ShaderResourceView*> inputs, const PostConstants& constants);
    void writeScreenshot();
    void logDebugMessages();
};

Renderer::Renderer() : m(std::make_unique<Impl>()) {}
Renderer::~Renderer() = default;

void Renderer::Impl::createDevice(HWND window) {
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    const auto create = [&](D3D_DRIVER_TYPE type, UINT flags) {
        return D3D11CreateDevice(nullptr, type, nullptr, flags, &level, 1, D3D11_SDK_VERSION, &device, nullptr,
                                 &context);
    };
    HRESULT hr = E_FAIL;
#ifdef _DEBUG
    hr = create(D3D_DRIVER_TYPE_HARDWARE, D3D11_CREATE_DEVICE_DEBUG);
    log("Renderer: Direct3D debug layer {}", SUCCEEDED(hr) ? "on" : "not installed");
#endif
    if (FAILED(hr)) hr = create(D3D_DRIVER_TYPE_HARDWARE, 0);
    if (FAILED(hr)) hr = create(D3D_DRIVER_TYPE_WARP, 0);
    check(hr, "Creating the Direct3D 11 device");

    device.As(&debugMessages);

    ComPtr<IDXGIDevice> dxgiDevice;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    check(device.As(&dxgiDevice), "IDXGIDevice");
    check(dxgiDevice->GetAdapter(&adapter), "GetAdapter");
    check(adapter->GetParent(IID_PPV_ARGS(&factory)), "IDXGIFactory2");

    DXGI_ADAPTER_DESC info;
    adapter->GetDesc(&info);
    char name[256]{};
    WideCharToMultiByte(CP_UTF8, 0, info.Description, -1, name, sizeof(name) - 1, nullptr, nullptr);
    log("Renderer: Direct3D 11 on {}", name);

    ComPtr<IDXGIFactory5> factory5;
    BOOL allowTearing = FALSE;
    if (SUCCEEDED(factory.As(&factory5)))
        factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing, sizeof(allowTearing));
    tearing = allowTearing;

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = width, desc.Height = height;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.Flags = tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    check(factory->CreateSwapChainForHwnd(device.Get(), window, &desc, nullptr, nullptr, &swapChain),
          "CreateSwapChain");
    factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);

    UINT quality = 0;
    while (samples > 1 && (FAILED(device->CheckMultisampleQualityLevels(HdrFormat, samples, &quality)) || !quality))
        samples /= 2;
}

void Renderer::Impl::createStates() {
    const CD3D11_DEFAULT defaults;

    CD3D11_RASTERIZER_DESC raster(defaults);
    raster.MultisampleEnable = TRUE;
    check(device->CreateRasterizerState(&raster, &solid), "CreateRasterizerState");
    raster.CullMode = D3D11_CULL_NONE;
    check(device->CreateRasterizerState(&raster, &noCull), "CreateRasterizerState");
    raster.SlopeScaledDepthBias = 2.0f;
    raster.DepthClipEnable = FALSE;  // casters outside the shadow box still cast into it
    check(device->CreateRasterizerState(&raster, &shadowRaster), "CreateRasterizerState");

    CD3D11_DEPTH_STENCIL_DESC depthDesc(defaults);
    check(device->CreateDepthStencilState(&depthDesc, &depthLess), "CreateDepthStencilState");
    depthDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    check(device->CreateDepthStencilState(&depthDesc, &depthSky), "CreateDepthStencilState");
    depthDesc.DepthEnable = FALSE;
    check(device->CreateDepthStencilState(&depthDesc, &depthOff), "CreateDepthStencilState");

    CD3D11_BLEND_DESC blend(defaults);
    auto& rt = blend.RenderTarget[0];
    rt.BlendEnable = TRUE;
    rt.SrcBlend = D3D11_BLEND_ONE, rt.DestBlend = D3D11_BLEND_ONE;
    check(device->CreateBlendState(&blend, &additive), "CreateBlendState");
    rt.SrcBlend = D3D11_BLEND_SRC_ALPHA, rt.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    rt.SrcBlendAlpha = D3D11_BLEND_ZERO, rt.DestBlendAlpha = D3D11_BLEND_ONE;
    check(device->CreateBlendState(&blend, &alphaBlend), "CreateBlendState");

    CD3D11_SAMPLER_DESC sampler(defaults);
    check(device->CreateSamplerState(&sampler, &linearClamp), "CreateSamplerState");
    CD3D11_SAMPLER_DESC repeat(defaults);
    repeat.Filter = D3D11_FILTER_ANISOTROPIC;
    repeat.MaxAnisotropy = 8;
    repeat.AddressU = repeat.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    check(device->CreateSamplerState(&repeat, &materialSampler), "CreateSamplerState");
    sampler.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    sampler.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    check(device->CreateSamplerState(&sampler, &shadowSampler), "CreateSamplerState");

    frameBuffer = buffer(sizeof(FrameConstants), D3D11_BIND_CONSTANT_BUFFER, nullptr);
    postBuffer = buffer(sizeof(PostConstants), D3D11_BIND_CONSTANT_BUFFER, nullptr);

    auto code = vertexShader(L"scene.hlsl", "VSMain", sceneVs);
    vertexShader(L"scene.hlsl", "VSShadow", shadowVs);
    pixelShader(L"scene.hlsl", "PSMain", scenePs);
    pixelShader(L"scene.hlsl", "PSMasked", maskedPs);
    pixelShader(L"scene.hlsl", "PSMaskedShadow", maskedShadowPs);
    constexpr UINT Append = D3D11_APPEND_ALIGNED_ELEMENT;
    constexpr auto PerVertex = D3D11_INPUT_PER_VERTEX_DATA;
    constexpr auto PerInstance = D3D11_INPUT_PER_INSTANCE_DATA;
    const D3D11_INPUT_ELEMENT_DESC meshElements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, PerVertex, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, Append, PerVertex, 0},
        {"UV", 0, DXGI_FORMAT_R32G32_FLOAT, 0, Append, PerVertex, 0},
        {"VERTEXCOLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, Append, PerVertex, 0},
        {"WORLD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, PerInstance, 1},
        {"WORLD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, Append, PerInstance, 1},
        {"WORLD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, Append, PerInstance, 1},
        {"WORLD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, Append, PerInstance, 1},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, Append, PerInstance, 1},
        {"MATERIAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, Append, PerInstance, 1},
        {"GLOW", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, Append, PerInstance, 1},
        {"DETAIL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, Append, PerInstance, 1},
    };
    check(device->CreateInputLayout(meshElements, ARRAYSIZE(meshElements), code->GetBufferPointer(),
                                    code->GetBufferSize(), &meshLayout),
          "CreateInputLayout");

    vertexShader(L"sky.hlsl", "VSMain", skyVs);
    pixelShader(L"sky.hlsl", "PSMain", skyPs);
    vertexShader(L"post.hlsl", "VSMain", postVs);
    pixelShader(L"post.hlsl", "PSDown", downPs);
    pixelShader(L"post.hlsl", "PSUp", upPs);
    pixelShader(L"post.hlsl", "PSFinal", finalPs);

    code = vertexShader(L"ui.hlsl", "VSMain", uiVs);
    pixelShader(L"ui.hlsl", "PSMain", uiPs);
    const D3D11_INPUT_ELEMENT_DESC uiElements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, PerVertex, 0},
        {"UV", 0, DXGI_FORMAT_R32G32_FLOAT, 0, Append, PerVertex, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, Append, PerVertex, 0},
    };
    check(device->CreateInputLayout(uiElements, ARRAYSIZE(uiElements), code->GetBufferPointer(), code->GetBufferSize(),
                                    &uiLayout),
          "CreateInputLayout");
}

void Renderer::Impl::createShadowMap() {
    CD3D11_TEXTURE2D_DESC desc(DXGI_FORMAT_R32_TYPELESS, ShadowSize, ShadowSize, 1, 1,
                               D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
    ComPtr<ID3D11Texture2D> texture;
    check(device->CreateTexture2D(&desc, nullptr, &texture), "Shadow map");
    CD3D11_DEPTH_STENCIL_VIEW_DESC dsv(D3D11_DSV_DIMENSION_TEXTURE2D, DXGI_FORMAT_D32_FLOAT);
    check(device->CreateDepthStencilView(texture.Get(), &dsv, &shadowDepth), "Shadow map");
    CD3D11_SHADER_RESOURCE_VIEW_DESC srv(D3D11_SRV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R32_FLOAT);
    check(device->CreateShaderResourceView(texture.Get(), &srv, &shadowMap), "Shadow map");
}

void Renderer::Impl::createFont() {
    constexpr int Width = 2048, Height = 512, Padding = 8, Em = 64;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = Width;
    info.bmiHeader.biHeight = -Height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    HDC dc = CreateCompatibleDC(nullptr);
    uint8_t* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels), nullptr, 0);
    HFONT font = CreateFontW(-Em, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                             CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    if (!dc || !bitmap || !font) fatal("Could not create the font texture");
    const HGDIOBJ oldBitmap = SelectObject(dc, bitmap), oldFont = SelectObject(dc, font);
    SetTextColor(dc, RGB(255, 255, 255));
    SetBkMode(dc, TRANSPARENT);
    TEXTMETRICW metrics;
    GetTextMetricsW(dc, &metrics);

    const int cellHeight = metrics.tmHeight + Padding * 2;
    int x = 32 + Padding, y = 0;
    for (wchar_t c = 32; c < 127; ++c) {
        SIZE size;
        GetTextExtentPoint32W(dc, &c, 1, &size);
        const int cellWidth = size.cx + Padding * 2;
        if (x + cellWidth > Width) x = 0, y += cellHeight;
        TextOutW(dc, x + Padding, y + Padding, &c, 1);
        glyphs[c] = {float(x) / Width, float(y) / Height, float(x + cellWidth) / Width, float(y + cellHeight) / Height,
                     float(cellWidth), float(size.cx)};
        x += cellWidth;
    }
    GdiFlush();
    glyphHeight = float(cellHeight), glyphPadding = float(Padding), fontEm = float(Em);

    std::vector<uint8_t> coverage(Width * Height);
    for (int i = 0; i < Width * Height; ++i) coverage[i] = pixels[i * 4];
    for (int row = 0; row < 32; ++row) std::fill_n(&coverage[row * Width], 32, uint8_t(255));
    solidUv = {16.0f / Width, 16.0f / Height};

    SelectObject(dc, oldBitmap);
    SelectObject(dc, oldFont);
    DeleteObject(font);
    DeleteObject(bitmap);
    DeleteDC(dc);

    CD3D11_TEXTURE2D_DESC desc(DXGI_FORMAT_R8_UNORM, Width, Height, 1, 4,
                               D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, D3D11_USAGE_DEFAULT, 0, 1, 0,
                               D3D11_RESOURCE_MISC_GENERATE_MIPS);
    ComPtr<ID3D11Texture2D> texture;
    check(device->CreateTexture2D(&desc, nullptr, &texture), "Font texture");
    check(device->CreateShaderResourceView(texture.Get(), nullptr, &fontAtlas), "Font texture");
    context->UpdateSubresource(texture.Get(), 0, nullptr, coverage.data(), Width, 0);
    context->GenerateMips(fontAtlas.Get());
}

void Renderer::Impl::createSizedTargets() {
    backBuffer = {};
    backBuffer.width = width, backBuffer.height = height;
    check(swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer.texture)), "GetBuffer");
    CD3D11_RENDER_TARGET_VIEW_DESC srgb(D3D11_RTV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    check(device->CreateRenderTargetView(backBuffer.texture.Get(), &srgb, &backBuffer.rtv), "Back buffer view");

    sceneMsaa = target(width, height, HdrFormat, samples);
    scene = target(width, height, HdrFormat, 1);
    for (int i = 0; i < BloomLevels; ++i)
        bloom[i] = target(std::max(width >> (i + 1), 1u), std::max(height >> (i + 1), 1u), HdrFormat, 1);

    CD3D11_TEXTURE2D_DESC desc(DXGI_FORMAT_D32_FLOAT, width, height, 1, 1, D3D11_BIND_DEPTH_STENCIL,
                               D3D11_USAGE_DEFAULT, 0, samples);
    ComPtr<ID3D11Texture2D> texture;
    check(device->CreateTexture2D(&desc, nullptr, &texture), "Depth buffer");
    depth.Reset();
    check(device->CreateDepthStencilView(texture.Get(), nullptr, &depth), "Depth buffer");
}

void Renderer::initialize(HWND window, int width, int height, bool vsync) {
    m->width = std::max(width, 1), m->height = std::max(height, 1);
    m->vsync = vsync;
    m->createDevice(window);
    m->createStates();
    m->createShadowMap();
    m->createFont();
    m->createSizedTargets();
    createTexture({1, 1, {255, 255, 255, 255}}, true);
}

void Renderer::resize(int width, int height) {
    if (width <= 0 || height <= 0 || (UINT(width) == m->width && UINT(height) == m->height)) return;
    m->width = width, m->height = height;
    m->context->OMSetRenderTargets(0, nullptr, nullptr);
    m->backBuffer = {};  // every reference must go before ResizeBuffers
    m->context->Flush();
    check(m->swapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN,
                                      m->tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0),
          "ResizeBuffers");
    m->createSizedTargets();
}

MeshId Renderer::createMesh(const MeshData& data) {
    if (data.vertices.empty() || data.indices.empty()) fatal("createMesh: the mesh is empty");
    Mesh mesh;
    mesh.vertices =
        m->buffer(UINT(data.vertices.size() * sizeof(Vertex)), D3D11_BIND_VERTEX_BUFFER, data.vertices.data());
    mesh.indices =
        m->buffer(UINT(data.indices.size() * sizeof(uint32_t)), D3D11_BIND_INDEX_BUFFER, data.indices.data());
    mesh.indexCount = UINT(data.indices.size());
    m->meshes.push_back(std::move(mesh));
    return MeshId(m->meshes.size() - 1);
}

TextureId Renderer::createTexture(const Image& image, bool isColor) {
    if (image.width <= 0 || image.height <= 0 || image.rgba.size() != size_t(image.width) * image.height * 4)
        fatal("createTexture: the image is empty");
    CD3D11_TEXTURE2D_DESC desc(isColor ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM, image.width,
                               image.height, 1, 0, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
                               D3D11_USAGE_DEFAULT, 0, 1, 0, D3D11_RESOURCE_MISC_GENERATE_MIPS);
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    check(m->device->CreateTexture2D(&desc, nullptr, &texture), "CreateTexture2D");
    check(m->device->CreateShaderResourceView(texture.Get(), nullptr, &view), "CreateShaderResourceView");
    m->context->UpdateSubresource(texture.Get(), 0, nullptr, image.rgba.data(), image.width * 4, 0);
    m->context->GenerateMips(view.Get());
    m->textures.push_back(std::move(view));
    return TextureId(m->textures.size() - 1);
}

void Renderer::draw(MeshId id, const Mat4& world, const Material& mat, bool castShadow) {
    if (id >= m->meshes.size()) return;
    const auto known = [&](TextureId texture) { return texture < m->textures.size() ? texture : NoTexture; };
    const Batch batch{
        id,
        {known(mat.colorTexture), known(mat.normalTexture), known(mat.surfaceTexture), known(mat.emissiveTexture)},
        mat.alphaCutoff > 0,
        mat.doubleSided};
    const float normalStrength = batch.textures[1] == NoTexture ? 0 : mat.normalStrength;
    m->items.push_back({batch,
                        castShadow,
                        {world,
                         mat.color,
                         mat.roughness,
                         mat.metallic,
                         mat.tiling,
                         mat.checker,
                         linear(mat.emissiveColor.value_or(mat.color), mat.emissive),
                         normalStrength,
                         mat.alphaCutoff,
                         {}}});
}

void Renderer::light(Vec3 position, const PointLight& light) { m->lights.push_back({position, light}); }

float Renderer::uiWidth() const { return uiHeight * m->width / m->height; }

void Renderer::rect(float x, float y, float w, float h, Color color) {
    const auto point = [&](float px, float py) {
        return UiVertex{{px / uiWidth() * 2 - 1, 1 - py / uiHeight * 2}, m->solidUv, color};
    };
    const UiVertex a = point(x, y), b = point(x + w, y), c = point(x, y + h), d = point(x + w, y + h);
    m->ui.insert(m->ui.end(), {a, b, c, b, d, c});
}

float Renderer::textWidth(std::string_view text, float size) const {
    float width = 0;
    for (const char c : text)
        if (c >= 32 && c < 127) width += m->glyphs[c].advance;
    return width * size / m->fontEm;
}

void Renderer::text(std::string_view text, float x, float y, float size, Color color, Align align) {
    if (align != Align::Left) x -= textWidth(text, size) * (align == Align::Center ? 0.5f : 1.0f);
    const float scale = size / m->fontEm, padding = m->glyphPadding * scale;
    const float toX = 2 / uiWidth(), toY = 2 / uiHeight;
    for (const char c : text) {
        if (c < 32 || c >= 127) continue;
        const Glyph& g = m->glyphs[c];
        if (c == ' ') {
            x += g.advance * scale;
            continue;
        }
        const float x0 = (x - padding) * toX - 1, x1 = (x - padding + g.width * scale) * toX - 1;
        const float y0 = 1 - (y - padding) * toY, y1 = 1 - (y - padding + m->glyphHeight * scale) * toY;
        const UiVertex tl{{x0, y0}, {g.u0, g.v0}, color}, tr{{x1, y0}, {g.u1, g.v0}, color};
        const UiVertex bl{{x0, y1}, {g.u0, g.v1}, color}, br{{x1, y1}, {g.u1, g.v1}, color};
        m->ui.insert(m->ui.end(), {tl, tr, bl, tr, br, bl});
        x += g.advance * scale;
    }
}

void Renderer::Impl::begin(const Target& t, ID3D11DepthStencilView* dsv) {
    // Unbind textures first: Direct3D refuses to write to one that is still bound for reading.
    ID3D11ShaderResourceView* none[5]{};
    context->PSSetShaderResources(0, 5, none);
    context->OMSetRenderTargets(1, t.rtv.GetAddressOf(), dsv);
    const CD3D11_VIEWPORT viewport(0.0f, 0.0f, float(t.width), float(t.height));
    context->RSSetViewports(1, &viewport);
}

void Renderer::Impl::fullscreenPass(const Target& out, ID3D11PixelShader* ps,
                                    std::initializer_list<ID3D11ShaderResourceView*> inputs,
                                    const PostConstants& constants) {
    upload(postBuffer.Get(), &constants, sizeof(constants));
    begin(out);
    context->PSSetShaderResources(0, UINT(inputs.size()), inputs.begin());
    context->PSSetShader(ps, nullptr, 0);
    context->Draw(3, 0);
}

void Renderer::present(const Camera& camera, const Environment& env, float time) {
    using namespace DirectX;
    auto* ctx = m->context.Get();
    m_stats = {};

    FrameConstants frame;
    const auto vec = [](Vec3 v) { return XMVectorSet(v.x, v.y, v.z, 1); };
    const Vec3 sun = normalize(env.sunDirection, {0, 1, 0});
    const Mat4 view = XMMatrixLookAtLH(vec(camera.position), vec(camera.target), XMVectorSet(0, 1, 0, 0));
    frame.viewProj = view * Mat4(XMMatrixPerspectiveFovLH(radians(camera.fovDegrees), float(m->width) / m->height,
                                                          camera.nearPlane, camera.farPlane));
    frame.inverseViewProj = XMMatrixInverse(nullptr, frame.viewProj.simd());

    // The shadow box moves in whole shadow-map pixels, otherwise shadow edges would shimmer.
    const Vec3 lightUp = std::abs(sun.y) > 0.99f ? Vec3(0, 0, 1) : Vec3(0, 1, 0);
    const Mat4 lightView = XMMatrixLookToLH(XMVectorZero(), vec(-sun), vec(lightUp));
    const float r = env.shadowRadius, pixel = 2 * r / ShadowSize;
    Vec3 center = lightView.point(camera.target);
    center.x = std::round(center.x / pixel) * pixel;
    center.y = std::round(center.y / pixel) * pixel;
    frame.lightViewProj = lightView * Mat4(XMMatrixOrthographicOffCenterLH(center.x - r, center.x + r, center.y - r,
                                                                           center.y + r, center.z - 80, center.z + 80));

    frame.cameraPos = {camera.position.x, camera.position.y, camera.position.z, 1};
    frame.sunDirection = {sun.x, sun.y, sun.z, 0};
    frame.sunColor = linear(env.sunColor, env.sunIntensity);
    frame.skyTop = linear(env.skyTop), frame.skyHorizon = linear(env.skyHorizon),
    frame.skyBottom = linear(env.skyBottom);

    auto& lights = m->lights;
    const size_t lightCount = std::min<size_t>(lights.size(), MaxLights);
    std::partial_sort(lights.begin(), lights.begin() + lightCount, lights.end(), [&](const auto& a, const auto& b) {
        return length(a.position - camera.target) < length(b.position - camera.target);
    });
    for (size_t i = 0; i < lightCount; ++i) {
        const Vec3 p = lights[i].position;
        frame.lightPosition[i] = {p.x, p.y, p.z, std::max(lights[i].light.radius, 0.01f)};
        frame.lightColor[i] = linear(lights[i].light.color, lights[i].light.intensity);
    }
    frame.params = {env.fogDensity, env.ambient, time, float(lightCount)};
    m->upload(m->frameBuffer.Get(), &frame, sizeof(frame));

    const auto& items = m->items;
    std::vector<uint32_t> order(items.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
        return std::tie(items[a].batch, items[b].castShadow) < std::tie(items[b].batch, items[a].castShadow);
    });
    std::vector<Instance> instances;
    instances.reserve(items.size());
    for (const uint32_t i : order) instances.push_back(items[i].instance);
    m_stats.instances = int(instances.size());
    if (instances.size() > m->instanceCapacity) {
        m->instanceCapacity = UINT(instances.size() * 2);
        m->instanceBuffer = m->buffer(m->instanceCapacity * sizeof(Instance), D3D11_BIND_VERTEX_BUFFER, nullptr);
    }
    if (!instances.empty()) m->upload(m->instanceBuffer.Get(), instances.data(), instances.size() * sizeof(Instance));

    const auto drawBatches = [&](bool shadowPass) {
        for (size_t first = 0, next; first < order.size(); first = next) {
            const Batch& batch = items[order[first]].batch;
            size_t casters = 0;
            for (next = first; next < order.size() && items[order[next]].batch == batch; ++next)
                casters += items[order[next]].castShadow;
            const UINT count = UINT(shadowPass ? casters : next - first);
            if (!count) continue;

            if (!shadowPass) ctx->RSSetState(batch.doubleSided ? m->noCull.Get() : m->solid.Get());
            auto* opaque = shadowPass ? nullptr : m->scenePs.Get();
            auto* masked = shadowPass ? m->maskedShadowPs.Get() : m->maskedPs.Get();
            ctx->PSSetShader(batch.masked ? masked : opaque, nullptr, 0);
            ID3D11ShaderResourceView* textures[4];
            for (size_t i = 0; i < 4; ++i) textures[i] = m->textures[batch.textures[i]].Get();
            ctx->PSSetShaderResources(1, 4, textures);

            const Mesh& mesh = m->meshes[batch.mesh];
            ID3D11Buffer* buffers[] = {mesh.vertices.Get(), m->instanceBuffer.Get()};
            const UINT strides[] = {sizeof(Vertex), sizeof(Instance)}, offsets[] = {0, 0};
            ctx->IASetVertexBuffers(0, 2, buffers, strides, offsets);
            ctx->IASetIndexBuffer(mesh.indices.Get(), DXGI_FORMAT_R32_UINT, 0);
            ctx->DrawIndexedInstanced(mesh.indexCount, count, 0, 0, UINT(first));
            ++m_stats.drawCalls;
        }
    };

    ID3D11Buffer* constants[] = {m->frameBuffer.Get(), m->postBuffer.Get()};
    ctx->VSSetConstantBuffers(0, 2, constants);
    ctx->PSSetConstantBuffers(0, 2, constants);
    ID3D11SamplerState* samplers[] = {m->shadowSampler.Get(), m->linearClamp.Get(), m->materialSampler.Get()};
    ctx->PSSetSamplers(0, 3, samplers);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->OMSetBlendState(nullptr, nullptr, 0xffffffff);

    Target shadow;
    shadow.width = shadow.height = ShadowSize;
    m->begin(shadow, m->shadowDepth.Get());
    ctx->ClearDepthStencilView(m->shadowDepth.Get(), D3D11_CLEAR_DEPTH, 1, 0);
    ctx->IASetInputLayout(m->meshLayout.Get());
    ctx->OMSetDepthStencilState(m->depthLess.Get(), 0);
    ctx->RSSetState(m->shadowRaster.Get());
    ctx->VSSetShader(m->shadowVs.Get(), nullptr, 0);
    drawBatches(true);

    m->begin(m->sceneMsaa, m->depth.Get());
    ctx->ClearDepthStencilView(m->depth.Get(), D3D11_CLEAR_DEPTH, 1, 0);
    ctx->PSSetShaderResources(0, 1, m->shadowMap.GetAddressOf());
    ctx->VSSetShader(m->sceneVs.Get(), nullptr, 0);
    drawBatches(false);

    ctx->IASetInputLayout(nullptr);
    ctx->RSSetState(m->noCull.Get());
    ctx->OMSetDepthStencilState(m->depthSky.Get(), 0);
    ctx->VSSetShader(m->skyVs.Get(), nullptr, 0);
    ctx->PSSetShader(m->skyPs.Get(), nullptr, 0);
    ctx->Draw(3, 0);

    if (m->samples > 1)
        ctx->ResolveSubresource(m->scene.texture.Get(), 0, m->sceneMsaa.texture.Get(), 0, HdrFormat);
    else
        ctx->CopyResource(m->scene.texture.Get(), m->sceneMsaa.texture.Get());

    ctx->OMSetDepthStencilState(m->depthOff.Get(), 0);
    ctx->VSSetShader(m->postVs.Get(), nullptr, 0);
    const auto passConstants = [&](const Target& source, float threshold) {
        return PostConstants{{1.0f / source.width, 1.0f / source.height}, threshold, env.bloom, env.exposure, {}};
    };
    for (int i = 0; i < BloomLevels; ++i) {
        const Target& source = i ? m->bloom[i - 1] : m->scene;
        m->fullscreenPass(m->bloom[i], m->downPs.Get(), {source.srv.Get()}, passConstants(source, i ? 0.0f : 1.0f));
    }
    ctx->OMSetBlendState(m->additive.Get(), nullptr, 0xffffffff);
    for (int i = BloomLevels - 1; i > 0; --i)
        m->fullscreenPass(m->bloom[i - 1], m->upPs.Get(), {m->bloom[i].srv.Get()}, passConstants(m->bloom[i], 0));
    ctx->OMSetBlendState(nullptr, nullptr, 0xffffffff);

    m->fullscreenPass(m->backBuffer, m->finalPs.Get(), {m->scene.srv.Get(), m->bloom[0].srv.Get()},
                      passConstants(m->scene, 0));

    if (!m->ui.empty()) {
        if (m->ui.size() > m->uiCapacity) {
            m->uiCapacity = UINT(m->ui.size() * 2);
            m->uiBuffer = m->buffer(m->uiCapacity * sizeof(UiVertex), D3D11_BIND_VERTEX_BUFFER, nullptr);
        }
        m->upload(m->uiBuffer.Get(), m->ui.data(), m->ui.size() * sizeof(UiVertex));
        m->begin(m->backBuffer);
        const UINT stride = sizeof(UiVertex), offset = 0;
        ctx->IASetInputLayout(m->uiLayout.Get());
        ctx->IASetVertexBuffers(0, 1, m->uiBuffer.GetAddressOf(), &stride, &offset);
        ctx->OMSetBlendState(m->alphaBlend.Get(), nullptr, 0xffffffff);
        ctx->VSSetShader(m->uiVs.Get(), nullptr, 0);
        ctx->PSSetShader(m->uiPs.Get(), nullptr, 0);
        ctx->PSSetShaderResources(0, 1, m->fontAtlas.GetAddressOf());
        ctx->Draw(UINT(m->ui.size()), 0);
        ++m_stats.drawCalls;
    }

    if (!m->screenshot.empty()) m->writeScreenshot();

    const HRESULT hr =
        m->swapChain->Present(m->vsync ? 1 : 0, !m->vsync && m->tearing ? DXGI_PRESENT_ALLOW_TEARING : 0);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
        fatal("The graphics device was reset (0x{:08X})", unsigned(m->device->GetDeviceRemovedReason()));

    m->logDebugMessages();

    m->items.clear();
    lights.clear();
    m->ui.clear();
}

void Renderer::Impl::logDebugMessages() {
    if (!debugMessages) return;
    const UINT64 count = debugMessages->GetNumStoredMessages();
    for (UINT64 i = 0; i < count; ++i) {
        SIZE_T size = 0;
        debugMessages->GetMessage(i, nullptr, &size);
        std::vector<char> storage(size);
        auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
        if (SUCCEEDED(debugMessages->GetMessage(i, message, &size)) &&
            message->Severity <= D3D11_MESSAGE_SEVERITY_WARNING)
            log("Direct3D: {}", message->pDescription);
    }
    debugMessages->ClearStoredMessages();
}

void Renderer::saveScreenshot(std::filesystem::path png) { m->screenshot = std::move(png); }

void Renderer::Impl::writeScreenshot() {
    const auto path = std::exchange(screenshot, {});
    D3D11_TEXTURE2D_DESC desc;
    backBuffer.texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> copy;
    check(device->CreateTexture2D(&desc, nullptr, &copy), "Screenshot");
    context->CopyResource(copy.Get(), backBuffer.texture.Get());

    D3D11_MAPPED_SUBRESOURCE mapped;
    check(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Screenshot");
    std::vector<BYTE> bgr(size_t(width) * height * 3);
    for (UINT y = 0; y < height; ++y) {
        const BYTE* in = static_cast<const BYTE*>(mapped.pData) + size_t(y) * mapped.RowPitch;
        BYTE* out = &bgr[size_t(y) * width * 3];
        for (UINT x = 0; x < width; ++x, in += 4, out += 3) out[0] = in[2], out[1] = in[1], out[2] = in[0];
    }
    context->Unmap(copy.Get(), 0);

    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> image;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    if (SUCCEEDED(hr)) hr = wic->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE);
    if (SUCCEEDED(hr)) hr = wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (SUCCEEDED(hr)) hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(&image, nullptr);
    if (SUCCEEDED(hr)) hr = image->Initialize(nullptr);
    if (SUCCEEDED(hr)) hr = image->SetSize(width, height);
    if (SUCCEEDED(hr)) hr = image->SetPixelFormat(&format);
    if (SUCCEEDED(hr)) hr = image->WritePixels(height, width * 3, UINT(bgr.size()), bgr.data());
    if (SUCCEEDED(hr)) hr = image->Commit();
    if (SUCCEEDED(hr)) hr = encoder->Commit();
    if (SUCCEEDED(hr))
        log("Saved screenshot {}", toUtf8(path));
    else
        log("Could not save a screenshot to {} (0x{:08X})", toUtf8(path), unsigned(hr));
}

}
