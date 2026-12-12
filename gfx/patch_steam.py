#!/usr/bin/env python3
"""Usage: python3 patch_steam.py tfd_runtime.c   (works for x86 and android builds)
 - ISteamApps / ISteamUser stubs get the right argument counts and sane return values
   (BIsSubscribed*, BIsDlcInstalled -> true, GetCurrentGameLanguage -> "english", GetSteamID via sret pointer)
 - FindFirstFileExA / FileTimeToSystemTime are implemented (they were UNIMPLEMENTED)"""
import sys
p = sys.argv[1]
s = open(p, encoding="utf-8").read()
if "FindFirstFileExAG" in s:
    print("already patched"); sys.exit(0)
def sub(old, new):
    global s
    assert s.count(old) == 1, "pattern not unique/found: " + old[:70]
    s = s.replace(old, new)

sub("static void gzero(uint32_t va, uint32_t n);\nstatic uint64_t g_npresent;",
    "static void gzero(uint32_t va, uint32_t n);\nstatic void put64(uint32_t va, uint64_t v);\nstatic uint64_t g_npresent;")
sub("    g_esp += 4 + 4u * steam_argc[i][m];\n}",
    """    if (i == 0) {                                   /* ISteamApps */
        if (m == 0 || m == 6 || m == 7 || m == 19) g_eax = 1;  /* BIsSubscribed, BIsSubscribedApp, BIsDlcInstalled, BIsAppInstalled */\n        else if (m == 18) { uint32_t fb = A(1), fc = A(2); if (fb && fc > 8) { strcpy((char *)HP(fb), "C:\\\\TFD"); g_eax = 7; } }   /* GetAppInstallDir */\n        else if (m == 20 && A(0)) { put64(A(0), ({ const char *se = getenv(\"TFD_STEAMID\"); (se && *se) ? (uint64_t)strtoull(se, 0, 0) : 0x0110000100000001ull; })); g_eax = A(0); }   /* GetAppOwner (CSteamID via sret) */
        else if (m == 4 || m == 5) { static uint32_t lang2; if (!lang2) lang2 = gstr("english"); g_eax = lang2; }
    }
    if (i == 3) {                                   /* ISteamUser */
        if (m == 0 || m == 1) g_eax = 1;            /* GetHSteamUser, BLoggedOn */
        else if (m == 2 && A(0)) { put64(A(0), ({ const char *se = getenv(\"TFD_STEAMID\"); (se && *se) ? (uint64_t)strtoull(se, 0, 0) : 0x0110000100000001ull; })); g_eax = A(0); }   /* GetSteamID: CSteamID returned via hidden pointer */
    }
    g_esp += 4 + 4u * steam_argc[i][m];
}""")
sub("memcpy(steam_argc[5], dd, sizeof dd); }",
    "memcpy(steam_argc[5], dd, sizeof dd); }\n"
    "    /* ISteamApps: 6 BIsSubscribedApp(1) 7 BIsDlcInstalled(1) 8 GetEarliestPurchaseUnixTime(1) 11 BGetDLCDataByIndex(5) 12 InstallDLC(1) 13 UninstallDLC(1) 14 RequestAppProofOfPurchaseKey(1) 15 GetCurrentBetaName(2) 16 MarkContentCorrupt(1) 17 GetInstalledDepots(2) 18 GetAppInstallDir(3) 19 BIsAppInstalled(1) 20 GetAppOwner(sret 1) 21 GetLaunchQueryParam(1) */\n"
    "    { static const uint8_t ap[22] = {0,0,0,0,0,0,1,1,1,0,0,5,1,1,1,2,1,2,3,1,1,1}; memcpy(steam_argc[0], ap, sizeof ap); }\n"
    "    steam_argc[3][2] = 1;                       /* ISteamUser::GetSteamID has a hidden sret pointer */")
