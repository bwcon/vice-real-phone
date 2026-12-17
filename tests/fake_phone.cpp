// A tiny Direct3D 12 program that acts like the game: each frame it draws a
// portrait target, moves it to shader read with an enhanced barrier, and then
// reads it back. The add-on must have replaced the gray picture with its own.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <set>

using Microsoft::WRL::ComPtr;

// Built twice. With RUNNER_D3D: the runners' own Direct3D version, where each command list
// has its own function table. Without: the one in Windows, with the debug layer.
#ifdef RUNNER_D3D
extern "C" {
__declspec(dllexport) extern const UINT D3D12SDKVersion = 620;
__declspec(dllexport) extern const char *D3D12SDKPath = ".\\D3D12\\";
}
#endif

#define CHECK(x)                                                        \
    do {                                                                \
        if (!(x)) {                                                     \
            std::printf("FAIL line %d: %s\n", __LINE__, #x);            \
            std::exit(1);                                               \
        }                                                               \
    } while (0)
#define OK(x) CHECK(SUCCEEDED(x))

// What the "game" gets. While the mouse controls the phone, it must get the keys but not the mouse.
int g_game_keys = 0, g_game_clicks = 0, g_game_wheel = 0;

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_KEYDOWN) ++g_game_keys;
    if (message == WM_CHAR) ++g_game_keys;
    if (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN) ++g_game_clicks;
    if (message == WM_MOUSEWHEEL) ++g_game_wheel;
    return DefWindowProcA(window, message, w, l);
}

