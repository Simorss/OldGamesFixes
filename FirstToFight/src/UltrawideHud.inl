struct HudRect {
    float top;
    float left;
    float bottom;
    float right;
};

struct HudViewport {
    float x;
    float y;
    float width;
    float height;
};

using DrawPlayerHud = int (__attribute__((thiscall)) *)(BYTE*);
using InitCameraHud = bool (__attribute__((thiscall)) *)(BYTE*, int, int);
using SetHudBounds = void (__attribute__((thiscall)) *)(BYTE*, float, float, float, float);
using SetHudVisible = void (__attribute__((thiscall)) *)(BYTE*, int);
DrawPlayerHud drawPlayerHud;
InitCameraHud initCameraHud;
SetHudBounds setHudBounds;
BYTE** gameVideo;

// Fire mode, first aid, ammunition, weapon name and backdrop, then stance and badges.
constexpr std::array<size_t, 11> StatusBoxes{
    0x210, 0x240, 0x250, 0x260, 0x200, 0x270, 0x280, 0x1d0, 0x1e0, 0x1f0, 0x230
};
constexpr size_t WeaponBackdropIndex = 6;
constexpr size_t PlayerHealthPanel = 0x190;
constexpr size_t ViewportOffset = 0x84;
using StatusLayout = std::array<HudRect, StatusBoxes.size()>;

bool Ultrawide(int width, int height) {
    return width > 0 && height > 0 && static_cast<int64_t>(width) * 9 > static_cast<int64_t>(height) * 16;
}

float ReferenceHudScale(int width, int height) {
    return Ultrawide(width, height) ? (static_cast<float>(height) * 16.0f / 9.0f) / width : 1.0f;
}

bool PlayerHudNeedsReflow(const StatusLayout& boxes) {
    return boxes[0].right > 1.0f || boxes[1].right > 1.0f || boxes[2].right > 1.0f || boxes[3].left >= 1.0f;
}

StatusLayout ReadStatusLayout(const BYTE* hud) {
    StatusLayout boxes{};
    for (size_t i = 0; i < StatusBoxes.size(); ++i) {
        std::memcpy(&boxes[i], hud + StatusBoxes[i], sizeof(HudRect));
    }
    return boxes;
}

bool FitStatusBoxes(StatusLayout& boxes, HudViewport& panel, int width, int height) {
    if (!Ultrawide(width, height) || !PlayerHudNeedsReflow(boxes)) return false;
    if (!std::isfinite(panel.width) || !std::isfinite(panel.x) || panel.width <= 0 ||
        panel.x < 0 || panel.width > width - panel.x) return false;
    float rightmost = 1.0f;
    for (const auto& box : boxes) {
        if (!std::isfinite(box.left) || !std::isfinite(box.right) || box.left < 0 || box.right < box.left) return false;
        rightmost = (std::max)(rightmost, box.right);
    }
    // Measure the row at its 16:9 pixel scale, then widen the local viewport
    // enough to contain the row. Normalize to the new viewport only at draw time.
    const float desiredWidth = panel.width * ReferenceHudScale(width, height);
    const float availableWidth = std::floor(width - panel.x);
    const float targetWidth = std::ceil(desiredWidth * rightmost) + 2.0f;
    if (targetWidth > availableWidth) return false;
    panel.width = (std::max)(panel.width, targetWidth);
    const float scale = desiredWidth / panel.width;
    for (auto& box : boxes) {
        box.left *= scale;
        box.right *= scale;
    }
    return true;
}

