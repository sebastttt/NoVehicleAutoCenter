// NoVehicleAutoCenter.asi - Disables GTA VI (Xbox Series 1.0.2.1) vehicle camera auto-centering
// so driving uses a free 360-degree mouse camera (no console auto-alignment).
// Always active (no toggle hotkey).
// Based on the build 1.0.2.1 auto-center call-site hook from Darner / larpcity/larp (GPL-3.0).

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

// Build 1.0.2.1 constants (verified against game_scarlett_master.exe)
#define BUILD_STAMP              0x6AF783D4u
#define BUILD_IMAGE_SIZE         0x0B06D000u

#define RVA_AUTO_CENTER_CALL     0x007C5EE1ull
#define RVA_AUTO_CENTER_UPDATE   0x00B69900ull

#define RVA_UI_FRONTEND_ACTIVE   0x09848C01ull
#define RVA_USER_PAUSE           0x0ABBE2E0ull
#define RVA_MENU_PAUSE           0x0ABBE2E1ull
#define RVA_SYS_PAUSE            0x07446278ull
#define RVA_LOCAL_PLAYER         0x0AB56E38ull

#define RVA_PED_COMP_STRIDE      0x0ABBEECCull
#define RVA_PED_COMP_MAP         0x0ABBEED8ull
#define RVA_PED_COMP_POOLS       0x0ABBEEE8ull

#define PED_COMP_VEH_ALT         0x46u
#define PED_COMP_VEHICLE         0x47u
#define PED_IN_VEHICLE_BIT       0x20u
#define ENTITY_TYPE_VEHICLE      2u
#define ENTITY_TYPE_PED          3u
#define INVALID_HANDLE_IDX       0x0001FFFFu

typedef uint64_t (*AutoCenterFn)(uint64_t ac, uint64_t flag);
typedef void* (*GetGameBaseFn)(void);

static volatile LONG g_started = 0;
static volatile LONG g_stop_thread = 0;
static volatile LONG g_bypass_hits = 0;

static uint64_t g_base = 0;
static AutoCenterFn g_orig = NULL;
static uint8_t* g_stub = NULL;
static int32_t g_orig_rel = 0;
static bool g_patched = false;
static HMODULE g_self = NULL;

static void write_log(const char* msg) {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(g_self, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH - 16) return;
    wchar_t* slash = path + n;
    while (slash > path && *slash != L'\\' && *slash != L'/') --slash;
    if (*slash == L'\\' || *slash == L'/') ++slash;
    lstrcpyW(slash, L"NoVehicleAutoCenter.log");

    HANDLE h = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    char buf[512];
    int len = wsprintfA(buf, "[%02u:%02u:%02u] %s\r\n", st.wHour, st.wMinute, st.wSecond, msg);
    if (len > 0) {
        DWORD written = 0;
        WriteFile(h, buf, (DWORD)len, &written, NULL);
    }
    CloseHandle(h);
}

static inline bool ptr_ok(uint64_t at) {
    return at >= 0x10000ull && (at >> 47) == 0 && (at & 3ull) == 0;
}

static inline bool ptr_ok_u16(uint64_t at) {
    return at >= 0x10000ull && (at >> 47) == 0 && (at & 1ull) == 0;
}

static inline uint32_t rd_u32(uint64_t addr) {
    uint32_t v;
    memcpy(&v, (const void*)(uintptr_t)addr, sizeof(v));
    return v;
}

static inline uint64_t rd_u64(uint64_t addr) {
    uint64_t v;
    memcpy(&v, (const void*)(uintptr_t)addr, sizeof(v));
    return v;
}

static inline uint16_t rd_u16(uint64_t addr) {
    uint16_t v;
    memcpy(&v, (const void*)(uintptr_t)addr, sizeof(v));
    return v;
}

static inline uint8_t rd_u8(uint64_t addr) {
    return *(const volatile uint8_t*)(uintptr_t)addr;
}

