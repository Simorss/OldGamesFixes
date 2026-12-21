int ReadKey(const wchar_t* name, int fallback) {
    wchar_t value[32] = {};
    if (!GetPrivateProfileStringW(L"Keys", name, L"", value, 32, iniPath)) return fallback;
    if (_wcsicmp(value, L"None") == 0) return 0;
    if (_wcsicmp(value, L"Comma") == 0) return VK_OEM_COMMA;
    if (_wcsicmp(value, L"Period") == 0) return VK_OEM_PERIOD;
    wchar_t* end;
    if ((value[0] == L'F' || value[0] == L'f') && value[1] >= L'1' && value[1] <= L'9') {
        const long number = wcstol(value + 1, &end, 10);
        if (!*end && number >= 1 && number <= 24) return VK_F1 + static_cast<int>(number) - 1;
    }
    if (value[0] < L'0' || value[0] > L'9') return fallback;
    const int base = value[0] == L'0' && (value[1] == L'x' || value[1] == L'X') ? 16 : 10;
    const long number = wcstol(value, &end, base);
    if (!*end && number >= 0 && number <= 254) return static_cast<int>(number);
    return fallback;
}

Controls ReadControls() {
    Controls result;
    constexpr std::array<int, 4> defaults{VK_F7, VK_F8, VK_F9, VK_F10};
    std::array<int, 4> keys{
        ReadKey(L"FOVDecrease", defaults[0]), ReadKey(L"FOVIncrease", defaults[1]),
        ReadKey(L"MouseDecrease", defaults[2]), ReadKey(L"MouseIncrease", defaults[3])
    };
    for (size_t i = 0; i < keys.size(); ++i) {
        if (keys[i] && std::find(keys.begin(), keys.begin() + i, keys[i]) != keys.begin() + i) {
            Log("Duplicate keys in [Keys]. Using F7 through F10.\n");
            keys = defaults;
            break;
        }
    }
    result.camera = {keys[0], keys[1]};
    result.mouse = {keys[2], keys[3]};
    result.fovStep = ReadSetting(L"FOV", L"Step", 1.0f, 0.1f, 10.0f);
    result.mouseStepHundredths = std::lround(100.0f * ReadSetting(L"Mouse", L"Step", 0.05f, 0.01f, 0.50f));
    result.saveFov = GetPrivateProfileIntW(L"FOV", L"SaveFOV", 1, iniPath) != 0;
    result.saveMouse = GetPrivateProfileIntW(L"Mouse", L"SaveSensitivity", 1, iniPath) != 0;
    result.durationMs = static_cast<DWORD>(ReadSetting(L"OSD", L"DurationMs", 2200.0f, 0.0f, 10000.0f));
    result.startupDurationMs =
        static_cast<DWORD>(ReadSetting(L"OSD", L"StartupDurationMs", result.durationMs ? 4000.0f : 0.0f, 0.0f, 15000.0f));
    return result;
}

void SaveValue(const wchar_t* section, const wchar_t* name, float value, int decimals = 7) {
    wchar_t text[32];
    swprintf(text, 32, L"%.*f", decimals, value);
    if (!WritePrivateProfileStringW(section, name, text, iniPath)) Log("Could not save setting to INI.\n");
}

void SetMouseFactor(float desired) {
    const double minimum = static_cast<double>(MinMouse) / (std::min)(mouseX, mouseY);
    const double maximum = static_cast<double>(MaxMouse) / (std::max)(mouseX, mouseY);
    const int step = controls.mouseStepHundredths;
    // Keep every available value on the same grid through 1.00, including at the limits.
    const long first = static_cast<long>(std::ceil((minimum * 100.0 - 100.0) / step));
    const long last = static_cast<long>(std::floor((maximum * 100.0 - 100.0) / step));
    const long requested = std::lround((desired * 100.0 - 100.0) / step);
    const long tick = std::clamp(requested, first, last);
    mouseFactor.store((100 + tick * step) / 100.0f, std::memory_order_relaxed);
}

void ChangeFov(int direction, DWORD now) {
    const float previous = baseFov;
    const float start = previous > 0.0f ? previous : ToHorizontalAtFourThree(originalVertical.load());
    baseFov = std::clamp(start + direction * controls.fovStep, MinFov, MaxFov);
    cameraVertical.store(ToVertical(baseFov), std::memory_order_relaxed);
    if (controls.saveFov && baseFov != previous) SaveValue(L"FOV", L"BaseFOV", baseFov);
    snprintf(osdText, sizeof(osdText), "FOV 4:3  %.1f", baseFov);
    if (baseFov != previous) { Log(osdText); Log("\n"); }
    osdStart = now;
}

