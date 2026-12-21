#include "../src/Plugin.cpp"
#include <cassert>

namespace {
struct Input {
    int axis;
    float delta;
    int active;
};

void __attribute__((thiscall)) Capture(Input* input, int axis, float delta, int active) {
    *input = {axis, delta, active};
}

float observedCamera;
void __attribute__((thiscall)) CaptureCamera(BYTE* camera) {
    std::memcpy(&observedCamera, camera + 0x5c8, sizeof(observedCamera));
}

bool __attribute__((thiscall)) CaptureHudInit(BYTE*, int team, int player) {
    return team == 1 && player == 0;
}

HudViewport observedViewport;
HudViewport observedHealth;
StatusLayout observedStatus;
int __attribute__((thiscall)) CaptureHudDraw(BYTE* panel) {
    std::memcpy(&observedViewport, panel + ViewportOffset, sizeof(observedViewport));
    auto* health = *reinterpret_cast<BYTE**>(panel + PlayerHealthPanel);
    std::memcpy(&observedHealth, health + ViewportOffset, sizeof(observedHealth));
    observedStatus = ReadStatusLayout(panel);
    return 1;
}

template<typename Function>
Function Destination(const BYTE* call) {
    uint32_t displacement;
    std::memcpy(&displacement, call + 1, sizeof(displacement));
    return reinterpret_cast<Function>(reinterpret_cast<uintptr_t>(call + 5) + displacement);
}

void TestGraphics() {
    HWND window = CreateWindowExW(0, L"STATIC", L"OSD test", WS_POPUP, 0, 0, 640, 480,
                                  nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    assert(window);
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    assert(d3d);
    D3DPRESENT_PARAMETERS params{};
    params.Windowed = TRUE;
    params.SwapEffect = D3DSWAPEFFECT_DISCARD;
    params.hDeviceWindow = window;
    params.BackBufferWidth = 640;
    params.BackBufferHeight = 480;
    params.BackBufferFormat = D3DFMT_X8R8G8B8;
    IDirect3DDevice9* device = nullptr;
    assert(SUCCEEDED(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
                                      D3DCREATE_SOFTWARE_VERTEXPROCESSING, &params, &device)));
    assert(SUCCEEDED(device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE)));
    assert(SUCCEEDED(device->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff404040, 1, 0)));
    IDirect3DSurface9* target = nullptr;
    IDirect3DSurface9* offscreen = nullptr;
    assert(SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &target)));
    assert(SUCCEEDED(device->CreateRenderTarget(320, 240, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0,
                                                FALSE, &offscreen, nullptr)));
    assert(SUCCEEDED(device->SetRenderTarget(0, offscreen)));
    const D3DVIEWPORT9 viewport{10, 10, 300, 220, 0, 1};
    assert(SUCCEEDED(device->SetViewport(&viewport)));
    const DWORD now = GetTickCount();
    osdText[0] = 0;
    controls.camera = {};
    controls.mouse = {};
    controls.startupDurationMs = 4000;
    RenderFrameOverlay(device, now, true);
    DWORD blend = TRUE;
    assert(SUCCEEDED(device->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend)) && blend == FALSE);
    D3DVIEWPORT9 restoredViewport{};
    assert(SUCCEEDED(device->GetViewport(&restoredViewport)));
    assert(std::memcmp(&restoredViewport, &viewport, sizeof(viewport)) == 0);
    IDirect3DSurface9* restored = nullptr;
    assert(SUCCEEDED(device->GetRenderTarget(0, &restored)) && restored == offscreen);
    restored->Release();
    IDirect3DSurface9* copy = nullptr;
    assert(SUCCEEDED(device->CreateOffscreenPlainSurface(640, 480, D3DFMT_X8R8G8B8,
                                                        D3DPOOL_SYSTEMMEM, &copy, nullptr)));
    assert(SUCCEEDED(device->GetRenderTargetData(target, copy)));
    D3DLOCKED_RECT locked{};
    assert(SUCCEEDED(copy->LockRect(&locked, nullptr, D3DLOCK_READONLY)));
    // At 640x480 the new G starts six pixels into the centered title at x=290.
    constexpr BYTE expectedG[] = {14, 17, 16, 23, 17, 17, 15};
    for (int y = 0; y < 7; ++y) {
        const auto* row = reinterpret_cast<const DWORD*>(static_cast<BYTE*>(locked.pBits) + (18 + y) * locked.Pitch);
        for (int x = 0; x < 5; ++x) {
            assert(((row[296 + x] & 0x00ffffff) == 0xf0f0f0) == ((expectedG[y] & (16 >> x)) != 0));
        }
    }
    unsigned foreground = 0;
    unsigned background = 0;
    for (int y = 12; y < 31; ++y) {
        const auto* row = reinterpret_cast<const DWORD*>(static_cast<BYTE*>(locked.pBits) + y * locked.Pitch);
        for (int x = 245; x < 395; ++x) {
            const auto rgb = row[x] & 0x00ffffff;
            if (rgb == 0xf0f0f0) ++foreground;
            if (rgb < 0x404040) ++background;
        }
    }
    assert(foreground > 90 && background > 800);
    copy->UnlockRect();
    assert(SUCCEEDED(device->SetRenderTarget(0, target)));
    assert(SUCCEEDED(device->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff404040, 1, 0)));
    RenderFrameOverlay(device, now + 4000, true);
    assert(SUCCEEDED(device->GetRenderTargetData(target, copy)));
    assert(SUCCEEDED(copy->LockRect(&locked, nullptr, D3DLOCK_READONLY)));
    const auto* row = reinterpret_cast<const DWORD*>(static_cast<BYTE*>(locked.pBits) + 18 * locked.Pitch);
    for (int x = 245; x < 395; ++x) assert((row[x] & 0x00ffffff) == 0x404040);
    copy->UnlockRect();
    assert(DrawPresentedOsd(device, "MOUSE  0.95"));
    copy->Release();
    offscreen->Release();
    target->Release();
    device->Release();
    d3d->Release();
    DestroyWindow(window);
    printf("PASS: startup OSD before camera, back-buffer readback (%u text pixels, %u background pixels), timeout and graphics state restored.\n",
           foreground, background);
}