static inline float rd_f32(uint64_t addr) {
    float v;
    memcpy(&v, (const void*)(uintptr_t)addr, sizeof(v));
    return v;
}

static inline void wr_f32(uint64_t addr, float v) {
    memcpy((void*)(uintptr_t)addr, &v, sizeof(v));
}

static bool in_play(uint64_t base) {
    if (rd_u8(base + RVA_UI_FRONTEND_ACTIVE) != 0) return false;
    if (rd_u8(base + RVA_USER_PAUSE) != 0) return false;
    if (rd_u8(base + RVA_MENU_PAUSE) != 0) return false;
    if (rd_u8(base + RVA_SYS_PAUSE) != 0) return false;
    return rd_u64(base + RVA_LOCAL_PLAYER) != 0;
}

static uint64_t ped_ecs_comp(uint64_t base, uint32_t ped_handle, uint32_t comp_id) {
    if ((ped_handle & 0x003E0000u) != 0x00060000u) return 0;
    uint32_t ent_idx = ped_handle & INVALID_HANDLE_IDX;
    if (ent_idx == INVALID_HANDLE_IDX) return 0;

    uint32_t stride = rd_u32(base + RVA_PED_COMP_STRIDE);
    uint64_t map = rd_u64(base + RVA_PED_COMP_MAP);
    uint64_t pools = rd_u64(base + RVA_PED_COMP_POOLS);
    if (stride < 1 || stride > 512 || comp_id >= stride || !ptr_ok_u16(map) || !ptr_ok(pools)) {
        return 0;
    }

    uint16_t slot = rd_u16(map + ((uint64_t)ent_idx * (uint64_t)stride + (uint64_t)comp_id) * 2ull);
    if (slot == 0xFFFFu) return 0;

    uint64_t pool_base = rd_u64(pools + (uint64_t)comp_id * 16ull);
    uint64_t elem_size = rd_u64(pools + (uint64_t)comp_id * 16ull + 8ull);
    if (!ptr_ok(pool_base) || elem_size < 1 || elem_size > 0x40000ull) return 0;

    uint64_t comp = pool_base + (uint64_t)slot * elem_size;
    return ptr_ok(comp) ? comp : 0;
}

static bool player_in_vehicle(uint64_t base) {
    if (!in_play(base)) return false;
    uint64_t player = rd_u64(base + RVA_LOCAL_PLAYER);
    if (!ptr_ok(player)) return false;
    if (rd_u8(player + 0x30) != ENTITY_TYPE_PED) return false;

    uint32_t ped_handle = rd_u32(player + 0x9C);
    uint64_t comp47 = ped_ecs_comp(base, ped_handle, PED_COMP_VEHICLE);
    if (comp47) {
        uint32_t flags = rd_u32(comp47 + 0x10);
        uint64_t veh = rd_u64(comp47 + 0x898);
        if ((flags & PED_IN_VEHICLE_BIT) != 0 && ptr_ok(veh) && rd_u8(veh + 0x30) == ENTITY_TYPE_VEHICLE) {
            return true;
        }
    }
    uint64_t comp46 = ped_ecs_comp(base, ped_handle, PED_COMP_VEH_ALT);
    if (comp46 && (rd_u8(comp46 + 0xDB2) & 1u) != 0) {
        uint64_t veh = rd_u64(comp46 + 0xDA0);
        if (ptr_ok(veh) && rd_u8(veh + 0x30) == ENTITY_TYPE_VEHICLE) {
            return true;
        }
    }
    return false;
}

static void reset_spring(uint64_t spring, float val) {
    wr_f32(spring + 0x00, val);
    wr_f32(spring + 0x04, 0.0f);
    wr_f32(spring + 0x10, val);
    wr_f32(spring + 0x18, 1.0f);
}

