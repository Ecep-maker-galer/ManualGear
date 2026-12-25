// Manual Gear Shift - GTA SA Android (AML). v0.2 (belum diuji di perangkat)
// Dibangun memakai aml-psdk (lihat build.yml)
#include <mod/amlmod.h>
#include <mod/logger.h>
#include <mod/config.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <plugin-sdk/game_sa/Events.h>
#include <plugin-sdk/game_sa/base/Timer.h>
#include <plugin-sdk/game_sa/engine/RsGlobal.h>
#include <plugin-sdk/game_sa/engine/Sprite2d.h>
#include <plugin-sdk/game_sa/entity/PlayerPed.h>
#include <plugin-sdk/game_sa/entity/Vehicle.h>
#include <plugin-sdk/game_sa/other/HandlingData.h>
#include "mgs_data.h"

MYMODCFG(net.user.manualgear, ManualGearShift, 0.2, User)

struct MgsRGBA { unsigned char r, g, b, a; };

// ---------- Konfigurasi ----------
static bool cShowRPM, cShowSpeed, cAudio, cOverRev, cBrakeFade, cStartAuto;
static int  cTouchDown, cTouchUp;
static float cOverRevSec, cFadeStart, cFadeFull, cEngineBrake, cPitchIdle, cPitchMax;
static float cBtnX, cUpY, cMidY, cDownY, cRadius, cPanelX, cPanelY;

// ---------- Status ----------
struct VState { CVehicle* veh; int model, gear; bool dead; float overrev, heat, rpm; };
static VState states[16];
static CVehicle* curVeh = nullptr;
static int  visibleFrames = 0, nextSlot = 0, fingerMask = 0;
static bool autoMode = false;

static VState* GetState(CVehicle* v)
{
    for (VState& s : states) if (s.veh == v && s.model == v->m_nModelIndex) return &s;
    // Cari slot kosong; kendaraan bermesin rusak diusahakan tidak tertimpa
    int slot = -1;
    for (int i = 0; i < 16; ++i) if (!states[i].veh) { slot = i; break; }
    for (int i = 0; slot < 0 && i < 16; ++i)
    { int k = (nextSlot + i) % 16; if (!states[k].dead) slot = k; }
    if (slot < 0) slot = nextSlot;
    nextSlot = (slot + 1) % 16;
    states[slot] = VState{v, v->m_nModelIndex, 1, false, 0.0f, 0.0f, 0.15f};
    return &states[slot];
}

// Kecepatan maksimum tiap gigi (km/jam), dihitung dari handling.cfg yang aktif (hanya dibaca)
static float TopKmh(CVehicle* v)
{
    float t = v->m_pHandlingData ? v->m_pHandlingData->m_transmissionData.m_fMaxGearVelocity * 180.0f : 0.0f;
    return (t > 20.0f && t < 600.0f) ? t : 150.0f;
}
static float GearTop(float vmax, int gear, int count)
{
    return vmax * powf((float)gear / (float)count, 0.75f);
}
static float Clamp01(float x) { return x < 0 ? 0 : (x > 1 ? 1 : x); }

