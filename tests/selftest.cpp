// EdgeClock self-test: deterministic, offline, no windows created.
// Compiles the real EdgeClock.cpp into this file (its WinMain is simply
// unused under -mconsole) and checks the logic that has bitten before:
// placement, taskbar overlap, time-format validation, Thai date names.
// Run via check.bat (stage 4), or:
//   g++ tests\selftest.cpp -o selftest.exe -mconsole -lgdi32 -luser32 -lgdiplus
//       -lcomdlg32 -lole32 -luuid -ldwmapi -lcomctl32 -luxtheme -static
//   (check.bat adds -O1 -D_FORTIFY_SOURCE=2 -fstack-protector-strong and UBSan.)
#include "../EdgeClock.cpp"
#include <initializer_list>

static int g_fail = 0;
#define CHECK(cond) do { if (!(cond)) { ++g_fail; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void SetMonitor(RECT mon, RECT work) { g_mon = mon; g_work = work; }

static bool TrayHides(int l, int t, int r, int b) {
    targetY = VisibleY();
    RECT tray = { l, t, r, b };
    return TrayCoversClock(tray);
}

int main() {
    const RECT mon = { 0, 0, 1920, 1080 };
    clockSize.cx = 63; clockSize.cy = 28;
    Config::offsetX = 0; Config::offsetY = 0;
    Config::taskbarThreshold = 4;

    // --- Placement: auto-hide taskbar (work area == monitor) -------------
    SetMonitor(mon, mon);
    Config::corner = 0; // bottom-right
    CHECK(ClockX() == 1857);
    CHECK(VisibleY() == 1052);
    CHECK(HiddenY() == 1080);
    Config::corner = 3; // top-left
    CHECK(ClockX() == 0);
    CHECK(VisibleY() == 0);
    CHECK(HiddenY() == -28);

    // --- Placement: always-visible bottom taskbar -> sits above it -------
    RECT work = { 0, 0, 1920, 1032 };
    SetMonitor(mon, work);
    Config::corner = 0;
    CHECK(VisibleY() == 1032 - 28);
    CHECK(HiddenY() == 1032);

    // --- Taskbar overlap ---------------------------------------------------
    SetMonitor(mon, mon);
    Config::corner = 0;
    CHECK(!TrayHides(0, 1078, 1920, 1126)); // auto-hidden: 2 px sliver on screen
    CHECK( TrayHides(0, 1032, 1920, 1080)); // raised bottom bar
    CHECK( TrayHides(1872, 0, 1920, 1080)); // raised RIGHT bar over a right corner
    CHECK(!TrayHides(0, 0, 48, 1080));      // raised left bar, clock is on the right
    Config::corner = 2;                     // top-right
    CHECK(!TrayHides(0, 1032, 1920, 1080)); // bottom bar cannot cover a top corner
    CHECK( TrayHides(0, 0, 1920, 48));      // top bar can

    // Negative offset pushes part of the clock below the screen edge. That
    // off-screen part must not "touch" the auto-hidden sliver (found on a real
    // setup with OffsetY = -6: the clock never came back).
    Config::corner = 0;
    Config::offsetY = -6.0f;
    CHECK(!TrayHides(0, 1078, 1920, 1138));
    CHECK( TrayHides(0, 1032, 1920, 1080));
    Config::offsetY = 0.0f;

    SetMonitor(mon, work);                  // always-visible bottom bar:
    Config::corner = 0;                     // clock sits beside it, never hides
    CHECK(!TrayHides(0, 1032, 1920, 1080));

    SetMonitor(mon, mon);
    Config::taskbarThreshold = 0;           // threshold 0: the sliver counts
    CHECK( TrayHides(0, 1078, 1920, 1126));
    Config::taskbarThreshold = 4;

    // --- Time formats --------------------------------------------------------
    CHECK( IsValidTimeFormat(L"%H:%M"));
    CHECK( IsValidTimeFormat(L"%#I:%M %p"));
    CHECK( IsValidTimeFormat(L"100%%"));
    CHECK(!IsValidTimeFormat(L""));
    CHECK(!IsValidTimeFormat(L"%"));
    CHECK(!IsValidTimeFormat(L"%#"));
    CHECK(!IsValidTimeFormat(L"%Q"));
    lstrcpyW(Config::timeFormat, L"%H:%M");    CHECK(!FormatHasSeconds());
    lstrcpyW(Config::timeFormat, L"%#S");      CHECK( FormatHasSeconds());
    lstrcpyW(Config::timeFormat, L"%c");       CHECK( FormatHasSeconds());

    // --- Localised day names -------------------------------------------------
    WCHAR out[64];
    lstrcpyW(Config::timeFormat, L"%a");
    Config::language = 2; ApplyLanguage();
    GetTime(out, 64);
    CHECK(out[0] >= 0x0E00 && out[0] <= 0x0E7F); // Thai block
    Config::language = 1; ApplyLanguage();
    GetTime(out, 64);
    CHECK(out[0] >= L'A' && out[0] <= L'Z');     // "Mon".."Sun"

    // --- Clamping ------------------------------------------------------------
    Config::monitorIndex = EC_MAX_MONITORS;     ClampConfig(); CHECK(Config::monitorIndex == EC_MAX_MONITORS);
    Config::monitorIndex = EC_MAX_MONITORS + 1; ClampConfig(); CHECK(Config::monitorIndex == 0);

    // --- Run key read ----------------------------------------------------------
    // A REG_SZ need not be NUL-terminated; one that filled IsStartupEnabled's
    // buffer overran the stack (caught by _FORTIFY_SOURCE, which check.bat sets).
    // HKCU is redirected to a scratch key so the real Run entry is untouched.
    // Every step is checked: if the redirect did not happen, the writes below
    // would clobber the user's real Run entry.
    HKEY scratch, run;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\EdgeClockSelftest", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &scratch, NULL) != ERROR_SUCCESS ||
        RegOverridePredefKey(HKEY_CURRENT_USER, scratch) != ERROR_SUCCESS ||
        RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &run, NULL) != ERROR_SUCCESS) {
        printf("FAIL: could not redirect HKCU for the Run-key test\n");
        return 1;
    }
    BYTE junk[4000];
    memset(junk, 'x', sizeof(junk));
    for (DWORD sz : { 1040u, 1042u, 4000u }) {
        RegSetValueExW(run, L"EdgeClock", 0, REG_SZ, junk, sz);
        CHECK(!IsStartupEnabled());
    }
    const WCHAR ok[] = L"\"C:\\Program Files\\EdgeClock\\EdgeClock.exe\"";
    RegSetValueExW(run, L"EdgeClock", 0, REG_SZ, (const BYTE*)ok, sizeof(ok));
    CHECK(IsStartupEnabled());
    DWORD notString = 1;
    RegSetValueExW(run, L"EdgeClock", 0, REG_DWORD, (const BYTE*)&notString, sizeof(notString));
    CHECK(!IsStartupEnabled());

    // --- Named presets (still under the redirected HKCU) ----------------------
    // Round trip through the registry, sorted listing, Language left out,
    // overwrite by name, delete.
    lstrcpyW(Config::fontName, L"Tahoma"); Config::fontSize = 32.5f; Config::corner = 2;
    Config::textColor = RGB(1, 2, 3);      Config::language = 2;
    CHECK(SavePreset(L"night"));
    Config::fontSize = 18.0f;
    CHECK(SavePreset(L"Day"));
    WCHAR names[kMaxPresets][32];
    CHECK(ListPresets(names, kMaxPresets) == 2);
    CHECK(!wcscmp(names[0], L"Day") && !wcscmp(names[1], L"night"));
    lstrcpyW(Config::fontName, L"Arial"); Config::fontSize = 10.0f; Config::corner = 0;
    Config::textColor = 0;                Config::language = 1;
    CHECK(LoadPreset(L"night"));
    CHECK(!wcscmp(Config::fontName, L"Tahoma") && Config::fontSize == 32.5f && Config::corner == 2);
    CHECK(Config::textColor == RGB(1, 2, 3));
    CHECK(Config::language == 1);           // a preset never switches the UI language
    CHECK(!LoadPreset(L"missing"));
    WCHAR bad[] = L"FontSize=99\r\n"; // no header: rejected, Config untouched
    CHECK(!ParseSettings(bad, true) && Config::fontSize == 32.5f);
    // Settings theme/accent are app preferences, like Language: in an export,
    // never in a preset.
    Config::uiTheme = 2; Config::uiAccent = 3;
    CHECK(SavePreset(L"night"));
    Config::uiTheme = 0; Config::uiAccent = 0;
    CHECK(LoadPreset(L"night") && Config::uiTheme == 0 && Config::uiAccent == 0);
    WCHAR exp[1024];
    Config::uiTheme = 2; Config::uiAccent = 3;
    FormatSettings(exp, 1024, true);
    Config::uiTheme = 0; Config::uiAccent = 0;
    CHECK(ParseSettings(exp, true) && Config::uiTheme == 2 && Config::uiAccent == 3);
    Config::uiTheme = 7; Config::uiAccent = -1; ClampConfig();
    CHECK(Config::uiTheme == 0 && Config::uiAccent == 0);
    CHECK(DeletePreset(L"night") && ListPresets(names, kMaxPresets) == 1);
    CHECK(!DeletePreset(L"night"));
    RegCloseKey(run);
    RegOverridePredefKey(HKEY_CURRENT_USER, NULL);
    RegCloseKey(scratch);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\EdgeClockSelftest");
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\EdgeClockSelftest");

    // Offset slider: every small offset reachable, round-trips, ends at +-100
    for (int v = -20; v <= 20; ++v) CHECK(OffsetFromSlider(SliderFromOffset(v)) == v);
    for (int p = -kOffsetSlide; p < kOffsetSlide; ++p) CHECK(OffsetFromSlider(p + 1) >= OffsetFromSlider(p));
    CHECK(OffsetFromSlider(kOffsetSlide) == 100 && OffsetFromSlider(-kOffsetSlide) == -100);
    CHECK(SliderFromOffset(4000) == kOffsetSlide && SliderFromOffset(-4000) == -kOffsetSlide);

    // Update check: tag parsing and ordering
    CHECK(ParseVersionTag("v1.12.1") == PackVersion(1, 12, 1));
    CHECK(ParseVersionTag("\":\"v2.0.10\",") == PackVersion(2, 0, 10));
    CHECK(ParseVersionTag("v1.13.0") > ParseVersionTag("v1.12.9"));
    CHECK(ParseVersionTag("v1.2.10") > ParseVersionTag("v1.2.9"));
    CHECK(ParseVersionTag("v1.12") == 0 && ParseVersionTag("1.2.3") == 0 && ParseVersionTag("v1.x.3") == 0);
    CHECK(ParseVersionTag("v1.300.0") == 0 && ParseVersionTag("v99999999.1.1") == 0);

    if (g_fail) { printf("%d check(s) failed\n", g_fail); return 1; }
    printf("selftest: all checks passed\n");
    return 0;
}