void ChangeSensitivity(int direction, DWORD now) {
    const float previous = mouseFactor.load(std::memory_order_relaxed);
    SetMouseFactor(previous + direction * (controls.mouseStepHundredths / 100.0f));
    const float updated = mouseFactor.load(std::memory_order_relaxed);
    if (controls.saveMouse && updated != previous) SaveValue(L"Mouse", L"SensitivityMultiplier", updated, 2);
    snprintf(osdText, sizeof(osdText), "MOUSE  %.2f", updated);
    if (updated != previous) { Log(osdText); Log("\n"); }
    osdStart = now;
}

bool KeyDown(int key) {
    return key && (GetAsyncKeyState(key) & 0x8000);
}

void PollControls(DWORD now, bool active) {
    const int camera = controls.camera.Poll(KeyDown(controls.camera.decrease), KeyDown(controls.camera.increase));
    const int mouse = controls.mouse.Poll(KeyDown(controls.mouse.decrease), KeyDown(controls.mouse.increase));
    if (active && !KeyDown(VK_CONTROL) && !KeyDown(VK_MENU) && !KeyDown(VK_SHIFT)) {
        if (camera) ChangeFov(camera, now);
        if (mouse) ChangeSensitivity(mouse, now);
    }
}

// 5x7 bitmap font, adapted from the renderer in The Regiment fix.
const BYTE* Glyph(char character) {
    static constexpr BYTE digits[][7] = {
        {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31},
        {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
        {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14},
        {14,17,17,15,1,1,14}
    };
    static constexpr BYTE letters[][7] = {
        {31,16,16,30,16,16,16}, {14,17,17,17,17,17,14}, {17,17,17,17,17,10,4},
        {17,27,21,21,17,17,17}, {17,17,17,17,17,17,14}, {15,16,16,14,1,1,30},
        {31,16,16,30,16,16,31}, {17,17,10,4,10,17,17}, {17,17,10,4,4,4,4},
        {14,4,4,4,4,4,14}, {17,25,21,19,17,17,17}, {14,17,16,23,17,17,15},
        {0,4,4,0,4,4,0}, {0,0,0,0,0,6,6}, {0,0,0,0,0,0,0}
    };
    if (character >= '0' && character <= '9') return digits[character - '0'];
    static constexpr char alphabet[] = "FOVMUSEXYING:.";
    static_assert(sizeof(alphabet) == std::size(letters));
    const char* position = strchr(alphabet, character);
    return letters[position && character ? position - alphabet : std::size(letters) - 1];
}

struct Vertex { float x, y, z, rhw; D3DCOLOR color; };

void Rectangle(Vertex*& next, float x, float y, float width, float height, D3DCOLOR color) {
    x -= 0.5f;
    y -= 0.5f;
    const Vertex a{x, y, 0, 1, color};
    const Vertex b{x + width, y, 0, 1, color};
    const Vertex c{x + width, y + height, 0, 1, color};
    const Vertex d{x, y + height, 0, 1, color};
    for (const Vertex& vertex : {a, b, c, a, c, d}) *next++ = vertex;
}

bool DrawOsd(IDirect3DDevice9* device, const char* text) {
    D3DVIEWPORT9 viewport{};
    if (FAILED(device->GetViewport(&viewport))) return false;
    constexpr size_t maxCharacters = sizeof(osdText) - 1;
    const auto length = (std::min)(strlen(text), maxCharacters);
    const float scale = std::clamp(viewport.Height / 480.0f, 1.0f, 3.0f);
    const float padding = 6 * scale;
    const float width = length * 6 * scale;
    const float x = viewport.X + (viewport.Width - width) / 2;
    const float y = viewport.Y + 18 * scale;
    static std::array<Vertex, 6 * (1 + 35 * maxCharacters)> vertices;
    auto* next = vertices.data();
    Rectangle(next, x - padding, y - padding, width + 2 * padding, 7 * scale + 2 * padding, 0xd0181c22);
    for (size_t i = 0; i < length; ++i) {
        const auto* glyph = Glyph(text[i]);
        for (int row = 0; row < 7; ++row) {
            for (int column = 0; column < 5; ++column) {
                if (!(glyph[row] & (1 << (4 - column)))) continue;
                Rectangle(next, x + (i * 6 + column) * scale, y + row * scale, scale, scale, 0xfff0f0f0);
            }
        }
    }
    IDirect3DStateBlock9* state = nullptr;
    if (FAILED(device->CreateStateBlock(D3DSBT_ALL, &state))) return false;
    bool drawn = false;
    if (SUCCEEDED(state->Capture())) {
        device->SetVertexShader(nullptr);
        device->SetPixelShader(nullptr);
        device->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
        device->SetTexture(0, nullptr);
        device->SetRenderState(D3DRS_ZENABLE, FALSE);
        device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
        device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
        device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
        device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
        device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
        device->SetRenderState(D3DRS_FOGENABLE, FALSE);
        device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        device->SetRenderState(D3DRS_COLORWRITEENABLE, 15);
        device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
        device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
        device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
        device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        const auto triangles = static_cast<UINT>((next - vertices.data()) / 3);
        drawn = SUCCEEDED(device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, triangles, vertices.data(), sizeof(Vertex)));
        state->Apply();
    }
    state->Release();
    return drawn;
}