void TestHud(BYTE* image) {
    assert(Ultrawide(3440, 1440));
    assert(!Ultrawide(1920, 1080) && !Ultrawide(2560, 1440));
    StatusLayout status{{
        {0.163429f, 1.076076f, 0.490286f, 1.244872f},
        {0.224715f, 1.276522f, 0.429000f, 1.329270f},
        {0.163429f, 1.265972f, 0.490286f, 1.424218f},
        {0.163429f, 1.339820f, 0.490286f, 1.424218f},
        {0.163429f, 0.685735f, 0.490286f, 1.054900f},
        {0.163429f, 0.221545f, 0.490286f, 0.686000f},
        {0.163429f, 0.234500f, 0.490286f, 1.055000f},
        {0.2f, 0.02f, 0.6f, 0.12f},
        {0.2f, 0.02f, 0.6f, 0.12f},
        {0.2f, 0.02f, 0.6f, 0.12f},
        {0.4f, 0.08f, 0.6f, 0.13f}
    }};
    const auto source = status;
    const HudViewport cropped{0, 0, 1065, 96};
    auto panel = cropped;
    assert(FitStatusBoxes(status, panel, 3440, 1440));
    assert(panel.width > cropped.width);
    const float scale = 2560.0f / 3440.0f;
    for (size_t i = 0; i < status.size(); ++i) {
        assert(status[i].top == source[i].top && status[i].bottom == source[i].bottom);
        assert(status[i].left < status[i].right && status[i].right < 1.0f);
        assert(std::abs(status[i].left * panel.width - source[i].left * cropped.width * scale) < 0.01f);
    }
    assert(!FitStatusBoxes(status, panel, 3440, 1440));
    for (const float width : {3440.0f, 5120.0f}) {
        const auto radar = RadarBounds(width, 1440.0f);
        const auto clock = TimerBounds(width, 1440.0f, radar.x);
        assert(radar.x + radar.width < 1.0f && radar.y + radar.height < 1.0f);
        assert(std::abs(radar.width * width - radar.height * 1440.0f) < 0.01f);
        assert(clock.x > 0 && clock.x + clock.width < radar.x && clock.y + clock.height < 1.0f);
    }
    auto** slot = reinterpret_cast<void**>(image + 0x289898);
    assert(reinterpret_cast<uintptr_t>(*slot) == 0x5ab390);
    auto** healthSlot = reinterpret_cast<void**>(image + 0x2724c0);
    const auto nativeHealthDraw = *healthSlot;
    assert(InstallUltrawideHud(image));
    assert(*reinterpret_cast<void**>(image + 0x289898) == reinterpret_cast<void*>(&DrawFittedPlayerHud));
    assert(*healthSlot == nativeHealthDraw);
    assert(Destination<decltype(&ReflowCameraHud)>(image + 0x197515) == &ReflowCameraHud);
    assert(Destination<decltype(&ReflowCameraHud)>(image + 0x1a40f9) == &ReflowCameraHud);
    assert(!InstallUltrawideHud(image));
    alignas(void*) BYTE video[0x14]{};
    *gameVideo = video;
    *reinterpret_cast<int*>(video + 0x10) = 3440;
    *reinterpret_cast<int*>(video + 0x0c) = 1440;
    alignas(void*) BYTE camera[0x618]{};
    const HudViewport viewport{0, 0, 3440, 1440};
    std::memcpy(camera + 0x84, &viewport, sizeof(viewport));
    const HudRect normalized{0, 0, 1, 1};
    std::memcpy(camera + 0xc4, &normalized, sizeof(normalized));
    alignas(void*) BYTE radarPanel[0x1c4]{};
    alignas(void*) BYTE clockPanel[0x1c4]{};
    alignas(void*) BYTE squadPanel[0x1c4]{};
    alignas(void*) BYTE supportCounter[0x1c4]{};
    std::array<void*, 22> fieldTable{};
    fieldTable[0x50 / sizeof(void*)] = image + 0xce40;
    fieldTable[0x54 / sizeof(void*)] = image + 0xd010;
    for (auto* child : {radarPanel, clockPanel, squadPanel, supportCounter}) {
        *reinterpret_cast<void***>(child) = fieldTable.data();
        *reinterpret_cast<BYTE**>(child + 0x70) = camera;
    }
    const HudRect nativeSquad{0.855f, 0.0075f, 0.9925f, 0.1605f};
    const HudRect nativeCounter{0.01f, 0.895f, 0.05f, 0.94f};
    const HudRect nativeSupportIcon{0.01f, 0.8625f, 0.04f, 0.885f};
    std::memcpy(squadPanel + 0xb4, &nativeSquad, sizeof(nativeSquad));
    std::memcpy(supportCounter + 0xb4, &nativeCounter, sizeof(nativeCounter));
    std::memcpy(camera + 0x2dc, &nativeSupportIcon, sizeof(nativeSupportIcon));
    HudViewport radar{};
    HudViewport clock{};
    *reinterpret_cast<BYTE**>(camera + 0x220) = radarPanel;
    *reinterpret_cast<BYTE**>(camera + 0x270) = clockPanel;
    *reinterpret_cast<BYTE**>(camera + 0x248) = squadPanel;
    *reinterpret_cast<BYTE**>(camera + 0x264) = supportCounter;
    *reinterpret_cast<DWORD*>(camera + 0x5e4) = 8;
    initCameraHud = &CaptureHudInit;
    // Exercise the actual x86 layout setter and viewport recalculation
    // from CCF2F.exe, including its argument order and parent coordinates.
    DWORD protection;
    assert(VirtualProtect(image + 0xc000, 0x2000, PAGE_EXECUTE_READ, &protection));
    assert(!ReflowCameraHud(camera, nullptr, 0, 0));
    assert(*reinterpret_cast<float*>(radarPanel + 0x8c) == 0);
    assert(ReflowCameraHud(camera, nullptr, 1, 0));
    std::memcpy(&radar, radarPanel + 0x84, sizeof(radar));
    std::memcpy(&clock, clockPanel + 0x84, sizeof(clock));
    assert(std::abs(radar.width - 228.0f) < 0.01f && std::abs(radar.height - 228.0f) < 0.01f);
    assert(radar.x > 3100 && radar.y > 1150 && clock.x + clock.width < radar.x);
    assert(camera[0x617] == 1 && (*reinterpret_cast<DWORD*>(clockPanel + 0xac) & 2) != 0);
    HudViewport squad{};
    HudViewport counter{};
    HudRect icon{};
    std::memcpy(&squad, squadPanel + ViewportOffset, sizeof(squad));
    std::memcpy(&counter, supportCounter + ViewportOffset, sizeof(counter));
    std::memcpy(&icon, camera + 0x2dc, sizeof(icon));
    assert(std::abs(squad.x - 19.2f) < 1.0f && std::abs(squad.width - 391.68f) < 1.0f);
    assert(std::abs(3440.0f - counter.x - 268.8f) < 1.0f);
    assert(std::abs((1.0f - icon.right) * 3440 - 294.4f) < 0.01f);
    alignas(void*) BYTE hud[0x290]{};
    std::memcpy(hud + 0x84, &cropped, sizeof(cropped));
    for (size_t i = 0; i < StatusBoxes.size(); ++i) std::memcpy(hud + StatusBoxes[i], &source[i], sizeof(HudRect));
    alignas(void*) BYTE health[0x160]{};
    *reinterpret_cast<BYTE**>(hud + PlayerHealthPanel) = health;
    const HudViewport baseline{240, 83, 525, 23};
    std::memcpy(health + 0x84, &baseline, sizeof(baseline));
    drawPlayerHud = &CaptureHudDraw;
    assert(DrawFittedPlayerHud(hud, nullptr) == 1);
    const float statusLeft = observedViewport.x + observedStatus[WeaponBackdropIndex].left * observedViewport.width;
    assert(!PlayerHudNeedsReflow(observedStatus));
    assert(std::abs(observedHealth.x - statusLeft) < 0.01f);
    assert(std::abs(observedHealth.width - 390.7f) < 0.1f);
    assert(observedHealth.y == baseline.y && observedHealth.height == baseline.height);
    assert(std::memcmp(health + 0x84, &baseline, sizeof(baseline)) == 0);
    assert(std::memcmp(hud + ViewportOffset, &cropped, sizeof(cropped)) == 0);
    const auto restored = ReadStatusLayout(hud);
    assert(std::memcmp(restored.data(), source.data(), sizeof(source)) == 0);
    *reinterpret_cast<int*>(video + 0x10) = 2560;
    assert(DrawFittedPlayerHud(hud, nullptr) == 1);
    assert(std::memcmp(&observedHealth, &baseline, sizeof(baseline)) == 0);
    printf("PASS: weapons and health share x=%.1f; squad and support counters scaled; radar %.0fx%.0f; timer %.0fx%.0f.\n",
           statusLeft, radar.width, radar.height, clock.width, clock.height);
}
}

