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
open(p, "w", encoding="utf-8").write(s)
print("patched", p)