int __fastcall DrawFittedPlayerHud(BYTE* hud, void*) {
    const BYTE* video = *gameVideo;
    if (!video) return drawPlayerHud(hud);
    const int width = *reinterpret_cast<const int*>(video + 0x10);
    const int height = *reinterpret_cast<const int*>(video + 0x0c);
    if (!Ultrawide(width, height)) return drawPlayerHud(hud);
    const auto original = ReadStatusLayout(hud);
    auto adjusted = original;
    HudViewport previousViewport{};
    std::memcpy(&previousViewport, hud + ViewportOffset, sizeof(previousViewport));
    auto viewport = previousViewport;
    if (!FitStatusBoxes(adjusted, viewport, width, height)) return drawPlayerHud(hud);
    auto* health = *reinterpret_cast<BYTE**>(hud + PlayerHealthPanel);
    HudViewport previousHealth{};
    HudViewport alignedHealth{};
    if (health) {
        std::memcpy(&previousHealth, health + ViewportOffset, sizeof(previousHealth));
        alignedHealth = previousHealth;
        // The native HUD draws the health child before returning from this call.
        // Transform its viewport together with the weapon backdrop.
        alignedHealth.x = viewport.x + adjusted[WeaponBackdropIndex].left * viewport.width;
        alignedHealth.width *= ReferenceHudScale(width, height);
        std::memcpy(health + ViewportOffset, &alignedHealth, sizeof(alignedHealth));
    }
    std::memcpy(hud + ViewportOffset, &viewport, sizeof(viewport));
    for (size_t i = 0; i < StatusBoxes.size(); ++i) {
        std::memcpy(hud + StatusBoxes[i], &adjusted[i], sizeof(HudRect));
    }
    const int drawn = drawPlayerHud(hud);
    std::memcpy(hud + ViewportOffset, &previousViewport, sizeof(previousViewport));
    for (size_t i = 0; i < StatusBoxes.size(); ++i) {
        std::memcpy(hud + StatusBoxes[i], &original[i], sizeof(HudRect));
    }
    if (health) std::memcpy(health + ViewportOffset, &previousHealth, sizeof(previousHealth));
    static bool logged = false;
    if (drawn && health && !logged) {
        char buffer[160];
        snprintf(buffer, sizeof(buffer),
                 "Ultrawide HUD: weapon row and health aligned at x=%.1f, health width=%.1f.\n",
                 alignedHealth.x, alignedHealth.width);
        Log(buffer);
        logged = true;
    }
    return drawn;
}

HudViewport RadarBounds(float width, float height) {
    // Keep the game's 76-pixel radar and 5/4-pixel insets, scaled from
    // its 640x480 reference. Use the same physical size on both axes.
    const float size = std::round(height * (76.0f / 480.0f));
    const float insetX = std::round(height * (5.0f / 360.0f));
    const float insetY = std::round(height * (4.0f / 480.0f));
    return {(width - insetX - size) / width, (height - insetY - size) / height, size / width, size / height};
}

HudViewport TimerBounds(float width, float height, float radarLeft) {
    const float timerWidth = (height / width) * (65.0f / 480.0f);
    const float right = radarLeft - (height / width) * (7.0f / 480.0f);
    return {right - timerWidth, 1.0f - 28.0f / 480.0f, timerWidth, 24.0f / 480.0f};
}

void ScaleHudChild(BYTE* child, float scale, float anchor) {
    if (!child) return;
    // The four stored values are the bounds relative to the parent viewport.
    HudRect box{};
    std::memcpy(&box, child + 0xb4, sizeof(box));
    const float left = anchor + (box.left - anchor) * scale;
    setHudBounds(child, left, box.top, (box.right - box.left) * scale, box.bottom - box.top);
}