// ---------- Logika utama, dipanggil setelah game membaca tombol ----------
static void Process(CVehicle* v)
{
    CPlayerPed* ped = FindPlayerPed(-1);
    if (!ped || (void*)v->m_pDriver != (void*)ped || !v->m_matrix) return;

    MgsSpec spec = MgsGetSpec(v->m_nModelIndex);
    if (spec.gears > 0)
    {
        char key[8]; snprintf(key, sizeof(key), "%d", (int)v->m_nModelIndex);
        static int lastModel = -1, lastGears = 0;
        if (lastModel != v->m_nModelIndex)
        { lastModel = v->m_nModelIndex; lastGears = cfg->GetInt(key, spec.gears, "Gears"); }
        spec.gears = lastGears < 1 ? 1 : (lastGears > 18 ? 18 : lastGears);
    }
    if (spec.gears == 0) return;

    curVeh = v; visibleFrames = 3;
    VState& s = *GetState(v);
    if (s.gear > spec.gears) s.gear = spec.gears;

    float step = CTimer::GetTimeStep();
    float dt = step / 50.0f;
    auto fwd = v->m_matrix->GetForward();
    float fs = v->m_vecMoveSpeed.x * fwd.x + v->m_vecMoveSpeed.y * fwd.y + v->m_vecMoveSpeed.z * fwd.z;
    float kmh = fabsf(fs) * 180.0f;
    float slope = fwd.z;   // + = menanjak (hidung ke atas)

    // Terjemahkan tombol vanilla (rem = mundur) menjadi gas murni dan rem murni
    float g = v->m_fGasPedal, b = v->m_fBreakPedal;
    bool userGas   = g > 0.05f || (b > 0.05f && fs < -0.01f);
    bool userBrake = g < -0.05f || (b > 0.05f && fs >= -0.01f);
    float gas = userGas ? 1.0f : 0.0f;
    float brake = userBrake ? 1.0f : 0.0f;
    if (userBrake) gas = 0.0f;

    float vmax = TopKmh(v);

    // Mode AT: pindah gigi otomatis
    if (autoMode && s.gear > 0)
    {
        if (s.gear < spec.gears && kmh > GearTop(vmax, s.gear, spec.gears) * 0.90f) s.gear++;
        else if (s.gear > 1 && kmh < GearTop(vmax, s.gear - 1, spec.gears) * 0.70f) s.gear--;
    }

    // RPM (0..1)
    float limit = 0.0f, target = 0.15f;
    if (s.gear > 0)      { limit = GearTop(vmax, s.gear, spec.gears); target = kmh / limit; }
    else if (s.gear < 0) { limit = GearTop(vmax, 1, spec.gears);      target = kmh / limit; }
    else                 { target = userGas ? 0.95f : 0.15f; }
    if (target < 0.15f) target = userGas ? 0.3f : 0.15f;
    if (target > 1.0f) target = 1.0f;
    float rate = spec.cls == MGS_SLOW ? 0.8f : (spec.cls == MGS_FAST ? 3.0f : 1.6f);
    float diff = target - s.rpm, maxStep = rate * dt;
    s.rpm += diff > maxStep ? maxStep : (diff < -maxStep ? -maxStep : diff);

    // Tenaga menurut kelas
    gas *= spec.cls == MGS_SLOW ? 0.75f : (spec.cls == MGS_FAST ? 1.0f : 0.9f);

    // Tanjakan: gigi terlalu tinggi + RPM rendah = tenaga hilang
    if (s.gear >= 3 && slope > 0.08f && target < 0.6f)
        gas *= spec.heavy ? 0.15f : 0.45f;
    // Start di gigi terlalu tinggi
    if (!autoMode && s.gear >= 3 && kmh < GearTop(vmax, s.gear - 2, spec.gears) * 0.5f)
        gas *= 0.45f;
    // Limiter
    if (s.gear != 0 && kmh >= limit) gas = 0.0f;

    // Engine brake: lebih cepat dari batas gigi, atau gas dilepas
    float decel = 0.0f;
    if (s.gear != 0 && kmh > 3.0f)
    {
        if (kmh > limit * 1.02f) decel = cEngineBrake * (1.0f + Clamp01(kmh / limit - 1.0f) * 2.0f);
        else if (!userGas) decel = cEngineBrake * 0.15f * s.rpm;
    }
    if (decel > 0.0f)
    {
        float d = decel * step;                 // satuan kecepatan game
        if (d > fabsf(fs)) d = fabsf(fs);
        if (fs < 0) d = -d;
        v->m_vecMoveSpeed.x -= fwd.x * d;
        v->m_vecMoveSpeed.y -= fwd.y * d;
    }

    // Rem blong: hanya bila rem dipakai terus di turunan panjang
    if (cBrakeFade)
    {
        float downhill = fs >= 0 ? -slope : slope;
        if (userBrake && downhill > 0.06f && kmh > 20.0f) s.heat += dt;
        else s.heat -= dt * 1.5f;
        if (s.heat < 0) s.heat = 0;
        if (s.heat > cFadeFull + 5.0f) s.heat = cFadeFull + 5.0f;
        float span = cFadeFull - cFadeStart; if (span < 1.0f) span = 1.0f;
        brake *= 1.0f - Clamp01((s.heat - cFadeStart) / span);
    }

    // Over-rev
    if (cOverRev && spec.engine && !s.dead)
    {
        if (!autoMode && userGas && s.gear > 0 && s.gear < spec.gears && target > 0.9f)
        {
            s.overrev += dt;
            if (s.overrev >= cOverRevSec) s.dead = true;
        }
        else s.overrev = 0.0f;
    }

    if (s.gear == 0) gas = 0.0f;
    else if (s.gear < 0) gas = -gas;

    if (s.dead)
    {
        gas = 0.0f; s.rpm = 0.0f;
        // 260 = asap hitam tetapi belum terbakar; ditahan agar bengkel tidak menghidupkan lagi
        if (v->m_fHealth > 260.0f) v->m_fHealth = 260.0f;
    }

    v->m_fGasPedal = gas;
    v->m_fBreakPedal = brake;
}