static void hold_camera(uint64_t ac, float h, float p) {
    float out[4] = { h, p, 0.0f, 0.0f };
    uint64_t out_ptr = rd_u64(ac + 0xE8);
    if (ptr_ok(out_ptr)) {
        memcpy((void*)(uintptr_t)out_ptr, out, sizeof(out));
    }
    memcpy((void*)(uintptr_t)(ac + 0xF0), out, sizeof(out));
    reset_spring(ac + 0x48, 0.0f);
    reset_spring(ac + 0x64, 0.0f);
    reset_spring(ac + 0x80, h);
    reset_spring(ac + 0x9C, p);
    wr_f32(ac + 0x178, 0.0f);
}

static uint64_t hook_auto_center(uint64_t ac, uint64_t flag) {
    bool bypass = false;
    float h = 0.0f, p = 0.0f;

    if ((flag & 0xFFull) == 0 && ptr_ok(ac) && g_base != 0) {
        if (player_in_vehicle(g_base)) {
            uint64_t h_ptr = rd_u64(ac + 0xD8);
            uint64_t p_ptr = rd_u64(ac + 0xE0);
            if (ptr_ok(h_ptr) && ptr_ok(p_ptr)) {
                h = rd_f32(h_ptr);
                p = rd_f32(p_ptr);
                if (isfinite(h) && isfinite(p)) {
                    bypass = true;
                }
            }
        }
    }

    uint64_t ret = g_orig(ac, flag);

    if (bypass) {
        hold_camera(ac, h, p);
        if (InterlockedIncrement(&g_bypass_hits) == 1) {
            write_log("first vehicle camera auto-center bypass applied");
        }
    }
    return ret;
}

static bool is_valid_build_image(uint64_t base) {
    if (!base) return false;
    if (rd_u16(base) != 0x5A4Du) return false; // "MZ"
    uint32_t pe = rd_u32(base + 0x3C);
    if (pe < 0x40 || pe > 0x1000) return false;
    if (rd_u32(base + pe) != 0x00004550u) return false; // "PE\0\0"
    uint32_t stamp = rd_u32(base + pe + 8);
    uint32_t img_size = rd_u32(base + pe + 0x18 + 0x38);
    return (stamp == BUILD_STAMP && img_size == BUILD_IMAGE_SIZE);
}

static uint64_t find_game_base(void) {
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    if (vh) {
        GetGameBaseFn fn = (GetGameBaseFn)(void*)GetProcAddress(vh, "getGameBase");
        if (fn) {
            uint64_t b = (uint64_t)(uintptr_t)fn();
            if (is_valid_build_image(b)) return b;
        }
    }
    HMODULE mods[512];
    DWORD needed = 0;
    if (EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &needed)) {
        DWORD count = needed / sizeof(HMODULE);
        if (count > 512) count = 512;
        for (DWORD i = 0; i < count; ++i) {
            uint64_t b = (uint64_t)(uintptr_t)mods[i];
            if (is_valid_build_image(b)) return b;
        }
    }
    return 0;
}

static uint8_t* alloc_near(uint64_t at) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    uint64_t gran = si.dwAllocationGranularity ? (uint64_t)si.dwAllocationGranularity : 0x10000ull;
    uint64_t lo = (at > 0x7FF00000ull) ? (at - 0x7FF00000ull) : gran;
    uint64_t hi = at + 0x7FF00000ull;

    for (uint64_t d = gran; d < 0x7FF00000ull; d += gran) {
        for (int sgn = 0; sgn < 2; ++sgn) {
            uint64_t a = sgn ? ((at + d) & ~(gran - 1)) : ((at - d) & ~(gran - 1));
            if (a < lo || a > hi) continue;
            MEMORY_BASIC_INFORMATION mi;
            if (!VirtualQuery((LPCVOID)(uintptr_t)a, &mi, sizeof(mi)) || mi.State != MEM_FREE) continue;
            void* p = VirtualAlloc((LPVOID)(uintptr_t)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
            if (p) return (uint8_t*)p;
        }
    }
    return NULL;
}