int wmain(int argc, wchar_t** argv) {
    assert(argc == 3);
    FILE* file = _wfopen(argv[1], L"rb");
    assert(file);
    auto* image = static_cast<BYTE*>(VirtualAlloc(reinterpret_cast<void*>(0x400000), 0x3bf000,
                                                  MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!image) {
        fprintf(stderr, "Could not reserve the game image at 0x00400000 (Win32 error %lu).\n", GetLastError());
        fclose(file);
        return 1;
    }
    assert(fread(image, 1, 0x2c8000, file) == 0x2c8000);
    fclose(file);
    assert(SupportedImage(image));
    DWORD old;
    assert(VirtualProtect(image + 0x73000, 0x1000, PAGE_EXECUTE_READ, &old));
    assert(VirtualProtect(image + 0x88000, 0x1000, PAGE_EXECUTE_READ, &old));
    assert(VirtualProtect(image + 0x121000, 0x2000, PAGE_EXECUTE_READ, &old));
    assert(VirtualProtect(image + 0x1a4000, 0x1000, PAGE_EXECUTE_READ, &old));
    assert(VirtualProtect(image + 0x1a5000, 0x1000, PAGE_EXECUTE_READ, &old));
    Settings neutral{0.0f, 0.0f, 1.0f, 1.0f};
    neutral.hotkeys.startupDurationMs = 0;
    assert(Apply(image, neutral));
    assert(image[0x1a4dbe] == 0x8b);
    assert(Destination<DispatchMouse>(image + 0x73375) == reinterpret_cast<DispatchMouse>(image + 0x72f00));
    Settings settings{80.0f, 30.0f, 1.25f, 0.5f};
    settings.hotkeys.camera = {VK_F7, VK_F8};
    settings.hotkeys.mouse = {VK_F9, VK_F10};
    settings.hotkeys.saveFov = false;
    settings.hotkeys.saveMouse = false;
    assert(Apply(image, settings));
    updateCamera = &CaptureCamera;
    using CameraHook = void (__fastcall *)(BYTE*, void*);
    alignas(float) BYTE camera[0x612]{};
    const float vanillaAngle = 50;
    std::memcpy(camera + 0x5c8, &vanillaAngle, sizeof(vanillaAngle));
    for (DWORD rva : {0x121bc9UL, 0x121ff2UL, 0x122041UL, 0x1a59c7UL}) {
        Destination<CameraHook>(image + rva)(camera, nullptr);
        assert(std::abs(observedCamera - 64.366f) < 0.01f);
        assert(std::memcmp(camera + 0x5c8, &vanillaAngle, sizeof(vanillaAngle)) == 0);
    }
    assert(originalVertical.load() == vanillaAngle);
    for (DWORD rva : {0x15034cUL, 0x150adeUL, 0x16b82eUL, 0x19db51UL}) {
        assert(Destination<decltype(&PresentWithControls)>(image + rva) == &PresentWithControls);
        assert(image[rva] == (rva == 0x16b82e ? 0xe9 : 0xe8));
    }
    const DWORD now = GetTickCount();
    assert(controls.camera.Poll(false, true) == 1);
    assert(controls.camera.Poll(false, true) == 0);
    assert(controls.camera.Poll(false, false) == 0);
    assert(controls.camera.Poll(true, false) == -1);
    assert(controls.camera.Poll(true, true) == 0);
    ChangeFov(1, now);
    assert(baseFov == 81.0f && std::strcmp(osdText, "FOV 4:3  81.0") == 0);
    Destination<CameraHook>(image + 0x1a59c7)(camera, nullptr);
    assert(std::abs(observedCamera - ToVertical(81.0f)) < 0.01f);
    cameraVertical = 0.0f;
    baseFov = 0.0f;
    Destination<CameraHook>(image + 0x1a59c7)(camera, nullptr);
    assert(observedCamera == 50.0f);
    ChangeFov(1, now);
    assert(std::abs(baseFov - (ToHorizontalAtFourThree(vanillaAngle) + 1.0f)) < 0.01f);
    for (DWORD rva : {0x1a4d23UL, 0x1a4d85UL}) {
        const auto angle = Destination<float(*)()>(image + rva);
        assert(std::abs(angle() - 22.725f) < 0.01f);
        assert(image[rva + 5] == 0x51);
    }
    dispatchMouse = reinterpret_cast<DispatchMouse>(&Capture);
    using MouseHook = void (__fastcall *)(Input*, void*, int, float, int);
    Input input{};
    Destination<MouseHook>(image + 0x73375)(&input, nullptr, 8, 2.0f, 1);
    assert(input.axis == 8 && input.delta == 2.5f && input.active == 1);
    Destination<MouseHook>(image + 0x733a4)(&input, nullptr, 9, -2.0f, 1);
    assert(input.axis == 9 && input.delta == -1.0f && input.active == 1);
    ChangeSensitivity(1, now);
    assert(std::strcmp(osdText, "MOUSE  1.05") == 0);
    Destination<MouseHook>(image + 0x73375)(&input, nullptr, 8, 2.0f, 1);
    assert(std::abs(input.delta - 2.625f) < 0.001f);
    Destination<MouseHook>(image + 0x733a4)(&input, nullptr, 9, -2.0f, 1);
    assert(std::abs(input.delta + 1.05f) < 0.001f);
    ChangeSensitivity(-1, now);
    assert(std::abs(mouseFactor.load() - 1.0f) < 0.001f);
    for (const char* expected : {"MOUSE  0.95", "MOUSE  0.90", "MOUSE  0.85"}) {
        ChangeSensitivity(-1, now);
        assert(std::strcmp(osdText, expected) == 0);
    }
    for (const char* expected : {"MOUSE  0.90", "MOUSE  0.95", "MOUSE  1.00"}) {
        ChangeSensitivity(1, now);
        assert(std::strcmp(osdText, expected) == 0);
    }
    SetMouseFactor(0.1978446f);
    assert(std::abs(mouseFactor.load() - 0.20f) < 0.00001f);
    SetMouseFactor(100.0f);
    assert(std::abs(mouseX * mouseFactor.load() - MaxMouse) < 0.00001f);
    SetMouseFactor(0.0f);
    assert(std::abs(mouseFactor.load() - 0.05f) < 0.00001f && mouseY * mouseFactor.load() >= MinMouse);
    ChangeSensitivity(-1, now);
    assert(std::abs(mouseFactor.load() - 0.05f) < 0.00001f);
    MEMORY_BASIC_INFORMATION memory{};
    assert(VirtualQuery(image + 0x1a4000, &memory, sizeof(memory)));
    assert(memory.Protect == PAGE_EXECUTE_READ);
    assert(VirtualQuery(image + 0x73000, &memory, sizeof(memory)));
    assert(memory.Protect == PAGE_EXECUTE_READ);
    assert(!Apply(image, {70.0f, 20.0f, 1.5f, 1.5f}));
    TestHud(image);
    VirtualFree(image, 0, MEM_RELEASE);
    puts("PASS: executable signatures, camera hooks, ADS, key edges, live FOV/sensitivity and range guards.");
    assert(wcslen(argv[2]) < MAX_PATH);
    wcscpy(iniPath, argv[2]);
    controls = ReadControls();
    assert(controls.camera.decrease == VK_F13 && controls.camera.increase == VK_OEM_COMMA);
    assert(controls.mouse.decrease == VK_OEM_PERIOD && controls.mouse.increase == 0);
    assert(controls.fovStep == 2.5f && controls.durationMs == 1500);
    assert(controls.mouseStepHundredths == 5);
    baseFov = 80.0f;
    mouseFactor = 1.0f;
    ChangeFov(1, now);
    ChangeSensitivity(1, now);
    assert(ReadSetting(L"FOV", L"BaseFOV", -1.0f, MinFov, MaxFov) == 82.5f);
    wchar_t saved[16]{};
    GetPrivateProfileStringW(L"Mouse", L"SensitivityMultiplier", L"", saved, 16, iniPath);
    assert(std::wcscmp(saved, L"1.05") == 0);
    assert(WritePrivateProfileStringW(L"Mouse", L"Step", L"0.03", iniPath));
    controls = ReadControls();
    assert(controls.mouseStepHundredths == 3);
    SetMouseFactor(1.0f);
    ChangeSensitivity(-1, now);
    assert(std::strcmp(osdText, "MOUSE  0.97") == 0);
    puts("PASS: configured key names and virtual-key code, custom step, OSD duration and saved values.");
    TestGraphics();
    return 0;
}

