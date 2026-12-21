#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0600
#include <windows.h>
#include <d3d9.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

namespace {
HMODULE plugin;
wchar_t logPath[MAX_PATH];
wchar_t iniPath[MAX_PATH];
INIT_ONCE initializeOnce = INIT_ONCE_STATIC_INIT;

using DispatchMouse = void (__attribute__((thiscall)) *)(void*, int, float, int);
DispatchMouse dispatchMouse;
using CameraUpdate = void (__attribute__((thiscall)) *)(BYTE*);
CameraUpdate updateCamera;
using FramePresent = HRESULT (__attribute__((thiscall)) *)(BYTE*);
FramePresent presentFrame;
std::atomic<float> mouseFactor{1.0f};
std::atomic<float> cameraVertical{0.0f};
std::atomic<float> originalVertical{50.0f};
float mouseX = 1.0f;
float mouseY = 1.0f;
float adsVertical;

constexpr float MinFov = 30.0f;
constexpr float MaxFov = 115.0f;
constexpr float MinMouse = 0.01f;
constexpr float MaxMouse = 8.0f;

struct KeyPair {
    int decrease;
    int increase;
    bool wasDown = false;
    bool wasUp = false;

    int Poll(bool down, bool up) {
        int direction = 0;
        if (down && !up && !wasDown) direction = -1;
        if (up && !down && !wasUp) direction = 1;
        wasDown = down;
        wasUp = up;
        return direction;
    }

    bool Enabled() const { return decrease || increase; }
};

struct Controls {
    KeyPair camera{0, 0};
    KeyPair mouse{0, 0};
    float fovStep = 1.0f;
    int mouseStepHundredths = 5;
    bool saveFov = true;
    bool saveMouse = true;
    DWORD durationMs = 2200;
    DWORD startupDurationMs = 4000;
};

Controls controls;
float baseFov;
char osdText[48];
DWORD osdStart;

float AimFov() {
    return adsVertical;
}

void __fastcall OverrideCamera(BYTE* camera, void*) {
    auto& angle = *reinterpret_cast<float*>(camera + 0x5c8);
    const float previous = angle;
    const float override = cameraVertical.load(std::memory_order_relaxed);
    if (override > 0) angle = override;
    updateCamera(camera);
    if (override > 0) angle = previous;
}

void __fastcall UpdatePlayingCamera(BYTE* camera, void*) {
    const float angle = *reinterpret_cast<float*>(camera + 0x5c8);
    if (angle > 0.0f && angle < 170.0f) originalVertical.store(angle, std::memory_order_relaxed);
    OverrideCamera(camera, nullptr);
}

void __fastcall ScaleMouseX(void* mouse, void*, int axis, float delta, int active) {
    dispatchMouse(mouse, axis, delta * (mouseX * mouseFactor.load(std::memory_order_relaxed)), active);
}

void __fastcall ScaleMouseY(void* mouse, void*, int axis, float delta, int active) {
    dispatchMouse(mouse, axis, delta * (mouseY * mouseFactor.load(std::memory_order_relaxed)), active);
}

struct Settings {
    float baseFov;
    float adsFov;
    float scaleX;
    float scaleY;
    float sensitivityMultiplier = 1.0f;
    Controls hotkeys{};
};

struct Patch {
    DWORD rva;
    std::array<BYTE, 5> expected;
    std::array<BYTE, 5> replacement;
};

bool ConfigPaths() {
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(plugin, path, MAX_PATH);
    if (!length || length >= MAX_PATH) return false;
    wchar_t* extension = wcsrchr(path, L'.');
    const wchar_t* directoryEnd = wcsrchr(path, L'\\');
    if (!extension || (directoryEnd && extension < directoryEnd) || wcslen(extension) != 4) return false;
    wcscpy(iniPath, path);
    wcscpy(logPath, path);
    wcscpy(iniPath + (extension - path), L".ini");
    wcscpy(logPath + (extension - path), L".log");
    return true;
}

void Log(const char* message) {
    FILE* file = _wfopen(logPath, L"a");
    if (!file) return;
    fputs(message, file);
    fclose(file);
}

float ReadSetting(const wchar_t* section, const wchar_t* key, float fallback, float low, float high,
                  bool allowZero = false) {
    wchar_t value[32] = {};
    const DWORD length = GetPrivateProfileStringW(section, key, L"", value, 32, iniPath);
    if (!length) return fallback;
    if (length == 31) return fallback;
    for (wchar_t& character : value) {
        if (character == L',') character = L'.';
    }
    wchar_t* end;
    const float parsed = wcstof(value, &end);
    if (end == value || *end || !std::isfinite(parsed)) return fallback;
    if (allowZero && parsed == 0.0f) return 0.0f;
    if (parsed < low || parsed > high) return fallback;
    return parsed;
}

float ToVertical(float horizontalAtFourThree) {
    constexpr double degreesPerHalfRadian = 360.0 / 3.14159265358979323846;
    return static_cast<float>(std::atan(0.75 * std::tan(horizontalAtFourThree / degreesPerHalfRadian))
                              * degreesPerHalfRadian);
}

float ToHorizontalAtFourThree(float vertical) {
    constexpr double degreesPerHalfRadian = 360.0 / 3.14159265358979323846;
    return static_cast<float>(std::atan((4.0 / 3.0) * std::tan(vertical / degreesPerHalfRadian))
                              * degreesPerHalfRadian);
}

#include "OnScreen.inl"
#include "UltrawideHud.inl"

bool SupportedImage(const BYTE* image) {
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew != 0x920) return false;
    const auto* pe = reinterpret_cast<const IMAGE_NT_HEADERS32*>(image + dos->e_lfanew);
    return pe->Signature == IMAGE_NT_SIGNATURE &&
        pe->FileHeader.Machine == IMAGE_FILE_MACHINE_I386 &&
        pe->FileHeader.TimeDateStamp == 0x4283ade2 &&
        pe->OptionalHeader.SizeOfImage == 0x3be638;
}

