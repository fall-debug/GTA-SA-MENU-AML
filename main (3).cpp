#include <mod/amlmod.h>
#include <mod/logger.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/input.h>
#include <dlfcn.h>
#include <cstring>

#include "imgui/imgui.h"
#include "imgui/imgui_impl_opengl3.h"

MYMOD(net.falldebug.gtasamenu, FallDebug Mod Menu, 1.1, FallDebug)

void* hGame = nullptr;
uintptr_t pGame = 0;

static bool g_MenuOpen = false;
static bool g_GodMode = false;
static bool g_NeverWanted = false;
static bool g_InfiniteAmmo = false;
static int  g_SelectedVehIndex = 0;
static int  g_SelectedWeaponSet = 0;

struct VehItem { const char* name; int id; };
static VehItem g_Vehicles[] = {
    {"Infernus (Sport)", 411},
    {"NRG-500 (Motor Balap)", 522},
    {"Sultan (Tuner)", 560},
    {"Elegy (Drift)", 562},
    {"Hydra (Jet Tempur)", 520},
    {"Hunter (Helikopter)", 425},
    {"Rhino (Tank)", 432},
    {"Monster Truck", 444},
    {"BMX (Sepeda)", 481},
    {"Jetpack (Spawn)", -1}
};

// Pointer Fungsi Asli Game (Resolved via Symbol ARM64)
typedef void* (*FindPlayerPed_t)(int playerId);
typedef void  (*CheatFunc_t)();
typedef void  (*VehicleCheat_t)(int modelId);
typedef void  (*SetWantedLevel_t)(void* wantedPtr, int level);
typedef void  (*PassMission_t)();

FindPlayerPed_t  fnFindPlayerPed         = nullptr;
CheatFunc_t      fnHealthArmorMoneyCheat = nullptr;
CheatFunc_t      fnWeaponCheat1          = nullptr;
CheatFunc_t      fnWeaponCheat2          = nullptr;
CheatFunc_t      fnWeaponCheat3          = nullptr;
CheatFunc_t      fnJetpackCheat          = nullptr;
CheatFunc_t      fnParachuteCheat        = nullptr;
CheatFunc_t      fnSuicideCheat          = nullptr;
CheatFunc_t      fnBlowUpCarsCheat       = nullptr;
CheatFunc_t      fnMidnightCheat         = nullptr;
CheatFunc_t      fnSunnyWeatherCheat     = nullptr;
CheatFunc_t      fnRainyWeatherCheat     = nullptr;
CheatFunc_t      fnMuscleCheat           = nullptr;
CheatFunc_t      fnFatCheat              = nullptr;
CheatFunc_t      fnSkinnyCheat           = nullptr;
CheatFunc_t      fnWantedUpCheat         = nullptr;
CheatFunc_t      fnWantedDownCheat       = nullptr;
CheatFunc_t      fnInfiniteAmmoCheat     = nullptr;
VehicleCheat_t   fnVehicleCheat          = nullptr;
SetWantedLevel_t fnSetWantedLevel        = nullptr;
PassMission_t    fnSkipMission           = nullptr;

template<typename T>
T ResolveGameSym(const char* sym) {
    if (!hGame) return nullptr;
    return reinterpret_cast<T>(dlsym(hGame, sym));
}

// ==========================================
// 1. HOOK INPUT SENTUH ANDROID UNTUK IMGUI
// ==========================================
DECL_HOOK(int32_t, AInputQueue_getEvent, AInputQueue* queue, AInputEvent** outEvent) {
    int32_t res = AInputQueue_getEvent(queue, outEvent);
    if (res >= 0 && outEvent && *outEvent && ImGui::GetCurrentContext()) {
        AInputEvent* event = *outEvent;
        if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_MOTION) {
            ImGuiIO& io = ImGui::GetIO();
            int32_t action = AMotionEvent_getAction(event) & AMOTION_EVENT_ACTION_MASK;
            float x = AMotionEvent_getX(event, 0);
            float y = AMotionEvent_getY(event, 0);
            io.AddMousePosEvent(x, y);

            if (action == AMOTION_EVENT_ACTION_DOWN || action == AMOTION_EVENT_ACTION_POINTER_DOWN) {
                io.AddMouseButtonEvent(0, true);
            } else if (action == AMOTION_EVENT_ACTION_UP || action == AMOTION_EVENT_ACTION_POINTER_UP || action == AMOTION_EVENT_ACTION_CANCEL) {
                io.AddMouseButtonEvent(0, false);
            }

            if (io.WantCaptureMouse) {
                return -1;
            }
        }
    }
    return res;
}

