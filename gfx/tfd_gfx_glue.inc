/* tfd_gfx_glue.inc - real D3D9 backend glue for tfd_runtime.c (build with -DTFD_REAL_D3D9, link -ldl).
 * Included just before d3d_trampoline(). Uses: L, A, MEM32, galloc, g_esp, g_eax, g_arena, ARENA_SIZE,
 * D3D_VA_BASE, D3D_NMETH, g_d3d_idx. The backend is libdxvk_android.so (DXVK + bridge); the host
 * (Java/native glue) must already have set the window + Vulkan loader on it. */
#include <dlfcn.h>
typedef struct {
    int (*init)(void *, uint64_t, uint32_t (*)(uint32_t), void (*)(uint32_t), void *(*)(void));
    uint32_t (*create)(uint32_t);
    uint32_t (*call)(uint32_t, const uint32_t *, uint32_t *, int *);
    uint32_t (*d3dx)(uint32_t, const uint32_t *, uint32_t *, int *);
    const char *(*last_error)(void);
    void *(*window_handle)(void);
} tfd_gfx_t;
static tfd_gfx_t gfx;
static int gfx_state;   /* 0 = not tried, 1 = ready, -1 = failed */

/* guest heap with free lists: the bridge allocates/releases lock staging buffers constantly.
   gfx_alloc/gfx_release are called from DXVK host threads as well as from the guest thread, so the free lists are locked,
   double releases are ignored and a corrupted list head is detected instead of being handed out as a buffer. */