bool Apply(BYTE* image, const Settings& settings) {
    std::array<Patch, 12> patches{};
    size_t count = 0;
    const auto addBranch = [&](DWORD rva, std::array<BYTE, 5> expected, uintptr_t target) {
        Patch patch{rva, expected, {expected[0]}};
        const auto displacement = static_cast<uint32_t>(target - reinterpret_cast<uintptr_t>(image + rva + 5));
        std::memcpy(&patch.replacement[1], &displacement, sizeof(displacement));
        patches[count++] = patch;
    };
    const bool liveControls = settings.hotkeys.camera.Enabled() || settings.hotkeys.mouse.Enabled();
    if (settings.baseFov || settings.hotkeys.camera.Enabled()) {
        // The camera update also blends the default angle with the sighted angle.
        const auto target = reinterpret_cast<uintptr_t>(&OverrideCamera);
        addBranch(0x121bc9, {0xe8, 0x72, 0x2e, 0x08, 0}, target);
        addBranch(0x121ff2, {0xe8, 0x49, 0x2a, 0x08, 0}, target);
        addBranch(0x122041, {0xe8, 0xfa, 0x29, 0x08, 0}, target);
    }
    if (settings.baseFov || settings.hotkeys.camera.Enabled()) {
        addBranch(0x1a59c7, {0xe8, 0x74, 0xf0, 0xff, 0xff}, reinterpret_cast<uintptr_t>(&UpdatePlayingCamera));
    }
    if (settings.adsFov) {
        // Keep the game's zoom transition and replace its sighted endpoint.
        const auto target = reinterpret_cast<uintptr_t>(&AimFov);
        addBranch(0x1a4d23, {0xe8, 0x78, 0xad, 0x04, 0}, target);
        addBranch(0x1a4d85, {0xe8, 0x16, 0xad, 0x04, 0}, target);
    }
    if (settings.scaleX != 1.0f || settings.sensitivityMultiplier != 1.0f || settings.hotkeys.mouse.Enabled()) {
        addBranch(0x73375, {0xe8, 0x86, 0xfb, 0xff, 0xff}, reinterpret_cast<uintptr_t>(&ScaleMouseX));
    }
    if (settings.scaleY != 1.0f || settings.sensitivityMultiplier != 1.0f || settings.hotkeys.mouse.Enabled()) {
        addBranch(0x733a4, {0xe8, 0x57, 0xfb, 0xff, 0xff}, reinterpret_cast<uintptr_t>(&ScaleMouseY));
    }
    if (liveControls || settings.hotkeys.startupDurationMs) {
        const auto target = reinterpret_cast<uintptr_t>(&PresentWithControls);
        addBranch(0x15034c, {0xe8, 0xef, 0x81, 0xf3, 0xff}, target);
        addBranch(0x150ade, {0xe8, 0x5d, 0x7a, 0xf3, 0xff}, target);
        addBranch(0x16b82e, {0xe9, 0x0d, 0xcd, 0xf1, 0xff}, target);
        addBranch(0x19db51, {0xe8, 0xea, 0xa9, 0xee, 0xff}, target);
    }

    for (size_t i = 0; i < count; ++i) {
        const Patch& patch = patches[i];
        if (std::memcmp(image + patch.rva, patch.expected.data(), patch.expected.size()) != 0) return false;
    }
    if (count == 0) return true;

    struct Page { BYTE* address; DWORD protection; };
    std::array<Page, 12> pages{};
    size_t pageCount = 0;
    const auto restorePages = [&] {
        for (size_t i = 0; i < pageCount; ++i) {
            DWORD ignored;
            VirtualProtect(pages[i].address, 0x1000, pages[i].protection, &ignored);
        }
    };
    // Validate and make every affected page writable before changing any code.
    for (size_t i = 0; i < count; ++i) {
        BYTE* address = image + (patches[i].rva & ~0xfffU);
        if (std::any_of(pages.begin(), pages.begin() + pageCount,
                        [&](const Page& page) { return page.address == address; })) continue;
        DWORD previous;
        if (!VirtualProtect(address, 0x1000, PAGE_EXECUTE_READWRITE, &previous)) {
            restorePages();
            return false;
        }
        pages[pageCount++] = {address, previous};
    }
    controls = settings.hotkeys;
    baseFov = settings.baseFov;
    cameraVertical = ToVertical(baseFov);
    adsVertical = ToVertical(settings.adsFov);
    mouseX = settings.scaleX;
    mouseY = settings.scaleY;
    SetMouseFactor(settings.sensitivityMultiplier);
    dispatchMouse = reinterpret_cast<DispatchMouse>(image + 0x72f00);
    updateCamera = reinterpret_cast<CameraUpdate>(image + 0x1a4a40);
    presentFrame = reinterpret_cast<FramePresent>(image + 0x88540);
    for (size_t i = 0; i < count; ++i) {
        const Patch& patch = patches[i];
        std::memcpy(image + patch.rva, patch.replacement.data(), patch.replacement.size());
    }
    for (size_t i = 0; i < pageCount; ++i) {
        FlushInstructionCache(GetCurrentProcess(), pages[i].address, 0x1000);
    }
    restorePages();
    return true;
}