// ---------- Tombol ----------
static bool Hit(float x, float y, float cy)
{
    float W = (float)RsGlobal.maximumWidth, H = (float)RsGlobal.maximumHeight, r = cRadius * H * 1.1f;
    float dx = x - cBtnX * W, dy = y - cy * H;
    return dx * dx + dy * dy <= r * r;
}

static void Press(int which)   // +1 naik, -1 turun, 0 MT/AT
{
    if (!curVeh) return;
    if (which == 0) { autoMode = !autoMode; return; }
    MgsSpec spec = MgsGetSpec(curVeh->m_nModelIndex);
    VState& s = *GetState(curVeh);
    char key[8]; snprintf(key, sizeof(key), "%d", (int)curVeh->m_nModelIndex);
    int count = cfg->GetInt(key, spec.gears, "Gears");
    count = count < 1 ? 1 : (count > 18 ? 18 : count);
    float kmh = curVeh->m_vecMoveSpeed.Magnitude() * 180.0f;

    if (autoMode)   // di AT tombol hanya untuk pilih R atau D
    {
        if (which < 0 && spec.reverse && s.gear <= 1 && kmh < 5.0f) s.gear = -1;
        else if (which > 0 && s.gear <= 0) s.gear = 1;
        return;
    }
    int next = s.gear + which;
    if (next > count || next < (spec.reverse ? -1 : 0)) return;
    if (next == -1 && kmh >= 5.0f) return;                       // R hanya saat hampir berhenti
    if (which < 0 && next >= 1 && kmh > GearTop(TopKmh(curVeh), next, count) * 1.35f) return; // tolak
    s.gear = next;
    s.overrev = 0.0f;
}

DECL_HOOKv(TouchEvent, int type, int finger, int x, int y)
{
    int bit = (finger >= 0 && finger < 31) ? (1 << finger) : 0;
    bool paused = CTimer::IsPaused();
    if (type == cTouchDown && visibleFrames > 0 && !paused)
    {
        int which = Hit(x, y, cUpY) ? 1 : (Hit(x, y, cDownY) ? -1 : (Hit(x, y, cMidY) ? 0 : 2));
        if (which != 2) { Press(which); fingerMask |= bit; return; }
    }
    if (fingerMask & bit)        // sentuhan milik tombol mod tidak diteruskan ke game
    {
        if (type == cTouchUp) fingerMask &= ~bit;
        return;
    }
    TouchEvent(type, finger, x, y);
}

// ---------- Gambar UI (hanya kotak polos, tanpa tekstur tambahan) ----------
static void Box(float l, float t, float r, float b, MgsRGBA c)
{ CSprite2d::DrawRect(CRect(l, t, r, b), CRGBA(c.r, c.g, c.b, c.a)); }

static void Circle(float cx, float cy, float r, MgsRGBA c)
{
    const int N = 18;
    for (int i = 0; i < N; ++i)
    {
        float y0 = -r + 2 * r * i / N, y1 = -r + 2 * r * (i + 1) / N, m = (y0 + y1) * 0.5f;
        float hw = sqrtf(r * r - m * m);
        Box(cx - hw, cy + y0, cx + hw, cy + y1, c);
    }
}

// Font 3x5: 0-9, R, N, M, A
static void Glyph(char ch, float x, float y, float px, MgsRGBA c)
{
    static const char* chars = "0123456789RNMA";
    static const unsigned short bits[] = {0x7B6F,0x2C97,0x73E7,0x73CF,0x5BC9,0x79CF,0x79EF,
        0x7249,0x7BEF,0x7BCF,0x6BAD,0x6B6D,0x5FED,0x2BED};
    const char* p = strchr(chars, ch);
    if (!p || !ch) return;
    unsigned short v = bits[p - chars];
    for (int i = 0; i < 15; ++i)
        if (v & (1 << (14 - i)))
            Box(x + (i % 3) * px, y + (i / 3) * px, x + (i % 3 + 1) * px, y + (i / 3 + 1) * px, c);
}
static void Text(const char* t, float cx, float cy, float px)
{
    float x = cx - (strlen(t) * 4 - 1) * px * 0.5f;
    for (; *t; ++t, x += 4 * px) Glyph(*t, x, cy - 2.5f * px, px, MgsRGBA{255,255,255,255});
}