// ==========================================
// 2. LOGIKA CHEAT & FITUR DALAM GAME
// ==========================================
void ApplyGameCheats() {
    if (!fnFindPlayerPed) return;
    void* playerPed = fnFindPlayerPed(0);
    if (!playerPed) return;

    if (g_GodMode) {
        uint8_t* pedBytes = reinterpret_cast<uint8_t*>(playerPed);
        uint32_t* physFlags = reinterpret_cast<uint32_t*>(pedBytes + 0x40);
        *physFlags |= (1 << 2) | (1 << 3) | (1 << 4) | (1 << 5) | (1 << 6);
    }

    if (g_NeverWanted && fnSetWantedLevel) {
        void* wantedObj = ResolveGameSym<void*>("_ZN11CPlayerData8m_WantedE");
        if (wantedObj) {
            fnSetWantedLevel(wantedObj, 0);
        }
    }
}

void TriggerSkipMission() {
    // Mencoba memanggil fungsi internal Mission Skip / Pass Current Mission pada CTheScripts / CStats
    if (fnSkipMission) {
        fnSkipMission();
        logger->Info("Skip Mission triggered!");
    } else {
        // Fallback: cari simbol CTheScripts::PassCurrentMission atau CCheat terkait misi
        PassMission_t altSkip = ResolveGameSym<PassMission_t>("_ZN11CTheScripts18PassCurrentMissionEv");
        if (!altSkip) altSkip = ResolveGameSym<PassMission_t>("_ZN6CCheat16PassMissionCheatEv");
        if (altSkip) {
            altSkip();
            logger->Info("Alternative Skip Mission triggered!");
        } else {
            logger->Error("Simbol Skip Mission tidak ditemukan di build ini.");
        }
    }
}

// ==========================================
// 3. HOOK RENDER OPENGL (eglSwapBuffers)
// ==========================================
static bool g_ImGuiInitialized = false;