BOOL CALLBACK Initialize(PINIT_ONCE, PVOID, PVOID*) {
    if (!ConfigPaths()) return TRUE;
    const bool enabled = GetPrivateProfileIntW(L"Main", L"Enabled", 1, iniPath) != 0;
    const bool fixHud = GetPrivateProfileIntW(L"HUD", L"FixUltrawide", enabled ? 1 : 0, iniPath) != 0;
    if (!enabled && !fixHud) {
        Log("Disabled by [Main] Enabled=0.\n");
        return TRUE;
    }
    auto* image = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    if (!image || !SupportedImage(image)) {
        Log("Unsupported CCF2F.exe build.\n");
        return TRUE;
    }
    if (fixHud) {
        Log(InstallUltrawideHud(image) ? "0.4.4 ultrawide HUD hooks installed.\n" :
                                       "Ultrawide HUD skipped: expected HUD sites differ or could not be made writable.\n");
    }
    if (!enabled) return TRUE;
    const Settings settings{
        ReadSetting(L"FOV", L"BaseFOV", 80.0f, MinFov, MaxFov, true),
        ReadSetting(L"FOV", L"AimFOV", 0.0f, 10.0f, 90.0f, true),
        ReadSetting(L"Mouse", L"ScaleX", 1.25f, MinMouse, MaxMouse),
        ReadSetting(L"Mouse", L"ScaleY", 1.25f, MinMouse, MaxMouse),
        ReadSetting(L"Mouse", L"SensitivityMultiplier", 1.0f, MinMouse / MaxMouse, MaxMouse / MinMouse),
        ReadControls()
    };
    if (!Apply(image, settings)) {
        Log("Patch sites differ or could not be made writable.\n");
        return TRUE;
    }
    char buffer[160];
    snprintf(buffer, sizeof(buffer), "0.4.4 ready. BaseFOV=%.3f AimFOV=%.3f ScaleX=%.3f ScaleY=%.3f\n",
             settings.baseFov, settings.adsFov, settings.scaleX, settings.scaleY);
    Log(buffer);
    if (controls.camera.Enabled() || controls.mouse.Enabled()) Log("In-game hotkeys installed.\n");
    return TRUE;
}
}

extern "C" __declspec(dllexport) void InitializeASI() {
    InitOnceExecuteOnce(&initializeOnce, Initialize, nullptr, nullptr);
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        plugin = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}