static void Button(float cx, float cy, float r)
{
    Circle(cx, cy, r, MgsRGBA{0,0,0,220});          // cincin hitam
    Circle(cx, cy, r * 0.87f, MgsRGBA{235,235,235,220});
    Circle(cx, cy, r * 0.76f, MgsRGBA{40,40,40,200});
}
static void Arrow(float cx, float cy, float r, int dir)
{
    for (int i = 0; i < 8; ++i)
    {
        float hw = r * 0.45f * (i + 1) / 8.0f, h = r * 0.6f / 8.0f;
        float y = cy + dir * (-r * 0.3f + i * h);
        Box(cx - hw, y - h * 0.5f, cx + hw, y + h * 0.5f, MgsRGBA{255,255,255,255});
    }
}

static void DrawUI()
{
    if (visibleFrames <= 0 || !curVeh) return;
    --visibleFrames;   // UI hilang sendiri setelah keluar dari kendaraan

    float W = (float)RsGlobal.maximumWidth, H = (float)RsGlobal.maximumHeight, r = cRadius * H, x = cBtnX * W;
    VState& s = *GetState(curVeh);

    Button(x, cUpY * H, r);   Arrow(x, cUpY * H, r, 1);
    Button(x, cMidY * H, r);  Text(autoMode ? "A" : "M", x, cMidY * H, r * 0.16f);
    Button(x, cDownY * H, r); Arrow(x, cDownY * H, r, -1);

    char buf[12];
    if (s.gear < 0) strcpy(buf, "R");
    else if (s.gear == 0) strcpy(buf, "N");
    else snprintf(buf, sizeof(buf), "%d", s.gear);

    float px = cPanelX * W, py = cPanelY * H, pw = 0.13f * W, ph = 0.10f * H;
    Box(px, py, px + pw, py + ph, MgsRGBA{0,0,0,140});
    Text(buf, px + pw * 0.15f, py + ph * 0.4f, H * 0.009f);
    if (cShowSpeed)
    {
        snprintf(buf, sizeof(buf), "%d", (int)(curVeh->m_vecMoveSpeed.Magnitude() * 180.0f));
        Text(buf, px + pw * 0.65f, py + ph * 0.4f, H * 0.008f);
    }
    if (cShowRPM)
    {
        MgsRGBA c = s.rpm > 0.9f ? MgsRGBA{230,40,40,255} : MgsRGBA{90,220,90,255};
        Box(px + 4, py + ph * 0.78f, px + 4 + (pw - 8) * Clamp01(s.rpm), py + ph * 0.94f, c);
    }
}

// ---------- Suara: memakai sampel mesin bawaan, hanya pitch yang diatur ----------
DECL_HOOKv(EngineSound, void* self, short state, float speed, float volume)
{
    if (curVeh && visibleFrames > 0)
    {
        if (self == (void*)&curVeh->m_vehicleAudio)
        {
            VState& s = *GetState(curVeh);
            speed = cPitchIdle + (cPitchMax - cPitchIdle) * Clamp01(s.rpm);
            if (s.dead) volume = -100.0f;
        }
    }
    EngineSound(self, state, speed, volume);
}

DECL_HOOKv(AutoInputs, CVehicle* self, unsigned char pad) { AutoInputs(self, pad); Process(self); }
DECL_HOOKv(BikeInputs, CVehicle* self, unsigned char pad) { BikeInputs(self, pad); Process(self); }
DECL_HOOKv(BmxInputs, CVehicle* self, unsigned char pad) { BmxInputs(self, pad); Process(self); }
DECL_HOOKv(MonsterInputs, CVehicle* self, unsigned char pad) { MonsterInputs(self, pad); Process(self); }
DECL_HOOKv(QuadInputs, CVehicle* self, unsigned char pad) { QuadInputs(self, pad); Process(self); }
DECL_HOOKv(VehicleDtor, CVehicle* self)
{
    for (VState& s : states) if (s.veh == self) s = VState{};
    if (curVeh == self) { curVeh = nullptr; visibleFrames = 0; }
    VehicleDtor(self);
}