bool DrawPresentedOsd(IDirect3DDevice9* device, const char* text) {
    IDirect3DSurface9* backBuffer = nullptr;
    if (FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backBuffer))) return false;

    IDirect3DSurface9* current = nullptr;
    D3DSURFACE_DESC desc{};
    D3DVIEWPORT9 previousViewport{};
    if (FAILED(device->GetRenderTarget(0, &current)) ||
        FAILED(backBuffer->GetDesc(&desc)) || FAILED(device->GetViewport(&previousViewport))) {
        if (current) current->Release();
        backBuffer->Release();
        return false;
    }

    IDirect3DSurface9* depth = nullptr;
    std::array<IDirect3DSurface9*, 3> otherTargets{};
    const bool switchTarget = current != backBuffer;
    bool prepared = true;
    if (switchTarget) {
        device->GetDepthStencilSurface(&depth);
        device->SetDepthStencilSurface(nullptr);
        for (size_t i = 0; i < otherTargets.size(); ++i) {
            const DWORD index = static_cast<DWORD>(i + 1);
            if (SUCCEEDED(device->GetRenderTarget(index, &otherTargets[i]))) device->SetRenderTarget(index, nullptr);
        }
        prepared = SUCCEEDED(device->SetRenderTarget(0, backBuffer));
    }

    const D3DVIEWPORT9 fullViewport{0, 0, desc.Width, desc.Height, 0.0f, 1.0f};
    bool drawn = false;
    if (prepared && SUCCEEDED(device->SetViewport(&fullViewport)) && SUCCEEDED(device->BeginScene())) {
        drawn = DrawOsd(device, text);
        drawn = SUCCEEDED(device->EndScene()) && drawn;
    }
    if (switchTarget) {
        device->SetRenderTarget(0, current);
        for (size_t i = 0; i < otherTargets.size(); ++i) {
            if (!otherTargets[i]) continue;
            device->SetRenderTarget(static_cast<DWORD>(i + 1), otherTargets[i]);
            otherTargets[i]->Release();
        }
        device->SetDepthStencilSurface(depth);
        if (depth) depth->Release();
    }
    device->SetViewport(&previousViewport);
    current->Release();
    backBuffer->Release();
    return drawn;
}

void RenderFrameOverlay(IDirect3DDevice9* device, DWORD now, bool active) {
    static bool startupDrawn = false;
    static bool startupFailureLogged = false;
    static DWORD startupSince = 0;
    PollControls(now, active);
    if (!active || !device) return;
    if (osdText[0] && now - osdStart < controls.durationMs) {
        DrawPresentedOsd(device, osdText);
        return;
    }
    if (!controls.startupDurationMs ||
        (startupDrawn && now - startupSince >= controls.startupDurationMs)) return;
    if (DrawPresentedOsd(device, "OGF FIX ON")) {
        if (!startupDrawn) {
            startupDrawn = true;
            startupSince = now;
            Log("Startup OSD drawn on D3D9 back buffer.\n");
        }
    } else if (!startupFailureLogged) {
        startupFailureLogged = true;
        Log("Startup OSD could not draw on this frame. Retrying.\n");
    }
}

HRESULT __fastcall PresentWithControls(BYTE* renderer, void*) {
    const DWORD now = GetTickCount();
    DWORD foregroundProcess = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
    // The engine protects this renderer with a recursive critical section
    // when it is used from multiple threads.
    auto* lock = reinterpret_cast<CRITICAL_SECTION*>(renderer + 0x1158);
    const bool synchronized = renderer[0x1170] != 0;
    if (synchronized) EnterCriticalSection(lock);
    static bool firstFrame = true;
    if (firstFrame) { Log("D3D9 presentation reached.\n"); firstFrame = false; }
    RenderFrameOverlay(*reinterpret_cast<IDirect3DDevice9**>(renderer + 0x1a4), now,
                       foregroundProcess == GetCurrentProcessId());
    const HRESULT result = presentFrame(renderer);
    if (synchronized) LeaveCriticalSection(lock);
    return result;
}