DECL_HOOK(EGLBoolean, eglSwapBuffers, EGLDisplay dpy, EGLSurface surface) {
    if (!g_ImGuiInitialized) {
        EGLint w = 0, h = 0;
        eglQuerySurface(dpy, surface, EGL_WIDTH, &w);
        eglQuerySurface(dpy, surface, EGL_HEIGHT, &h);

        if (w > 0 && h > 0) {
            IMGUI_CHECKVERSION();
            ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.DisplaySize = ImVec2((float)w, (float)h);

            ImGui::StyleColorsDark();
            ImGuiStyle& style = ImGui::GetStyle();
            style.WindowRounding = 10.0f;
            style.FrameRounding = 6.0f;
            style.ScaleAllSizes(2.1f);
            io.FontGlobalScale = 2.1f;

            ImGui_ImplOpenGL3_Init("#version 300 es");
            g_ImGuiInitialized = true;
            logger->Info("ImGui Initialized (%dx%d)", w, h);
        }
    }

    if (g_ImGuiInitialized) {
        ApplyGameCheats();

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();

        // Tombol Floating Buka/Tutup Menu
        ImGui::SetNextWindowPos(ImVec2(30, 30), ImGuiCond_FirstUseEver);
        ImGui::Begin("##ToggleBtn", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
        if (ImGui::Button(g_MenuOpen ? " [ TUTUP MENU ] " : " [ MOD MENU ] ")) {
            g_MenuOpen = !g_MenuOpen;
        }
        ImGui::End();

        // Jendela Utama Mod Menu (Tab Lengkap)
        if (g_MenuOpen) {
            ImGui::SetNextWindowPos(ImVec2(30, 120), ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize(ImVec2(660, 640), ImGuiCond_FirstUseEver);
            if (ImGui::Begin("GTA SA v2.11 - FallDebug Menu", &g_MenuOpen)) {
                if (ImGui::BeginTabBar("MainTabs")) {
                    
                    // TAB 1: PLAYER & MISI
                    if (ImGui::BeginTabItem("Player & Misi")) {
                        ImGui::Checkbox("God Mode (Kebal)", &g_GodMode);
                        ImGui::Checkbox("Never Wanted (Anti Polisi)", &g_NeverWanted);

                        if (ImGui::Button("Full Darah + Armor + $250k (HESOYAM)", ImVec2(-1, 60))) {
                            if (fnHealthArmorMoneyCheat) fnHealthArmorMoneyCheat();
                        }
                        if (ImGui::Button("SKIP MISI SEKARANG (Auto Lulus)", ImVec2(-1, 60))) {
                            TriggerSkipMission();
                        }
                        if (ImGui::Button("Tambah 2 Bintang Polisi", ImVec2(-1, 55))) {
                            if (fnWantedUpCheat) fnWantedUpCheat();
                        }
                        if (ImGui::Button("Hapus Bintang Polisi", ImVec2(-1, 55))) {
                            if (fnWantedDownCheat) fnWantedDownCheat();
                        }
                        ImGui::EndTabItem();
                    }

                    // TAB 2: SPAWN SENJATA
                    if (ImGui::BeginTabItem("Senjata")) {
                        ImGui::Text("Pilih Paket Senjata Bawaan:");
                        if (ImGui::Button("Paket Senjata 1 (Preman / Thug)", ImVec2(-1, 60))) {
                            if (fnWeaponCheat1) fnWeaponCheat1();
                        }
                        if (ImGui::Button("Paket Senjata 2 (Profesional / Hitman)", ImVec2(-1, 60))) {
                            if (fnWeaponCheat2) fnWeaponCheat2();
                        }
                        if (ImGui::Button("Paket Senjata 3 (Nutter / Berat)", ImVec2(-1, 60))) {
                            if (fnWeaponCheat3) fnWeaponCheat3();
                        }
                        if (ImGui::Button("Peluru Tak Terbatas (Infinite Ammo)", ImVec2(-1, 60))) {
                            if (fnInfiniteAmmoCheat) fnInfiniteAmmoCheat();
                        }
                        if (ImGui::Button("Spawn Parasut", ImVec2(-1, 55))) {
                            if (fnParachuteCheat) fnParachuteCheat();
                        }
                        ImGui::EndTabItem();
                    }

                    // TAB 3: SPAWN KENDARAAN
                    if (ImGui::BeginTabItem("Kendaraan")) {
                        if (ImGui::BeginCombo("Pilih Kendaraan", g_Vehicles[g_SelectedVehIndex].name)) {
                            for (int i = 0; i < IM_ARRAYSIZE(g_Vehicles); i++) {
                                bool isSelected = (g_SelectedVehIndex == i);
                                if (ImGui::Selectable(g_Vehicles[i].name, isSelected)) {
                                    g_SelectedVehIndex = i;
                                }
                                if (isSelected) ImGui::SetItemDefaultFocus();
                            }
                            ImGui::EndCombo();
                        }
                        if (ImGui::Button("SPAWN KENDARAAN", ImVec2(-1, 65))) {
                            int id = g_Vehicles[g_SelectedVehIndex].id;
                            if (id == -1 && fnJetpackCheat) {
                                fnJetpackCheat();
                            } else if (id > 0 && fnVehicleCheat) {
                                fnVehicleCheat(id);
                            }
                        }
                        if (ImGui::Button("Ledakkan Semua Mobil Sekitar", ImVec2(-1, 55))) {
                            if (fnBlowUpCarsCheat) fnBlowUpCarsCheat();
                        }
                        ImGui::EndTabItem();
                    }

                    // TAB 4: CHEAT BAWAAN (DUNIA & FISIK)
                    if (ImGui::BeginTabItem("Cheat Bawaan")) {
                        if (ImGui::Button("Otot Maksimal (Buff Me Up)", ImVec2(-1, 55))) {
                            if (fnMuscleCheat) fnMuscleCheat();
                        }
                        if (ImGui::Button("Badan Gemuk Maksimal", ImVec2(-1, 55))) {
                            if (fnFatCheat) fnFatCheat();
                        }
                        if (ImGui::Button("Badan Kurus (Skinny)", ImVec2(-1, 55))) {
                            if (fnSkinnyCheat) fnSkinnyCheat();
                        }
                        if (ImGui::Button("Cuaca Cerah (Sunny)", ImVec2(-1, 55))) {
                            if (fnSunnyWeatherCheat) fnSunnyWeatherCheat();
                        }
                        if (ImGui::Button("Cuaca Hujan Badai (Storm)", ImVec2(-1, 55))) {
                            if (fnRainyWeatherCheat) fnRainyWeatherCheat();
                        }
                        if (ImGui::Button("Kunci Jam Tengah Malam (00:00)", ImVec2(-1, 55))) {
                            if (fnMidnightCheat) fnMidnightCheat();
                        }
                        if (ImGui::Button("Bunuh Diri (Respawn RS)", ImVec2(-1, 55))) {
                            if (fnSuicideCheat) fnSuicideCheat();
                        }
                        ImGui::EndTabItem();
                    }

                    ImGui::EndTabBar();
                }
            }
            ImGui::End();
        }

        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }

    return eglSwapBuffers(dpy, surface);
}

// ==========================================
// 4. ENTRY POINT AML (ON_MOD_LOAD)
// ==========================================
ON_MOD_PRELOAD() {
    logger->SetTag("FallMenu");
}

ON_MOD_LOAD() {
    hGame = dlopen("libGame.so", RTLD_NOLOAD);
    if (!hGame) hGame = dlopen("libGTASA.so", RTLD_NOLOAD);

    pGame = aml->GetLib("libGame.so");
    if (!pGame) pGame = aml->GetLib("libGTASA.so");

    if (!hGame || !pGame) {
        logger->Error("Gagal menemukan libGame.so / libGTASA.so!");
        return;
    }

    // Resolve Symbol Fungsi Asli Game (ARM64)
    fnFindPlayerPed         = ResolveGameSym<FindPlayerPed_t>("_Z13FindPlayerPedi");
    fnHealthArmorMoneyCheat = ResolveGameSym<CheatFunc_t>("_ZN6CCheat21HealthArmorMoneyCheatEv");
    fnWeaponCheat1          = ResolveGameSym<CheatFunc_t>("_ZN6CCheat12WeaponCheat1Ev");
    fnWeaponCheat2          = ResolveGameSym<CheatFunc_t>("_ZN6CCheat12WeaponCheat2Ev");
    fnWeaponCheat3          = ResolveGameSym<CheatFunc_t>("_ZN6CCheat12WeaponCheat3Ev");
    fnInfiniteAmmoCheat     = ResolveGameSym<CheatFunc_t>("_ZN6CCheat17InfiniteAmmoCheatEv");
    fnJetpackCheat          = ResolveGameSym<CheatFunc_t>("_ZN6CCheat12JetpackCheatEv");
    fnParachuteCheat        = ResolveGameSym<CheatFunc_t>("_ZN6CCheat14ParachuteCheatEv");
    fnSuicideCheat          = ResolveGameSym<CheatFunc_t>("_ZN6CCheat12SuicideCheatEv");
    fnBlowUpCarsCheat       = ResolveGameSym<CheatFunc_t>("_ZN6CCheat15BlowUpCarsCheatEv");
    fnMidnightCheat         = ResolveGameSym<CheatFunc_t>("_ZN6CCheat13MidnightCheatEv");
    fnSunnyWeatherCheat     = ResolveGameSym<CheatFunc_t>("_ZN6CCheat17SunnyWeatherCheatEv");
    fnRainyWeatherCheat     = ResolveGameSym<CheatFunc_t>("_ZN6CCheat17RainyWeatherCheatEv");
    fnMuscleCheat           = ResolveGameSym<CheatFunc_t>("_ZN6CCheat11MuscleCheatEv");
    fnFatCheat              = ResolveGameSym<CheatFunc_t>("_ZN6CCheat8FatCheatEv");
    fnSkinnyCheat           = ResolveGameSym<CheatFunc_t>("_ZN6CCheat11SkinnyCheatEv");
    fnWantedUpCheat         = ResolveGameSym<CheatFunc_t>("_ZN6CCheat13WantedUpCheatEv");
    fnWantedDownCheat       = ResolveGameSym<CheatFunc_t>("_ZN6CCheat15WantedDownCheatEv");
    fnVehicleCheat          = ResolveGameSym<VehicleCheat_t>("_ZN6CCheat12VehicleCheatEi");
    fnSetWantedLevel        = ResolveGameSym<SetWantedLevel_t>("_ZN7CWanted14SetWantedLevelEi");
    fnSkipMission           = ResolveGameSym<PassMission_t>("_ZN11CTheScripts18PassCurrentMissionEv");

    void* hEGL = dlopen("libEGL.so", RTLD_LAZY);
    if (hEGL) {
        void* pSwap = dlsym(hEGL, "eglSwapBuffers");
        if (pSwap) HOOK(eglSwapBuffers, pSwap);
    }

    void* hAndroid = dlopen("libandroid.so", RTLD_LAZY);
    if (hAndroid) {
        void* pGetEvent = dlsym(hAndroid, "AInputQueue_getEvent");
        if (pGetEvent) HOOK(AInputQueue_getEvent, pGetEvent);
    }

    logger->Info("FallDebug Mod Menu v1.1 (Full Cheats + Skip Mission) berhasil dimuat!");
}