int main() {
    const UINT W = 512, H = 1024;
    ComPtr<ID3D12Debug> debug;
    const bool layer = SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)));
    if (layer) debug->EnableDebugLayer();

    ComPtr<IDXGIFactory4> factory;
    OK(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)));
    ComPtr<ID3D12Device10> device;
    OK(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)));
    D3D12_COMMAND_QUEUE_DESC qd{};
    ComPtr<ID3D12CommandQueue> queue;
    OK(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)));

    WNDCLASSA wc{};
    wc.lpfnWndProc = window_proc;
    wc.lpszClassName = "fake_phone";
    RegisterClassA(&wc);
    // FAKE_PHONE_SHOW: a visible window in the size of a game, to look at the text at the top right.
    const bool show = GetEnvironmentVariableA("FAKE_PHONE_SHOW", nullptr, 0) > 0;
    HWND window = CreateWindowA("fake_phone", "fake phone", WS_POPUP, 0, 0, show ? 1280 : 640, show ? 720 : 360, 0, 0, 0, 0);
    if (show) ShowWindow(window, SW_SHOWNOACTIVATE);
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = show ? 1280 : 640, sd.Height = show ? 720 : 360, sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM, sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, sd.BufferCount = 2, sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    ComPtr<IDXGISwapChain1> swap;
    OK(factory->CreateSwapChainForHwnd(queue.Get(), window, &sd, nullptr, nullptr, &swap));

    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC1 td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = W, td.Height = H, td.DepthOrArraySize = 1, td.MipLevels = 1, td.SampleDesc.Count = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ComPtr<ID3D12Resource> phone;
    OK(device->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &td, D3D12_BARRIER_LAYOUT_SHADER_RESOURCE, nullptr,
                                        nullptr, 0, nullptr, IID_PPV_ARGS(&phone)));
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    ComPtr<ID3D12DescriptorHeap> rtvs;
    OK(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtvs)));
    const auto rtv = rtvs->GetCPUDescriptorHandleForHeapStart();
    device->CreateRenderTargetView(phone.Get(), nullptr, rtv);

    const UINT pitch = (W * 4 + 255) & ~255u;
    D3D12_HEAP_PROPERTIES back{D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = UINT64(pitch) * H, bd.Height = 1, bd.DepthOrArraySize = 1, bd.MipLevels = 1, bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> buffer;
    OK(device->CreateCommittedResource(&back, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                       IID_PPV_ARGS(&buffer)));

    ComPtr<ID3D12CommandAllocator> allocator;
    OK(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
    // The runners keep many lists, and Direct3D gives each one its own function table.
    ComPtr<ID3D12GraphicsCommandList7> pool[40], list;
    for (auto &l : pool)
        OK(device->CreateCommandList1(0, D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_LIST_FLAG_NONE, IID_PPV_ARGS(&l)));
    ComPtr<ID3D12Fence> fence;
    OK(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));

    const auto barrier = [&](D3D12_BARRIER_SYNC s0, D3D12_BARRIER_SYNC s1, D3D12_BARRIER_ACCESS a0, D3D12_BARRIER_ACCESS a1,
                             D3D12_BARRIER_LAYOUT l0, D3D12_BARRIER_LAYOUT l1) {
        D3D12_TEXTURE_BARRIER b{s0, s1, a0, a1, l0, l1, phone.Get(), {0xffffffff}, D3D12_TEXTURE_BARRIER_FLAG_NONE};
        D3D12_BARRIER_GROUP g{D3D12_BARRIER_TYPE_TEXTURE, 1};
        g.pTextureBarriers = &b;
        list->Barrier(1, &g);
    };
    UINT8 *data = nullptr;
    OK(buffer->Map(0, nullptr, reinterpret_cast<void **>(&data)));
    std::set<UINT64> pictures;  // different pictures seen
    const UINT64 start = GetTickCount64(), run_ms = GetEnvironmentVariableA("FAKE_PHONE_LONG", nullptr, 0) ? 6000 : 2000;
    for (UINT64 frame = 1; GetTickCount64() - start < run_ms; ++frame) {
        // The player, as messages to this window only. tests/run.py reads what comes out at the phone.
        static int step = 0;
        const UINT64 ms = GetTickCount64() - start;
        if (step == 0 && ms > 800) {
            ++step;
            PostMessageA(window, WM_KEYDOWN, 'H', 1), PostMessageA(window, WM_CHAR, 'H', 1);
            PostMessageA(window, WM_CHAR, 't', 1);
            PostMessageA(window, WM_KEYDOWN, VK_BACK, 1), PostMessageA(window, WM_CHAR, 8, 1);
            PostMessageA(window, WM_RBUTTONDOWN, 0, 0);
            PostMessageA(window, WM_MOUSEWHEEL, WPARAM(-240) << 16, 0);
            PostMessageA(window, WM_LBUTTONDOWN, 0, 0);
        } else if (step == 1 && ms > 1200) {
            ++step;
            PostMessageA(window, WM_LBUTTONUP, 0, 0);
        }
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        OK(allocator->Reset());
        list = pool[frame % 40];
        OK(list->Reset(allocator.Get(), nullptr));
        barrier(D3D12_BARRIER_SYNC_ALL_SHADING, D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
                D3D12_BARRIER_ACCESS_RENDER_TARGET, D3D12_BARRIER_LAYOUT_SHADER_RESOURCE, D3D12_BARRIER_LAYOUT_RENDER_TARGET);
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        const float gray[4] = {0.5f, 0.5f, 0.5f, 1};
        list->ClearRenderTargetView(rtv, gray, 0, nullptr);
        barrier(D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_SYNC_ALL_SHADING, D3D12_BARRIER_ACCESS_RENDER_TARGET,
                D3D12_BARRIER_ACCESS_SHADER_RESOURCE, D3D12_BARRIER_LAYOUT_RENDER_TARGET, D3D12_BARRIER_LAYOUT_SHADER_RESOURCE);
        barrier(D3D12_BARRIER_SYNC_ALL_SHADING, D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
                D3D12_BARRIER_ACCESS_COPY_SOURCE, D3D12_BARRIER_LAYOUT_SHADER_RESOURCE, D3D12_BARRIER_LAYOUT_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION from{phone.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        D3D12_TEXTURE_COPY_LOCATION to{buffer.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        to.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, W, H, 1, pitch};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        barrier(D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_SYNC_ALL_SHADING, D3D12_BARRIER_ACCESS_COPY_SOURCE,
                D3D12_BARRIER_ACCESS_SHADER_RESOURCE, D3D12_BARRIER_LAYOUT_COPY_SOURCE, D3D12_BARRIER_LAYOUT_SHADER_RESOURCE);
        OK(list->Close());
        ID3D12CommandList *lists[] = {list.Get()};
        queue->ExecuteCommandLists(1, lists);
        OK(swap->Present(0, 0));
        OK(queue->Signal(fence.Get(), frame));
        OK(fence->SetEventOnCompletion(frame, nullptr));
        UINT64 sum = 0;
        for (size_t i = 0; i < size_t(pitch) * H / 8; ++i) sum = sum * 31 + reinterpret_cast<UINT64 *>(data)[i];
        pictures.insert(sum);
    }

    // The colors in the corners of the test video, and the gray of the game.
    const auto is = [&](UINT x, UINT y, int r, int g, int b) {
        const UINT8 *p = data + size_t(pitch) * y + 4 * x;
        return std::abs(p[0] - r) < 12 && std::abs(p[1] - g) < 12 && std::abs(p[2] - b) < 12;
    };
    const int corners = is(8, 8, 255, 0, 0) + is(W - 8, 8, 0, 255, 0) + is(8, H - 8, 0, 0, 255) + is(W - 8, H - 8, 255, 255, 0);
    const int gray = is(8, 8, 128, 128, 128) + is(W / 2, H / 2, 128, 128, 128) + is(W - 8, H - 8, 128, 128, 128);
    ComPtr<ID3D12InfoQueue> info;
    UINT64 errors = 0;
    if (layer && SUCCEEDED(device.As(&info)))
        for (UINT64 i = 0; i < info->GetNumStoredMessages(); ++i) {
            SIZE_T size = 0;
            info->GetMessage(i, nullptr, &size);
            auto *m = static_cast<D3D12_MESSAGE *>(std::malloc(size));
            info->GetMessage(i, m, &size);
            if (m->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) ++errors, std::printf("D3D12: %s\n", m->pDescription);
            std::free(m);
        }
    char core[MAX_PATH] = "";
    GetModuleFileNameA(GetModuleHandleA("D3D12Core.dll"), core, MAX_PATH);
    std::printf("Direct3D from %s\n", core);
#ifdef RUNNER_D3D
    CHECK(std::strstr(core, "\\D3D12\\"));
#endif
    std::printf("%d of 4 corners, gray %d of 3 places, %zu different pictures; debug layer %s, %llu errors\n", corners, gray,
                pictures.size(), info ? "on" : "off", errors);
    std::printf("the game got %d keys, %d clicks, %d wheel turns\n", g_game_keys, g_game_clicks, g_game_wheel);
    char expect[16] = "";
    GetEnvironmentVariableA("FAKE_PHONE_EXPECT", expect, sizeof expect);
    const bool ours = !std::strcmp(expect, "phone");
    CHECK(g_game_keys == 5 && g_game_clicks == (ours ? 0 : 2) && g_game_wheel == (ours ? 0 : 1));
    if (ours) CHECK(corners == 4 && gray == 0 && pictures.size() > 30);
    else if (!std::strcmp(expect, "notice")) CHECK(corners == 0 && gray == 0 && pictures.size() < 5);
    else CHECK(gray == 3 && pictures.size() == 1);
    CHECK(errors == 0);
    std::printf("PASS: the phone shows: %s\n", expect);
}