sub("static const hent HT[] = {",
    """I(FindFirstFileExAG) {
    char path[1100]; map_path((char *)HP(A(0)), path, sizeof path); resolve_ci(path);
    uint32_t fd = A(2); struct stat st;
    if (!fd || stat(path, &st) != 0) { g_last_error = 2; return 0xFFFFFFFFu; }
    gzero(fd, 320);
    MEM32(fd) = S_ISDIR(st.st_mode) ? 0x10u : 0x20u;
    uint64_t ft = ((uint64_t)st.st_mtime + 11644473600ull) * 10000000ull;
    put64(fd + 4, ft); put64(fd + 12, ft); put64(fd + 20, ft);
    MEM32(fd + 28) = (uint32_t)((uint64_t)st.st_size >> 32); MEM32(fd + 32) = (uint32_t)st.st_size;
    const char *b = strrchr(path, '/'); b = b ? b + 1 : path;
    strncpy((char *)HP(fd + 44), b, 259);
    return 0x7E110001u;
}
I(FileTimeToSystemTimeG) {
    uint64_t ft; memcpy(&ft, HP(A(0)), 8);
    time_t t = (time_t)(ft / 10000000ull) - 11644473600ll; struct tm tm; gmtime_r(&t, &tm);
    uint16_t *w = (uint16_t *)HP(A(1));
    w[0] = (uint16_t)(tm.tm_year + 1900); w[1] = (uint16_t)(tm.tm_mon + 1); w[2] = (uint16_t)tm.tm_wday; w[3] = (uint16_t)tm.tm_mday;
    w[4] = (uint16_t)tm.tm_hour; w[5] = (uint16_t)tm.tm_min; w[6] = (uint16_t)tm.tm_sec; w[7] = (uint16_t)((ft / 10000ull) % 1000ull);
    return 1;
}

static const hent HT[] = {""")
sub('    { "FlushFileBuffers", 1, 0, i_Ret1 },\n',
    '    { "FlushFileBuffers", 1, 0, i_Ret1 },\n    { "FindFirstFileExA", 6, 0, i_FindFirstFileExAG }, { "FileTimeToSystemTime", 2, 0, i_FileTimeToSystemTimeG },\n')
sub("static void gsched(void) {\n    gthr_ensure();\n",
    "static void gsched(void) {\n    gthr_ensure();\n    static int xa_sp = -1; if (xa_sp < 0) { const char *xe = getenv(\"TFD_XA_PUMP\"); xa_sp = (xe && *xe == '1'); }\n    if (xa_sp && g_cur_t == 0 && g_thr[0].state == 1) { static uint64_t xa_last; uint64_t xn = now_ns(); if (xn - xa_last > 4000000ull) { xa_last = xn; xa_pump_all(); } }   /* keep Wwise's XAudio2 callbacks flowing (main thread only) */\n")

# --- dump the guest state when the game calls UnhandledExceptionFilter (e.g. /GS cookie failure -> 0xC0000409) ---
sub("I(SetUnhandledExceptionFilter) { return 0; }", "static void tfd_dump_state(const char *why);\nI(SetUnhandledExceptionFilter) { return 0; }")
sub("I(UnhandledExceptionFilter)    { return 1; }", "I(UnhandledExceptionFilter)    { tfd_dump_state(\"UnhandledExceptionFilter\"); return 1; }")
sub("static void on_fault(int sig, siginfo_t *si, void *uc) {", """static void tfd_dump_state(const char *why) {
    L("[state] %s guest_func=0x%08X thread=%d", why, g_cur_func, g_cur_t);
    L("  eax=%08X ecx=%08X edx=%08X ebx=%08X esp=%08X ebp=%08X esi=%08X edi=%08X", g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi);
    if (g_esp >= 0x1000u && g_esp < ARENA_SIZE - 256u) for (int k = 0; k < 24; k++) L("    [esp+%02X] = %08X", k * 4, MEM32(g_esp + k * 4));
    dump_fring(g_cur_t, 40);
    L("  code-looking stack words (likely return chain):");
    for (uint32_t a = g_esp, n = 0; a >= STACK_LO && a < STACK_HI - 4 && a < g_esp + 0x1000 && n < 24; a += 4) {
        uint32_t v = MEM32(a);
        if (v >= 0x002D1000u && v < 0x007A4000u) { L("    [esp+%03X] = %08X", a - g_esp, v); n++; }
    }
    L("  last imports:");
    for (unsigned k = 0; k < 16 && k < g_ring_n; k++) { unsigned idx = g_ring[(g_ring_n - 1 - k) & 31]; L("    %s!%s", tfd_imp_table[idx].dll, tfd_imp_table[idx].name); }
    L("  last indirect calls (target <- caller):");
    for (int k = 0; k < 16; k++) { uint32_t i = (g_icall_trace_idx - 1 - (uint32_t)k) & (ICALL_TRACE_SIZE - 1); if (g_icall_trace[i]) L("    0x%08X <- 0x%08X", g_icall_trace[i], g_icall_from[i]); }
}

static void on_fault(int sig, siginfo_t *si, void *uc) {""")
open(p, "w", encoding="utf-8").write(s)
print("patched", p)