static uint32_t gfx_free_list[32];
static volatile int gfx_lk;
static unsigned gfx_bad_n;
#define GFX_LOCK()   do { while (__atomic_exchange_n(&gfx_lk, 1, __ATOMIC_ACQUIRE)) { } } while (0)
#define GFX_UNLOCK() __atomic_store_n(&gfx_lk, 0, __ATOMIC_RELEASE)
static int gfx_ptr_ok(uint32_t p) { return p >= HEAP_START + 32u && p < g_heap_next && !(p & 15u); }
static uint32_t gfx_alloc(uint32_t n) {
    uint32_t sz = 32, c = 5;
    while (sz < n + 16u) { sz <<= 1; c++; }
    GFX_LOCK();
    if (gfx_free_list[c]) {
        uint32_t p = gfx_free_list[c];
        if (!gfx_ptr_ok(p)) {
            if (gfx_bad_n++ < 20) L("[gfxheap] corrupt free list c=%u head=0x%08X (dropped) from=0x%08X", c, p, g_cur_func);
            gfx_free_list[c] = 0;
        } else {
            uint32_t nx = MEM32(p);
            if (nx && !gfx_ptr_ok(nx)) { if (gfx_bad_n++ < 20) L("[gfxheap] corrupt next link c=%u node=0x%08X next=0x%08X (list cut) from=0x%08X", c, p, nx, g_cur_func); nx = 0; }
            gfx_free_list[c] = nx;
            GFX_UNLOCK();
            return p;
        }
    }
    GFX_UNLOCK();
    uint32_t b = galloc(sz);
    MEM32(b) = c;
    return b + 16u;
}
static void gfx_release(uint32_t p) {
    if (!p) return;
    if (!gfx_ptr_ok(p)) { if (gfx_bad_n++ < 20) L("[gfxheap] release of foreign pointer 0x%08X ignored from=0x%08X", p, g_cur_func); return; }
    uint32_t c = MEM32(p - 16u);
    if (c < 5 || c > 31) { if (gfx_bad_n++ < 20) L("[gfxheap] release with bad size class %u at 0x%08X ignored", c, p); return; }
    GFX_LOCK();
    if (gfx_free_list[c] == p) { GFX_UNLOCK(); if (gfx_bad_n++ < 20) L("[gfxheap] double release of 0x%08X ignored", p); return; }
    MEM32(p) = gfx_free_list[c];
    gfx_free_list[c] = p;
    GFX_UNLOCK();
}
static int gfx_init(void) {
    if (gfx_state) return gfx_state > 0;
    gfx_state = -1;
    const char *path = getenv("TFD_GFX_LIB"); if (!path) path = "libdxvk_android.so";
    void *h = dlopen(path, RTLD_NOW);
    if (!h) { L("[gfx] dlopen(%s) failed: %s", path, dlerror()); return 0; }
    *(void **)&gfx.init = dlsym(h, "tfd_gfx_init");
    *(void **)&gfx.create = dlsym(h, "tfd_gfx_create");
    *(void **)&gfx.call = dlsym(h, "tfd_gfx_call");
    *(void **)&gfx.d3dx = dlsym(h, "tfd_gfx_d3dx");
    *(void **)&gfx.last_error = dlsym(h, "tfd_gfx_last_error");
    *(void **)&gfx.window_handle = dlsym(h, "dxvkAndroidGetWindowHandle");
    if (!gfx.init || !gfx.create || !gfx.call || !gfx.d3dx || !gfx.last_error) { L("[gfx] backend exports missing"); return 0; }
    if (!gfx.init(g_arena, ARENA_SIZE, gfx_alloc, gfx_release, gfx.window_handle)) { L("[gfx] init failed: %s", gfx.last_error()); return 0; }
    {   /* widescreen: the bridge can add one extra display mode (the game then derives its aspect from it, see force_custom_aspect) and scale the render size */
        void (*set_mode)(uint32_t, uint32_t) = (void (*)(uint32_t, uint32_t))dlsym(h, "tf_d3d9_set_custom_mode");
        void (*set_scale)(uint32_t) = (void (*)(uint32_t))dlsym(h, "tf_d3d9_set_render_scale");
        unsigned cw = 1600, chh = 720;                          /* default 20:9 for 2400x1080 phones; config.txt TFD_CUSTOM_MODE=WxH or =0 (off) */
        const char *cm = getenv("TFD_CUSTOM_MODE");
        if (cm && cm[0]) { if (cm[0] == '0' && !cm[1]) cw = chh = 0; else if (sscanf(cm, "%ux%u", &cw, &chh) != 2) { cw = 1600; chh = 720; } }
        if (set_mode && cw) { set_mode(cw, chh); L("[gfx] custom display mode %ux%u (config.txt TFD_CUSTOM_MODE=0 disables)", cw, chh); }
        const char *rs = getenv("TFD_RENDER_SCALE");            /* 50, 67 or 100 (percent of the mode) */
        if (set_scale && rs && rs[0]) { set_scale((uint32_t)atoi(rs)); L("[gfx] render scale %s%%", rs); }
    }
    gfx_state = 1;
    L("[gfx] backend ready (%s)", path);
    return 1;
}
static void xa_report(void);   /* defined with the XAudio2 code further down */
/* profiler: wall time inside the D3D9 bridge (DXVK) vs idle (all guest threads asleep) vs the rest (guest code), reported every 3 s */
static uint64_t prof_br_ns, prof_br_n, prof_t0, prof_idle0, prof_m_ns[1024], prof_m_n[1024];
static void prof_report(uint64_t now) {
    uint64_t wall = now - prof_t0, idle = g_prof_idle_ns - prof_idle0;
    unsigned top[6] = {0}; int nt = 0;
    for (unsigned i = 0; i < 1024; i++) {
        if (!prof_m_n[i]) continue;
        int k = nt < 6 ? nt++ : 5;
        if (k == 5 && nt == 6 && prof_m_ns[i] <= prof_m_ns[top[5]]) continue;
        top[k] = i;
        for (int j = k; j > 0 && prof_m_ns[top[j]] > prof_m_ns[top[j - 1]]; j--) { unsigned x = top[j]; top[j] = top[j - 1]; top[j - 1] = x; }
    }
    L("[prof] wall=%.0fms bridge=%.0fms (%llu calls) idle=%.0fms guest~%.0fms", wall / 1e6, prof_br_ns / 1e6, (unsigned long long)prof_br_n, idle / 1e6, (wall - prof_br_ns - idle) / 1e6);
    for (int k = 0; k < nt; k++) L("[prof]   m%u kind=%u meth=%u %.1fms x%llu", top[k], top[k] / D3D_NMETH, top[k] % D3D_NMETH, prof_m_ns[top[k]] / 1e6, (unsigned long long)prof_m_n[top[k]]);
    for (int pass = 0; pass < 4; pass++) {      /* top idle blame by thread slot */
        int bs = -1; for (int s = 0; s < MAXT; s++) if (g_prof_idle_slot[s] > 20000000ull && (bs < 0 || g_prof_idle_slot[s] > g_prof_idle_slot[bs])) bs = s;
        if (bs < 0) break;
        L("[prof]   idle slot=%d tid=%u start=0x%08X kind=%d h=0x%X nwait=%d %.0fms", bs, g_thr[bs].tid, g_thr[bs].start, g_thr[bs].wait_kind, g_thr[bs].wait_h, g_thr[bs].wait_n, g_prof_idle_slot[bs] / 1e6);
        g_prof_idle_slot[bs] = 0;
    }
    memset(g_prof_idle_slot, 0, sizeof g_prof_idle_slot);
    xa_report();
    memset(prof_m_ns, 0, sizeof prof_m_ns); memset(prof_m_n, 0, sizeof prof_m_n);
    prof_br_ns = prof_br_n = 0; prof_t0 = now; prof_idle0 = g_prof_idle_ns;
}
static uint32_t gfx_do(uint32_t va, const uint32_t *args, uint32_t *argc) {
    int fatal = 0; *argc = 0;
    uint64_t p0 = now_ns();
    uint32_t r = gfx.call(va, args, argc, &fatal);
    {   /* trace what the game sees for display modes / resets (first 80) */
        static unsigned nmode; unsigned mk = ((va - D3D_VA_BASE) >> 3) / D3D_NMETH, mm = ((va - D3D_VA_BASE) >> 3) % D3D_NMETH;
        if (nmode < 80 && mk == 1 && mm == 6) { nmode++; L("[d3d9-mode] count adapter=%u fmt=%u -> %u (from 0x%08X)", args[1], args[2], r, g_cur_func); }
        else if (nmode < 80 && mk == 1 && mm == 7 && args[4]) { nmode++; const uint32_t *m = (const uint32_t *)HP(args[4]); L("[d3d9-mode] enum adapter=%u fmt=%u idx=%u -> 0x%X %ux%u @%u fmt=%u", args[1], args[2], args[3], r, m[0], m[1], m[2], m[3]); }
        else if (nmode < 80 && mk == 2 && mm == 16 && args[1]) { nmode++; L("[d3d9] Reset requested %ux%u -> 0x%X (from 0x%08X)", MEM32(args[1]), MEM32(args[1] + 4), r, g_cur_func); }
    }
    { uint64_t p1 = now_ns(), dt = p1 - p0; unsigned mi = (va - D3D_VA_BASE) >> 3;
      prof_br_ns += dt; prof_br_n++;
      if (mi < 1024) { prof_m_ns[mi] += dt; prof_m_n[mi]++; }
      if (!prof_t0) { prof_t0 = p1; prof_idle0 = g_prof_idle_ns; }
      else if (p1 - prof_t0 >= 3000000000ull) prof_report(p1); }
    if (fatal) { L("[gfx] FATAL at 0x%08X from 0x%08X: %s", va, g_cur_func, gfx.last_error()); _exit(98); }
    return r;
}
/* returns 1 when it handled the call (always, in real mode) */
static int tfd_real_trampoline(void) {
    uint32_t args[16], argc = 0;
    if (gfx_state <= 0) { L("[gfx] method call without backend (idx %u)", g_d3d_idx); g_eax = 0; g_esp += 4; return 1; }
    for (int i = 0; i < 16; i++) args[i] = A(i);
    g_eax = gfx_do(D3D_VA_BASE + g_d3d_idx * 8u, args, &argc);
    g_esp += 4 + 4u * argc;
    return 1;
}
static uint32_t tfd_real_create(uint32_t sdk) {
    if (!gfx_init()) return 0;
    uint32_t r = gfx.create(sdk);
    L("[gfx] Direct3DCreate9(%u) -> 0x%08X", sdk, r);
    return r;
}
#define GFX_VA(kind, method) (D3D_VA_BASE + ((kind) * D3D_NMETH + (method)) * 8u)
/* D3DXCreateTexture(dev,w,h,mips,usage,fmt,pool,ppTex) -> Device::CreateTexture */
static uint32_t tfd_real_d3dx_texture(void) {
    if (gfx_state <= 0 && !gfx_init()) return 0x8876086Cu;
    uint32_t a[10] = {0}, argc = 0;
    uint32_t mips = A(3), fmt = A(5), pool = A(6);
    a[0] = A(0); a[1] = A(1); a[2] = A(2);
    a[3] = (mips == 0xFFFFFFFFu) ? 0 : mips;
    a[4] = A(4);
    a[5] = (fmt == 0 || fmt == 0xFFFFFFFFu) ? 21u : fmt;
    a[6] = (pool == 0xFFFFFFFFu) ? 1u : pool;
    a[7] = A(7); a[8] = 0;
    return gfx_do(GFX_VA(2, 23), a, &argc);
}
static uint32_t tfd_real_d3dx_tex_mem(void) {          /* 15 args, bridge op 6 */
    if (gfx_state <= 0 && !gfx_init()) return 0x8876086Cu;
    uint32_t a[16] = {0}, argc = 0; int fatal = 0;
    for (int i = 0; i < 15; i++) a[i] = A(i);
    uint32_t r = gfx.d3dx(6, a, &argc, &fatal);
    if (fatal) { L("[gfx] D3DX tex FATAL: %s", gfx.last_error()); _exit(98); }
    return r;
}
static uint32_t tfd_real_d3dx_cube_mem(void) {         /* 14 args; bridge op 7 takes (dev,data,size,ppCube) */
    if (gfx_state <= 0 && !gfx_init()) return 0x8876086Cu;
    uint32_t a[16] = {0}, argc = 0; int fatal = 0;
    a[0] = A(0); a[1] = A(1); a[2] = A(2); a[3] = A(13);
    uint32_t r = gfx.d3dx(7, a, &argc, &fatal);
    if (fatal) { L("[gfx] D3DX cube FATAL: %s", gfx.last_error()); _exit(98); }
    return r;
}

/* real controller state, fed by the Android host (touch overlay / gamepad) through tfd_pad_set() */
typedef struct { volatile uint32_t buttons, lt, rt; volatile int32_t lx, ly, rx, ry; } tfd_pad_t;
static tfd_pad_t g_pad;
void tfd_pad_set(uint32_t buttons, uint32_t lt, uint32_t rt, int32_t lx, int32_t ly, int32_t rx, int32_t ry) {
    g_pad.buttons = buttons; g_pad.lt = lt; g_pad.rt = rt; g_pad.lx = lx; g_pad.ly = ly; g_pad.rx = rx; g_pad.ry = ry;
}
