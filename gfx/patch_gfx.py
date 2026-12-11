#!/usr/bin/env python3
"""Usage: python3 patch_gfx.py tfd_runtime.c   (edits in place; keep tfd_gfx_glue.inc next to it)
Adds the TFD_REAL_D3D9 build mode; the default (null renderer) build is unchanged."""
import sys
p = sys.argv[1]
s = open(p, encoding="utf-8").read()
if "TFD_REAL_D3D9" in s:
    print("already patched"); sys.exit(0)
def sub(old, new):
    global s
    assert s.count(old) == 1, "pattern not unique/found: " + old[:60]
    s = s.replace(old, new)
sub("#define D3D_NCLASS  8", "#ifdef TFD_REAL_D3D9\n#define D3D_NCLASS  18\n#else\n#define D3D_NCLASS  8\n#endif")
sub("static void d3d_trampoline(void) {\n    unsigned i = g_d3d_idx, cls = i / D3D_NMETH, m = i % D3D_NMETH;\n",
    "#ifdef TFD_REAL_D3D9\n#include \"tfd_gfx_glue.inc\"\n#endif\nstatic void d3d_trampoline(void) {\n    unsigned i = g_d3d_idx, cls = i / D3D_NMETH, m = i % D3D_NMETH;\n#ifdef TFD_REAL_D3D9\n    if (tfd_real_trampoline()) return;\n#endif\n")
sub("I(Direct3DCreate9) {\n", "I(Direct3DCreate9) {\n#ifdef TFD_REAL_D3D9\n    return tfd_real_create(A(0));\n#endif\n")
sub("I(D3DXCreateTextureG) {", "I(D3DXCreateTextureG) {\n#ifdef TFD_REAL_D3D9\n    return tfd_real_d3dx_texture();\n#endif")
sub("I(D3DXCreateTexFromMemG) {", "I(D3DXCreateTexFromMemG) {\n#ifdef TFD_REAL_D3D9\n    return tfd_real_d3dx_tex_mem();\n#endif")
sub("I(D3DXCreateCubeFromMemG) {", "I(D3DXCreateCubeFromMemG) {\n#ifdef TFD_REAL_D3D9\n    return tfd_real_d3dx_cube_mem();\n#endif")

# --- scripted headless input is disabled in the real (Android) build ---
sub("#define D3D_NCLASS  8\n#endif", "#define D3D_NCLASS  8\n#endif\n#ifdef TFD_REAL_D3D9\n#define TFD_NO_SCRIPT 1\n#else\n#define TFD_NO_SCRIPT 0\n#endif")
sub("if (cb == 256 && g_npresent >= 2600 && (g_npresent % 400) < 20) {", "if (!TFD_NO_SCRIPT && cb == 256 && g_npresent >= 2600 && (g_npresent % 400) < 20) {")
sub("    uint32_t idx = A(0), st = A(1);\n    if (idx != 0 || !st) return 1167;\n",
    "    uint32_t idx = A(0), st = A(1);\n    if (idx != 0 || !st) return 1167;\n#ifdef TFD_REAL_D3D9\n    { static uint32_t pk2; uint8_t *pp = (uint8_t *)HP(st); gzero(st, 16); MEM32(st) = ++pk2; MEM16(st + 4) = (uint16_t)g_pad.buttons; pp[6] = (uint8_t)g_pad.lt; pp[7] = (uint8_t)g_pad.rt; MEM16(st + 8) = (uint16_t)g_pad.lx; MEM16(st + 10) = (uint16_t)g_pad.ly; MEM16(st + 12) = (uint16_t)g_pad.rx; MEM16(st + 14) = (uint16_t)g_pad.ry; return 0; }\n#endif\n")
# --- Steam layout keeps movie/, movie_logo/, sound/ inside data/: fall back to <root>/data/<rel> ---
sub("    int fd = open(path, fl, 0644);\n    if (fd < 0 && wr && !(fl & O_CREAT)) { fd = open(path, O_RDONLY); }",
    "    int fd = open(path, fl, 0644);\n    if (fd < 0 && errno == ENOENT && !(fl & O_CREAT)) {\n        size_t gl = strlen(groot());\n        if (!strncmp(path, groot(), gl) && path[gl] == '/' && strncasecmp(path + gl + 1, \"data/\", 5)) {\n            char alt[1100]; snprintf(alt, sizeof alt, \"%s/data/%s\", groot(), path + gl + 1); resolve_ci(alt);\n            int e0 = errno; int fd2 = open(alt, fl, 0644);\n            if (fd2 >= 0) { fd = fd2; strncpy(path, alt, 1099); path[1099] = 0; } else errno = e0;\n        }\n    }\n    if (fd < 0 && wr && !(fl & O_CREAT)) { fd = open(path, O_RDONLY); }")
open(p, "w", encoding="utf-8").write(s)
print("patched", p)