ON_MOD_LOAD()
{
    logger->SetTag("ManualGear");
    void* h = aml->GetLibHandle("libGTASA.so");

    cShowRPM   = cfg->GetBool("ShowRPM", true, "UI");
    cShowSpeed = cfg->GetBool("ShowSpeedometer", true, "UI");
    cBtnX   = cfg->GetFloat("ButtonX", 0.761f, "UI");
    cUpY    = cfg->GetFloat("UpY", 0.60f, "UI");
    cMidY   = cfg->GetFloat("ModeY", 0.75f, "UI");
    cDownY  = cfg->GetFloat("DownY", 0.90f, "UI");
    cRadius = cfg->GetFloat("ButtonRadius", 0.065f, "UI");
    cPanelX = cfg->GetFloat("PanelX", 0.696f, "UI");
    cPanelY = cfg->GetFloat("PanelY", 0.41f, "UI");
    cTouchDown = cfg->GetInt("TouchDownType", 2, "UI");
    cTouchUp   = cfg->GetInt("TouchUpType", 1, "UI");
    cStartAuto = cfg->GetBool("StartAutomatic", false, "Gameplay");
    cOverRev    = cfg->GetBool("OverRevDamage", true, "Gameplay");
    cOverRevSec = cfg->GetFloat("OverRevSeconds", 32.0f, "Gameplay");
    cBrakeFade  = cfg->GetBool("BrakeFade", true, "Gameplay");
    cFadeStart  = cfg->GetFloat("BrakeFadeStart", 25.0f, "Gameplay");
    cFadeFull   = cfg->GetFloat("BrakeFadeFull", 40.0f, "Gameplay");
    cEngineBrake = cfg->GetFloat("EngineBrake", 0.0025f, "Gameplay");
    cAudio     = cfg->GetBool("SyncEngineSound", true, "Audio");
    cPitchIdle = cfg->GetFloat("PitchIdle", 0.75f, "Audio");
    cPitchMax  = cfg->GetFloat("PitchRedline", 1.35f, "Audio");
    autoMode = cStartAuto;
    cfg->Save();

    void* touch = (void*)aml->GetSym(h, "_Z14AND_TouchEventiiii");
    void* sound = (void*)aml->GetSym(h, "_ZN21CAEVehicleAudioEntity24UpdateVehicleEngineSoundEsff");
    void* dtor  = (void*)aml->GetSym(h, "_ZN8CVehicleD2Ev");

    // ProcessControlInputs adalah fungsi virtual ke-25 (menurut aml-psdk).
    // +2 karena dua entri pertama vtable bukan fungsi.
    const char* vtNames[5] = {"_ZTV11CAutomobile", "_ZTV5CBike", "_ZTV4CBmx",
                              "_ZTV13CMonsterTruck", "_ZTV10CQuadBike"};
    void** slot[5];
    for (int i = 0; i < 5; ++i)
    {
        void** vt = (void**)aml->GetSym(h, vtNames[i]);
        slot[i] = vt ? vt + 2 + 25 : nullptr;
        if (!vt) logger->Error("Vtable tidak ditemukan: %s", vtNames[i]);
    }

    // Bila fungsi penting tidak ada, mod mematikan diri
    if (!touch || !dtor || !slot[0] || !slot[1])
    {
        logger->Error("Simbol tidak lengkap: touch=%p dtor=%p", touch, dtor);
        return;
    }
    HOOKPLT(AutoInputs, slot[0]);
    HOOKPLT(BikeInputs, slot[1]);
    if (slot[2]) HOOKPLT(BmxInputs, slot[2]);
    if (slot[3]) HOOKPLT(MonsterInputs, slot[3]);
    if (slot[4]) HOOKPLT(QuadInputs, slot[4]);
    HOOK(TouchEvent, touch);
    HOOK(VehicleDtor, dtor);
    if (cAudio && sound) { HOOK(EngineSound, sound); }
    else logger->Info("Sinkron suara tidak aktif (sound=%p)", sound);
    Events::drawHudEvent += []() { DrawUI(); };
    logger->Info("Manual Gear Shift v0.2 aktif");
}