static bool write_rel32(uint64_t call_site, int32_t rel) {
    void* at = (void*)(uintptr_t)(call_site + 1);
    DWORD old = 0;
    if (!VirtualProtect(at, 4, PAGE_EXECUTE_READWRITE, &old)) return false;
    *(volatile int32_t*)at = rel;
    DWORD tmp = 0;
    VirtualProtect(at, 4, old, &tmp);
    FlushInstructionCache(GetCurrentProcess(), at, 4);
    return true;
}

static bool install_hook(uint64_t base) {
    static const uint8_t expected_call[10] = { 0x48, 0x89, 0xF1, 0x89, 0xDA, 0xE8, 0x1A, 0x3A, 0x3A, 0x00 };
    static const uint8_t expected_target[7] = { 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20 };

    if (memcmp((const void*)(uintptr_t)(base + RVA_AUTO_CENTER_CALL - 5), expected_call, sizeof(expected_call)) != 0) {
        write_log("abort: bytes at auto-center call site do not match build 1.0.2.1 (already hooked?)");
        return false;
    }
    if (memcmp((const void*)(uintptr_t)(base + RVA_AUTO_CENTER_UPDATE), expected_target, sizeof(expected_target)) != 0) {
        write_log("abort: bytes at auto-center target do not match build 1.0.2.1");
        return false;
    }

    g_stub = alloc_near(base + RVA_AUTO_CENTER_CALL);
    if (!g_stub) {
        write_log("abort: failed to allocate near trampoline page");
        return false;
    }

    // jmp qword ptr [rip+0]; dq &hook_auto_center
    static const uint8_t jmp_code[6] = { 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 };
    uint64_t detour = (uint64_t)(uintptr_t)&hook_auto_center;
    memcpy(g_stub, jmp_code, sizeof(jmp_code));
    memcpy(g_stub + sizeof(jmp_code), &detour, sizeof(detour));
    FlushInstructionCache(GetCurrentProcess(), g_stub, 16);

    int64_t rel = (int64_t)(uint64_t)(uintptr_t)g_stub - (int64_t)(base + RVA_AUTO_CENTER_CALL + 5);
    if (rel < INT32_MIN || rel > INT32_MAX) {
        write_log("abort: trampoline out of rel32 range");
        return false;
    }

    g_base = base;
    g_orig = (AutoCenterFn)(uintptr_t)(base + RVA_AUTO_CENTER_UPDATE);
    g_orig_rel = (int32_t)rd_u32(base + RVA_AUTO_CENTER_CALL + 1);

    if (!write_rel32(base + RVA_AUTO_CENTER_CALL, (int32_t)rel)) {
        write_log("abort: VirtualProtect failed on call site");
        return false;
    }

    g_patched = true;
    write_log("hook installed: vehicle camera auto-center OFF (free 360 camera always active)");
    return true;
}

static DWORD WINAPI worker_thread(LPVOID param) {
    (void)param;
    write_log("NoVehicleAutoCenter loaded; waiting for GTA VI 1.0.2.1 image...");

    uint64_t base = 0;
    for (int i = 0; i < 1200 && InterlockedCompareExchange(&g_stop_thread, 0, 0) == 0; ++i) {
        base = find_game_base();
        if (base != 0) break;
        Sleep(100);
    }

    if (!base) {
        write_log("timed out waiting for GTA VI 1.0.2.1 image");
        return 0;
    }

    if (!install_hook(base)) {
        return 0;
    }

    return 0;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = hinst;
        DisableThreadLibraryCalls(hinst);
        if (InterlockedCompareExchange(&g_started, 1, 0) == 0) {
            HANDLE t = CreateThread(NULL, 0, worker_thread, NULL, 0, NULL);
            if (t) CloseHandle(t);
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        InterlockedExchange(&g_stop_thread, 1);
        if (g_patched && g_base != 0) {
            write_rel32(g_base + RVA_AUTO_CENTER_CALL, g_orig_rel);
            g_patched = false;
        }
    }
    return TRUE;
}