bool __fastcall ReflowCameraHud(BYTE* camera, void*, int showTeam, int player) {
    if (!initCameraHud(camera, showTeam, player)) return false;
    const BYTE* video = *gameVideo;
    if (!video) return true;
    const int width = *reinterpret_cast<const int*>(video + 0x10);
    const int height = *reinterpret_cast<const int*>(video + 0x0c);
    if (!Ultrawide(width, height)) return true;
    HudViewport cameraViewport{};
    std::memcpy(&cameraViewport, camera + 0x84, sizeof(cameraViewport));
    // Leave the native split-screen and inset viewports to the game.
    if (cameraViewport.width < width * 0.95f || cameraViewport.height < height * 0.95f) return true;
    const float scale = ReferenceHudScale(width, height);
    for (size_t offset : {0x248, 0x24c, 0x250}) {
        ScaleHudChild(*reinterpret_cast<BYTE**>(camera + offset), scale, 0.0f);
    }
    // Match the top-right support icons and their counters using the right screen edge.
    for (size_t offset : {0x2dc, 0x2ec, 0x2fc}) {
        auto* box = reinterpret_cast<HudRect*>(camera + offset);
        box->left = 1.0f - (1.0f - box->left) * scale;
        box->right = 1.0f - (1.0f - box->right) * scale;
    }
    for (size_t offset : {0x264, 0x28c}) {
        ScaleHudChild(*reinterpret_cast<BYTE**>(camera + offset), scale, 1.0f);
    }
    const auto radar = RadarBounds(cameraViewport.width, cameraViewport.height);
    const auto clock = TimerBounds(cameraViewport.width, cameraViewport.height, radar.x);
    auto* radarPanel = *reinterpret_cast<BYTE**>(camera + 0x220);
    auto* clockPanel = *reinterpret_cast<BYTE**>(camera + 0x270);
    if (radarPanel) setHudBounds(radarPanel, radar.x, radar.y, radar.width, radar.height);
    if (clockPanel) {
        setHudBounds(clockPanel, clock.x, clock.y, clock.width, clock.height);
        // Use the native elapsed-time update and the same HUD visibility bit as the radar.
        camera[0x617] = 1;
        const auto* clockTable = *reinterpret_cast<void***>(clockPanel);
        const auto setVisible = reinterpret_cast<SetHudVisible>(clockTable[0x50 / sizeof(void*)]);
        setVisible(clockPanel, (*reinterpret_cast<const DWORD*>(camera + 0x5e4) & 8) != 0);
    }
    if (radarPanel || clockPanel) {
        HudViewport appliedRadar{};
        HudViewport appliedTimer{};
        if (radarPanel) std::memcpy(&appliedRadar, radarPanel + 0x84, sizeof(appliedRadar));
        if (clockPanel) std::memcpy(&appliedTimer, clockPanel + 0x84, sizeof(appliedTimer));
        char buffer[192];
        snprintf(buffer, sizeof(buffer),
                 "Ultrawide HUD: %dx%d radar=%.0f,%.0f %.0fx%.0f mission timer=%.0f,%.0f %.0fx%.0f.\n",
                 width, height, appliedRadar.x, appliedRadar.y, appliedRadar.width, appliedRadar.height,
                 appliedTimer.x, appliedTimer.y, appliedTimer.width, appliedTimer.height);
        Log(buffer);
    }
    return true;
}

bool InstallUltrawideHud(BYTE* image) {
    constexpr DWORD PanelSlot = 0x289898;
    constexpr DWORD CameraCalls[]{0x197515, 0x1a40f9};
    constexpr BYTE ExpectedCalls[][5]{{0xe8, 0x46, 0xb6, 0x00, 0x00}, {0xe8, 0x62, 0xea, 0xff, 0xff}};
    auto** slot = reinterpret_cast<void**>(image + PanelSlot);
    if (*slot != image + 0x1ab390) return false;
    for (size_t i = 0; i < std::size(CameraCalls); ++i) {
        if (std::memcmp(image + CameraCalls[i], ExpectedCalls[i], 5) != 0) return false;
    }
    struct Region { DWORD offset, protection; };
    Region pages[]{{PanelSlot & ~0xfffU, 0},
                   {CameraCalls[0] & ~0xfffU, 0}, {CameraCalls[1] & ~0xfffU, 0}};
    size_t writable = 0;
    for (auto& page : pages) {
        if (!VirtualProtect(image + page.offset, 0x1000, PAGE_EXECUTE_READWRITE, &page.protection)) break;
        ++writable;
    }
    const bool ready = writable == std::size(pages);
    if (ready) {
        gameVideo = reinterpret_cast<BYTE**>(image + 0x33e288);
        drawPlayerHud = reinterpret_cast<DrawPlayerHud>(*slot);
        initCameraHud = reinterpret_cast<InitCameraHud>(image + 0x1a2b60);
        setHudBounds = reinterpret_cast<SetHudBounds>(image + 0xcb00);
        *slot = reinterpret_cast<void*>(&DrawFittedPlayerHud);
        for (auto rva : CameraCalls) {
            const auto displacement = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&ReflowCameraHud) -
                                                           reinterpret_cast<uintptr_t>(image + rva + 5));
            std::memcpy(image + rva + 1, &displacement, sizeof(displacement));
            FlushInstructionCache(GetCurrentProcess(), image + rva, 5);
        }
    }
    for (size_t i = 0; i < writable; ++i) {
        DWORD ignored;
        VirtualProtect(image + pages[i].offset, 0x1000, pages[i].protection, &ignored);
    }
    return ready;
}

