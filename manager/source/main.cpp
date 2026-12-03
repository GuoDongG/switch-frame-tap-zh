/*
 * Switch Frame Tap - the manager app (hbmenu). Settings, status and a setup
 * check for the streaming sysmodule, in the spirit of SysDVR's settings app.
 *
 *  - Settings live in sdmc:/config/switch-frame-tap/config.ini (the format
 *    tier4/applet-mitm/source/applet_mitm_armfile.hpp BuildReleaseArm reads).
 *    Every change is written at once and, if the sysmodule is running, it is
 *    told to reload (sftap command 2): a stream in progress restarts with it.
 *  - Stream on/off goes through sftap (command 1) when the sysmodule runs,
 *    else the file it reads at boot (stream-off).
 *  - Start with the console: the launcher's flags/boot2.flag (v0.7.13: the
 *    donor, C21, starts the sysmodule once the system has booted).
 *
 * SDL2 for drawing (ui.hpp: v0.7.14's look, the PC viewer's theme - a sidebar
 * of pages, rounded cards, switches), the console's own shared fonts through
 * SDL2_ttf, libnx pad/touch for input. tools/manager-preview draws the same
 * screens on a PC.
 *
 * Modified 2026-12-03: Simplified Chinese localization, PlSharedFontType_ChineseSimplified
 * support, CJK wrapping, and sdmc:/config/switch-frame-tap/lang/zh-Hans.json loading.
 */
#include <switch.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <SDL2/SDL_image.h>
#include <sys/stat.h>
#include <dirent.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <functional>
#include "../../common/sound_patch.hpp"
#include "../../tier4/applet-mitm/source/shot_buttons.hpp"
#include "i18n.hpp"
#ifdef SFT_PREVIEW
#include "preview_extras.hpp"   /* tools/manager-preview: the PC preview's stand-ins */
#else
#include "extras.hpp"
#endif
#include "ui.hpp"

namespace {

    constexpr const char *AppVersion  = "0.7.23";
    constexpr u64 ModuleTid           = 0x0100000000000C20ull;
    constexpr const char *ModuleDir   = "sdmc:/atmosphere/contents/0100000000000C20";
    constexpr const char *ModuleNsp   = "sdmc:/atmosphere/contents/0100000000000C20/exefs.nsp";
    /* v0.7.13: the launcher (the donor, C21) holds the boot flag and starts the
     * sysmodule once the system has booted; C20's own flag is an older install's */
    constexpr const char *BootFlag    = "sdmc:/atmosphere/contents/0100000000000C21/flags/boot2.flag";
    constexpr const char *OldBootFlag = "sdmc:/atmosphere/contents/0100000000000C20/flags/boot2.flag";
    constexpr const char *LauncherDir = "sdmc:/atmosphere/contents/0100000000000C21";
    constexpr const char *LauncherTxt = "sdmc:/config/switch-frame-tap/launcher.txt";
    constexpr const char *ConfigDir   = "sdmc:/config/switch-frame-tap";
    constexpr const char *ConfigIni   = "sdmc:/config/switch-frame-tap/config.ini";
    constexpr const char *StreamOff   = "sdmc:/config/switch-frame-tap/stream-off";
    constexpr const char *ExclFile    = "sdmc:/config/switch-frame-tap/excluded.txt";

    /* v0.1.1b: the never-attach list (one hex program id per line) */
    size_t CountExcluded() {
        size_t n = 0;
        if (FILE *f = std::fopen(ExclFile, "rb")) {
            char line[64];
            while (std::fgets(line, sizeof(line), f)) { if (std::strlen(line) >= 16) { ++n; } }
            std::fclose(f);
        }
        return n;
    }
    constexpr const char *TestArmFile = "sdmc:/applet-mitm.armed";
    constexpr const char *ShotDir     = "sdmc:/switch/switch-frame-tap/screenshots";

    /* v0.7.11: the system's screenshot folder, as the sysmodule found it
     * (Nintendo/Album, or the redirected one under emuMMC) */
    std::string AlbumRoot() {
        std::string r = "sdmc:/Nintendo/Album";
        if (FILE *f = std::fopen("sdmc:/config/switch-frame-tap/album_path.txt", "rb")) {
            char b[0x110] = "";
            if (std::fgets(b, sizeof(b), f)) {
                std::string l = b;
                while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) { l.pop_back(); }
                if (l.rfind("sdmc:/", 0) == 0) { r = l; }
            }
            std::fclose(f);
        }
        return r;
    }

    std::string BaseName(const std::string &p) { const size_t k = p.rfind('/'); return k == std::string::npos ? p : p.substr(k + 1); }

    /* when it was taken, as YYYYMMDDHHMMSSnn, from either name:
     * "2026-09-29_17-27-10.png" or "2026092917271000-SwitchFrameTap.png" */
    std::string ShotKey(const std::string &path) {
        const std::string f = BaseName(path);
        if (f.size() >= 23 && f[10] == '_') {
            std::string k;
            for (char c : f.substr(0, 19)) { if (c >= '0' && c <= '9') { k += c; } }
            return k + (f.size() > 23 ? f.substr(19, f.size() - 23) : "00");
        }
        return f.substr(0, 16);
    }

    /* the screenshots, newest first: Switch Frame Tap's folder and (v0.7.11)
     * the ones saved next to the system's, Album/YYYY/MM/DD/*-SwitchFrameTap.png */
    std::vector<std::string> ListShots() {
        std::vector<std::string> v;
        auto scan = [&v](const std::string &dir, const char *suffix) {
            if (DIR *d = opendir(dir.c_str())) {
                const size_t sl = std::strlen(suffix);
                while (dirent *e = readdir(d)) {
                    const size_t n = std::strlen(e->d_name);
                    if (n > sl && std::strcmp(e->d_name + n - sl, suffix) == 0) { v.push_back(dir + "/" + e->d_name); }
                }
                closedir(d);
            }
        };
        auto subdirs = [](const std::string &dir) {
            std::vector<std::string> out;
            if (DIR *d = opendir(dir.c_str())) {
                while (dirent *e = readdir(d)) {
                    if (e->d_name[0] != '.' && std::strlen(e->d_name) <= 4 && std::isdigit(static_cast<unsigned char>(e->d_name[0]))) { out.push_back(dir + "/" + e->d_name); }
                }
                closedir(d);
            }
            return out;
        };
        scan(ShotDir, ".png");
        for (const auto &y : subdirs(AlbumRoot())) {
            for (const auto &m : subdirs(y)) {
                for (const auto &d : subdirs(m)) { scan(d, "-SwitchFrameTap.png"); }
            }
        }
        std::sort(v.begin(), v.end(), [](const std::string &a, const std::string &b) { return ShotKey(a) > ShotKey(b); });
        return v;
    }

    /* "2026-09-29  17:27:10", from either name */
    std::string ShotLabel(const std::string &path) {
        const std::string k = ShotKey(path);
        if (k.size() >= 14) {
            std::string l = k.substr(0, 4) + "-" + k.substr(4, 2) + "-" + k.substr(6, 2) + "  " + k.substr(8, 2) + ":" + k.substr(10, 2) + ":" + k.substr(12, 2);
            if (k.size() >= 16 && k.substr(14, 2) != "00") { l += " (" + k.substr(14, 2) + ")"; }
            if (BaseName(path).find("-SwitchFrameTap") != std::string::npos) { l += std::string("  ") + sftlang::Tr("Album", "相册"); }
            return l;
        }
        return BaseName(path);
    }

    bool FileExists(const char *p) { struct stat st; return stat(p, &st) == 0; }

    bool TouchFile(const char *p) {
        FILE *f = std::fopen(p, "wb");
        if (f == nullptr) { return false; }
        std::fclose(f);
        return true;
    }

    /* ---- the sysmodule's control service (applet_mitm_control.hpp) ------ */

    struct StreamStatus {
        u32 version, state, enabled, width, height, fps_x10, game_fps_x10, sessions;
        u32 shot_enabled, shots, shot_fails, reserved;     /* version 2 (M99) */
        u64 app_tid; u32 app_excluded, reserved3;          /* version 3 (v0.1.1b) */
    };

    Service g_sftap;
    bool g_sftap_open = false;

    bool ModuleRunning() {
        u64 pid = 0;
        return R_SUCCEEDED(pmdmntGetProcessId(&pid, ModuleTid));
    }

    /* only once the module's process exists: sm would otherwise defer the
     * request until someone registers "sftap" - forever, without the module */
    bool SftapConnect() {
        if (g_sftap_open) { return true; }
        if (!ModuleRunning()) { return false; }
        g_sftap_open = R_SUCCEEDED(smGetService(&g_sftap, "sftap"));
        return g_sftap_open;
    }

    bool SftapStatus(StreamStatus *st) {
        if (!SftapConnect()) { return false; }
        if (R_FAILED(serviceDispatchOut(&g_sftap, 0, *st))) { serviceClose(&g_sftap); g_sftap_open = false; return false; }
        return true;
    }

    bool SftapSetEnabled(bool on) {
        if (!SftapConnect()) { return false; }
        const u8 v = on ? 1 : 0;
        return R_SUCCEEDED(serviceDispatchIn(&g_sftap, 1, v));
    }

    void SftapReload() {
        if (SftapConnect()) { serviceDispatch(&g_sftap, 2); }
    }

    /* ---- settings (config.ini) ------------------------------------------ */

    const char *QualityName(int i) {
        switch (i) {
            case 0:  return sftlang::Tr("High", "高画质");
            case 1:  return sftlang::Tr("Medium", "中画质");
            default: return sftlang::Tr("Low", "低画质");
        }
    }
    const char *const ConnKeys[]      = { "usb", "webcam", "webcam-any", "network" };
    const char *ConnName(int i) {
        switch (i) {
            case 0:  return sftlang::Tr("USB - PC viewer", "USB — 电脑接收端");
            case 1:  return sftlang::Tr("USB - webcam (OBS)", "USB — 摄像头（OBS）");
            case 2:  return sftlang::Tr("USB - webcam (any app)", "USB — 摄像头（通用应用）");
            default: return sftlang::Tr("Network", "网络串流");
        }
    }
    constexpr int ConnCount = 4, ConnNetwork = 3;
    const char *const QualityKeys[]   = { "high", "medium", "low" };
    const int KeyframeFrames[]        = { 30, 60, 120, 240 };
    const char *KeyframeName(int i) {
        switch (i) {
            case 0:  return sftlang::Tr("Every 0.5 s", "每 0.5 秒");
            case 1:  return sftlang::Tr("Every second", "每 1 秒");
            case 2:  return sftlang::Tr("Every 2 s", "每 2 秒");
            default: return sftlang::Tr("Every 4 s", "每 4 秒");
        }
    }
    const int DelaySeconds[]          = { 5, 10, 20, 30, 60 };
    const char *ComboName(int i) {
        switch (i) {
            case 0:  return sftlang::Tr("L3 + R3 (click both sticks)", "L3 + R3（同时按下双摇杆）");
            case 1:  return sftlang::Tr("L + R + D-pad Down", "L + R + 十字键下");
            case 2:  return sftlang::Tr("ZL + ZR + D-pad Down", "ZL + ZR + 十字键下");
            case 3:  return sftlang::Tr("Minus + D-pad Down", "- 键 + 十字键下");
            default: return sftlang::Tr("Custom", "自定义组合键");
        }
    }
    constexpr int ComboCustom = 4;   /* v0.7.11: screenshot_custom */

    struct Settings {
        int quality = 0;        /* index into QualityKeys */
        int keyframe = 1;       /* index into KeyframeFrames */
        bool cap720 = false;
        bool scale1080 = false;
        bool mem_boost = false;   /* v0.7.20: memory at 1600 MHz while streaming */   /* v0.7.20 (#65): docked pictures between 720p and 1080p go up to 1080p */
        int delay = 2;          /* index into DelaySeconds */
        bool any_fw = false;
        bool shot = false;
        int shot_combo = 0;     /* index into ComboNames */
        uint32_t shot_mask = 0;   /* v0.7.11: the custom combo's buttons (HidNpadButton bits 0-15) */
        bool shot_capture = false;/* v0.7.11: ...and the Capture button */
        bool audio = true;      /* v0.3 */
        bool shot_album = false;  /* v0.7.11: screenshots next to the system's (Album) */
        bool detach_home = true;  /* v0.7.11 (PR #13): end the stream on HOME; kept when saving */
        bool screen_off = false;  /* v0.7.12: the console's screen dark while streaming */
        std::string early = "1";  /* v0.7.12: early_collect (1 / 0 / ab); kept when saving */
        int usb_gop = 240;        /* usb_keyframe_interval (0..250); kept when saving */
        bool home_menu = false;   /* v0.7.14: stream the HOME menu and system applets too (beta); from the next boot */
        bool overlays = false;    /* v0.7.14: the system overlays in the stream (beta); from the next boot */
        bool hb_docked = false;   /* v0.7.18: homebrew is told the console is docked (1080p); the next app started */
        bool viewer_input = false;/* v0.7.20: a controller on the viewer's PC plays the console; right away */
        bool update_betas = false;/* v0.7.14: "Check for updates" offers pre-releases too (this app's own key) */
        int conn = 0;           /* v0.7: connection - 0 USB (PC viewer), 1 USB webcam, 2 (v0.7.7) USB webcam NV12, 3 network; from the next boot */
    };

    bool IniGet(const std::string &ini, const char *key, std::string *out) {
        size_t i = 0;
        const size_t klen = std::strlen(key);
        while (i < ini.size()) {
            size_t e = ini.find('\n', i);
            if (e == std::string::npos) { e = ini.size(); }
            std::string line = ini.substr(i, e - i);
            i = e + 1;
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) { line.pop_back(); }
            size_t a = line.find_first_not_of(" \t");
            if (a == std::string::npos || line[a] == '#' || line[a] == ';' || line[a] == '[') { continue; }
            const size_t eq = line.find('=', a);
            if (eq == std::string::npos) { continue; }
            size_t kend = eq;
            while (kend > a && (line[kend - 1] == ' ' || line[kend - 1] == '\t')) { --kend; }
            if (kend - a != klen || line.compare(a, klen, key) != 0) { continue; }
            const size_t v = line.find_first_not_of(" \t", eq + 1);
            *out = v == std::string::npos ? "" : line.substr(v);
            return true;
        }
        return false;
    }

    Settings LoadSettings() {
        Settings s;
        std::string ini;
        if (FILE *f = std::fopen(ConfigIni, "rb")) {
            char buf[1024];
            size_t n;
            while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) { ini.append(buf, n); }
            std::fclose(f);
        }
        std::string v;
        if (IniGet(ini, "quality", &v)) { for (int i = 0; i < 3; ++i) { if (v == QualityKeys[i]) { s.quality = i; } } }
        if (IniGet(ini, "keyframe_interval", &v)) { for (int i = 0; i < 4; ++i) { if (std::atoi(v.c_str()) == KeyframeFrames[i]) { s.keyframe = i; } } }
        if (IniGet(ini, "max_resolution", &v)) { s.cap720 = v == "720"; }
        if (IniGet(ini, "scale_to_1080", &v)) { s.scale1080 = v == "1"; }
        if (IniGet(ini, "memory_boost", &v)) { s.mem_boost = v == "1"; }
        if (IniGet(ini, "start_delay", &v)) { for (int i = 0; i < 5; ++i) { if (std::atoi(v.c_str()) == DelaySeconds[i]) { s.delay = i; } } }
        if (IniGet(ini, "allow_untested_firmware", &v)) { s.any_fw = v == "1"; }
        if (IniGet(ini, "screenshot", &v)) { s.shot = v == "1"; }
        if (IniGet(ini, "screenshot_location", &v)) { s.shot_album = v == "album"; }
        if (IniGet(ini, "detach_on_home", &v)) { s.detach_home = v != "0"; }
        if (IniGet(ini, "screen_off", &v)) { s.screen_off = v == "1"; }
        if (IniGet(ini, "early_collect", &v) && (v == "0" || v == "1" || v == "ab")) { s.early = v; }
        if (IniGet(ini, "usb_keyframe_interval", &v) && !v.empty() && v.find_first_not_of("0123456789") == std::string::npos && v.size() <= 3 && std::atoi(v.c_str()) <= 250) { s.usb_gop = std::atoi(v.c_str()); }
        if (IniGet(ini, "audio", &v)) { s.audio = v != "0"; }
        if (IniGet(ini, "home_menu", &v)) { s.home_menu = v == "1"; }
        if (IniGet(ini, "overlays", &v)) { s.overlays = v == "1"; }
        if (IniGet(ini, "homebrew_docked", &v)) { s.hb_docked = v == "1"; }
        if (IniGet(ini, "viewer_input", &v)) { s.viewer_input = v == "1"; }
        if (IniGet(ini, "update_betas", &v)) { s.update_betas = v == "1"; }
        /* the v0.4-v0.7 keys first, then the one that replaced them */
        if (IniGet(ini, "usb_mode", &v) && v == "webcam") { s.conn = 1; }
        if (IniGet(ini, "network", &v) && v == "1") { s.conn = ConnNetwork; }
        if (IniGet(ini, "connection", &v)) { s.conn = v == "network" ? ConnNetwork : v == "webcam-any" ? 2 : v == "webcam" ? 1 : 0; }
        if (IniGet(ini, "screenshot_buttons", &v)) { const int k = std::atoi(v.c_str()); if (k >= 0 && k <= ComboCustom) { s.shot_combo = k; } }
        if (IniGet(ini, "screenshot_custom", &v)) { s.shot_mask = sft::shotbuttons::Parse(v.c_str(), &s.shot_capture); }
        return s;
    }

    bool SaveSettings(const Settings &s) {
        mkdir("sdmc:/config", 0777);
        mkdir(ConfigDir, 0777);
        FILE *f = std::fopen(ConfigIni, "wb");
        if (f == nullptr) { return false; }
        char custom[96];
        sft::shotbuttons::Format(s.shot_mask, s.shot_capture, custom, sizeof(custom));
        std::fprintf(f,
            "# Switch Frame Tap settings - written by the manager app; editing by hand is fine.\n"
            "# quality: high | medium | low  (high: the best picture and the most USB bandwidth)\n"
            "quality = %s\n"
            "# keyframe_interval: frames between keyframes (60 = once a second at 60 fps)\n"
            "keyframe_interval = %d\n"
            "# usb_keyframe_interval: over USB, frames between keyframes when longer than keyframe_interval (at most 250;\n"
            "#                        the viewer asks for one when it needs it) | 0 = keyframe_interval over USB too\n"
            "usb_keyframe_interval = %d\n"
            "# max_resolution: 1080 (native) | 720\n"
            "max_resolution = %s\n"
            "# scale_to_1080: 1 = a docked picture between 720p and 1080p (Super Mario Odyssey's 1600x900) is scaled up\n"
            "#                to 1080p instead of down to 720p - more bandwidth and a frame more latency. Next stream.\n"
            "scale_to_1080 = %d\n"
            "# memory_boost: 1 = the memory runs at 1600 MHz (the docked speed) or more while a stream runs - heavy games\n"
            "#               copy faster at stock clocks; a little more battery. Next stream.\n"
            "memory_boost = %d\n"
            "# start_delay: seconds after boot before streaming can start\n"
            "start_delay = %d\n"
            "# allow_untested_firmware: 1 streams on firmware this version was not tested on\n"
            "allow_untested_firmware = %d\n"
            "# screenshot: 1 = a button combo saves a native-resolution PNG to /switch/switch-frame-tap/screenshots\n"
            "screenshot = %d\n"
            "# screenshot_buttons: 0 = L3 + R3, 1 = L + R + D-pad Down, 2 = ZL + ZR + D-pad Down, 3 = Minus + D-pad Down,\n"
            "#                     4 = screenshot_custom (A B X Y L R ZL ZR L3 R3 Plus Minus Up Down Left Right Capture)\n"
            "screenshot_buttons = %d\n"
            "screenshot_custom = %s\n"
            "# screenshot_location: app (/switch/switch-frame-tap/screenshots) | album (next to the system's screenshots,\n"
            "#                      Nintendo/Album/YYYY/MM/DD - under emuMMC its own Nintendo folder)\n"
            "screenshot_location = %s\n"
            "# detach_on_home: 1 = pressing HOME ends the stream and frees its memory | 0 = keep showing the paused game\n"
            "detach_on_home = %d\n"
            "# screen_off: 1 = the console's screen goes dark while a stream runs (back on when it stops, or with HOME)\n"
            "screen_off = %d\n"
            "# early_collect: 1 = send a finished 1080p frame without waiting for the next one | 0 = the old way | ab = test both\n"
            "early_collect = %s\n"
            "# audio: 1 = send the game's sound to the PC viewer\n"
            "audio = %d\n"
            "# connection: usb (the PC viewer over USB) | webcam (a USB camera for OBS; no sound) |\n"
            "#             webcam-any (an uncompressed USB camera for any camera app; no sound) |\n"
            "#             network (the PC viewer over Wi-Fi or the dock's LAN port - play docked). Read at boot.\n"
            "connection = %s\n"
            "# home_menu: 1 = also stream the HOME menu and the system applets when no game is on screen (beta). Read at boot.\n"
            "home_menu = %d\n"
            "# overlays: 1 = the volume bar, quick settings, power menu and Tesla/Ultrahand menus in the stream (beta). Read at boot.\n"
            "overlays = %d\n"
            "# homebrew_docked: 1 = homebrew started from the Homebrew Menu is told the console is docked, so apps that\n"
            "#                  choose their resolution from that draw at 1080p (beta). From the next app started.\n"
            "homebrew_docked = %d\n"
            "# viewer_input: 1 = a controller, keyboard or mouse on the PC plays the Switch through the PC viewer (an extra Pro Controller, beta)\n"
            "viewer_input = %d\n"
            "# update_betas: 1 = Check for updates in the app also offers betas (pre-releases)\n"
            "update_betas = %d\n",
            QualityKeys[s.quality], KeyframeFrames[s.keyframe], s.usb_gop, s.cap720 ? "720" : "1080", s.scale1080 ? 1 : 0, s.mem_boost ? 1 : 0,
            DelaySeconds[s.delay], s.any_fw ? 1 : 0, s.shot ? 1 : 0, s.shot_combo, custom, s.shot_album ? "album" : "app", s.detach_home ? 1 : 0, s.screen_off ? 1 : 0, s.early.c_str(),
            s.audio ? 1 : 0, ConnKeys[s.conn], s.home_menu ? 1 : 0, s.overlays ? 1 : 0, s.hb_docked ? 1 : 0, s.viewer_input ? 1 : 0, s.update_betas ? 1 : 0);
        std::fclose(f);
        return true;
    }


    /* ---- the pages ------------------------------------------------------- */

    /* Section: a group's title. Hero and Tiles: the home page's status card
     * and its small facts. The rest are cards: Info (a fact), Toggle (a
     * switch), Choice (< value >), Action (opens or does something). A card
     * with focus shows its help under it. */
    enum class Kind { Section, Hero, Tiles, Info, Toggle, Choice, Action };

    struct Tile {
        std::string label;
        std::function<std::string()> value;
        std::function<SDL_Color()> color;
    };

    struct Row {
        Kind kind;
        std::string label;
        std::function<std::string()> value;   /* Info, Choice, Action: the text on the right; Toggle: a note beside the switch */
        std::function<SDL_Color()> color;     /* that text's colour (nullptr: the default) */
        std::function<void(int)> change;      /* +1 / -1 (a Toggle flips); nullptr: nothing to change */
        std::string help;
        std::function<bool()> on;             /* Toggle */
        std::vector<Tile> tiles;              /* Tiles */
    };

    bool Selectable(const Row &r) { return r.kind != Kind::Section && r.kind != Kind::Hero && r.kind != Kind::Tiles; }

    Row Section(std::string label) { return { Kind::Section, std::move(label), nullptr, nullptr, nullptr, "", nullptr, {} }; }
    Row Info(std::string label, std::function<std::string()> value, std::function<SDL_Color()> color, std::string help) {
        return { Kind::Info, std::move(label), std::move(value), std::move(color), nullptr, std::move(help), nullptr, {} };
    }
    Row Toggle(std::string label, std::function<bool()> on, std::function<void(int)> change, std::string help,
               std::function<std::string()> note = nullptr, std::function<SDL_Color()> note_color = nullptr) {
        return { Kind::Toggle, std::move(label), std::move(note), std::move(note_color), std::move(change), std::move(help), std::move(on), {} };
    }
    Row Choice(std::string label, std::function<std::string()> value, std::function<void(int)> change, std::string help,
               std::function<SDL_Color()> color = nullptr) {
        return { Kind::Choice, std::move(label), std::move(value), std::move(color), std::move(change), std::move(help), nullptr, {} };
    }
    Row Action(std::string label, std::function<std::string()> value, std::function<void(int)> change, std::string help,
               std::function<SDL_Color()> color = nullptr) {
        return { Kind::Action, std::move(label), std::move(value), std::move(color), std::move(change), std::move(help), nullptr, {} };
    }

    struct Page {
        const char *name;
        std::vector<Row> rows;
        int sel = -1;
        float scroll = 0, target = 0;
        int seen_sel = -2;          /* the selection the scroll last followed */
    };

    bool g_open_gallery = false;
    bool g_record_combo = false;   /* v0.7.11: the custom screenshot combo's recording screen */
    const extras::Tool *g_pending_install = nullptr;   /* v0.7.5: Get extras - run from the main loop */
    int g_pending_update = 0;      /* v0.7.14: 1 check for an update, 2 install it - run from the main loop */

    struct App {
        Settings set = LoadSettings();
        StreamStatus st = {};
        bool running = false, have_status = false, installed = false, boot = false, test_install = false;
        bool stream_file_on = true;
        size_t shot_files = 0, excluded = 0;
        bool confirm_clear = false;
        sftsound::State sound = sftsound::State::Missing;   /* v0.7.4: the bundled dvr-patches */
        int confirm_extra = -1;                              /* v0.7.5: the Get extras row waiting for its second A */
        bool sound_changed = false;                          /* toggled since this app started: a restart applies it */
        u32 fw = 0;
        u64 ams = 0;
        std::string free_mem, others;                        /* v0.7.13: launcher.txt */
        std::string toast;
        u32 toast_frames = 0;
        /* v0.7.14: Switch Frame Tap's own updates (extras::CheckUpdate) */
        enum class Upd { Unknown, Latest, Found, Installed, Failed } upd = Upd::Unknown;
        extras::Release upd_rel;
        std::string upd_msg;
        bool confirm_update = false;
        std::vector<Page> pages;
        int page = 0;
        bool in_content = false;    /* the keys move in the page (else in the sidebar) */

        void Refresh() {
            installed = FileExists(ModuleNsp);
            boot = FileExists(BootFlag) || FileExists(OldBootFlag);
            test_install = FileExists(TestArmFile);
            stream_file_on = !FileExists(StreamOff);
            shot_files = ListShots().size();
            excluded = CountExcluded();
            sound = sftsound::Get();
            running = ModuleRunning();
            have_status = running && SftapStatus(&st);
        }

        /* v0.7.13: the launcher's view of this boot - the memory sysmodules
         * share, and which sysmodules use it */
        void ReadLauncher() {
            free_mem.clear();
            others.clear();
            if (FILE *f = std::fopen(LauncherTxt, "r")) {
                char b[2048] = {};
                const size_t n = std::fread(b, 1, sizeof(b) - 1, f);
                std::fclose(f);
                b[n] = 0;
                if (const char *m = std::strstr(b, "system memory ")) {
                    const long kb = std::strtol(m + 14, nullptr, 10);
                    char t[32];
                    std::snprintf(t, sizeof(t), "%.1f MB", kb / 1024.0);
                    free_mem = t;
                }
                if (const char *o = std::strstr(b, "others=")) {
                    others = o + 7;
                    if (const size_t nl = others.find('\n'); nl != std::string::npos) { others.resize(nl); }
                    for (size_t i = 0; (i = others.find("; ", i)) != std::string::npos; ) { others.replace(i, 2, "\n"); }
                }
            }
        }

        bool LowMemoryBoot() {
            if (FILE *f = std::fopen(LauncherTxt, "r")) {
                char b[1024] = {};
                const size_t n = std::fread(b, 1, sizeof(b) - 1, f);
                std::fclose(f);
                b[n] = 0;
                return std::strstr(b, "result=low-memory") != nullptr;
            }
            return false;
        }

        void Toast(const std::string &s) { toast = s; toast_frames = 180; }

        std::string CustomComboText() const {
            char b[96];
            sft::shotbuttons::Format(set.shot_mask, set.shot_capture, b, sizeof(b));
            if (b[0] == 0) { return sftlang::Tr("Custom (not recorded yet)", "自定义（尚未录制）"); }
            std::string t = b;
            for (size_t i = 0; (i = t.find('+', i)) != std::string::npos; i += 3) { t.replace(i, 1, " + "); }
            return t;
        }

        void Saved() {
            if (!SaveSettings(set)) { Toast(sftlang::Tr("Could not write config.ini", "无法写入 config.ini")); return; }
            if (test_install) { Toast(sftlang::Tr("Saved - but a test arm file is installed, so the sysmodule ignores config.ini", "已保存，但存在测试用 arm 文件，系统模块将忽略 config.ini")); return; }
            if (have_status) { SftapReload(); Toast(sftlang::Tr("Saved - the stream picks it up right away", "已保存，串流参数已立即生效")); }
            else { Toast(sftlang::Tr("Saved - used from the next boot", "已保存，将在下次开机后生效")); }
        }

        /* the settings the sysmodule reads at boot only */
        void SavedForBoot(const char *what_key, const char *what_zh) {
            if (!SaveSettings(set)) { Toast(sftlang::Tr("Could not write config.ini", "无法写入 config.ini")); return; }
            if (test_install) {
                Toast(sftlang::Tr("Saved - but a test arm file is installed, so the sysmodule ignores config.ini", "已保存，但存在测试用 arm 文件，系统模块将忽略 config.ini"));
            } else {
                Toast(sftlang::TrFmt("Saved - restart the console to {action}", "已保存，请重启主机以{action}",
                                     { { "{action}", sftlang::Tr(what_key, what_zh) } }));
            }
        }

        /* v0.4: the mode this boot is in (the sysmodule's word), else config.ini */
        int RunningConn() { return have_status ? ((st.reserved3 & 2) ? ConnNetwork : (st.reserved3 & 1) ? ((st.reserved3 & 8) ? 2 : 1) : 0) : set.conn; }
        bool RunningWebcam() { return RunningConn() == 1 || RunningConn() == 2; }
        bool RunningHomeMenu() { return have_status ? (st.reserved3 & 16) != 0 : set.home_menu; }   /* v0.7.14 */
        bool RunningOverlays() { return have_status ? (st.reserved3 & 32) != 0 : set.overlays; }     /* v0.7.14 */
        /* v0.7: the network transport this boot, and whether a viewer is on it */
        bool RunningNetwork() { return RunningConn() == ConnNetwork; }
        bool NetworkViewer() { return have_status && (st.reserved3 & 4) != 0; }
        std::string IpString() {
            u32 ip = 0;
            if (R_FAILED(nifmGetCurrentIpAddress(&ip)) || ip == 0) { return sftlang::Tr("offline", "未联网"); }
            char b[20];
            std::snprintf(b, sizeof(b), "%u.%u.%u.%u", ip & 0xFF, (ip >> 8) & 0xFF, (ip >> 16) & 0xFF, ip >> 24);
            return b;
        }

        /* the status card: what the sysmodule is doing, and what to do next */
        std::string StateTitle() {
            if (!installed) { return sftlang::Tr("Not installed", "未安装"); }
            if (!running) {
                if (!boot) { return sftlang::Tr("Off at boot", "开机未启用"); }
                return LowMemoryBoot() ? sftlang::Tr("Not started", "未能启动") : sftlang::Tr("Starting soon", "即将启动");
            }
            if (!have_status) { return sftlang::Tr("Running", "运行中"); }
            switch (st.state) {
                case 0: return sftlang::Tr("Starting", "正在启动");
                case 1: return sftlang::Tr("Off", "已关闭");
                case 2: return RunningWebcam() ? sftlang::Tr("Waiting for a camera app", "等待摄像头软件") : sftlang::Tr("Waiting for the viewer", "等待接收端连接");
                case 3: return sftlang::Tr("Waiting for a game", "等待游戏启动");
                case 4: return sftlang::Tr("Streaming", "正在串流");
                case 5: return sftlang::Tr("Encoder stalled", "编码器卡死");
                case 6: return sftlang::Tr("Test install", "测试安装模式");
                case 7: return sftlang::Tr("Firmware not tested", "固件未测试");
                case 8: return sftlang::Tr("Not streaming this app", "当前应用已排除");
                default: return sftlang::Tr("Unknown", "未知状态");
            }
        }

        std::string StateDetail() {
            if (!installed) { return sftlang::Tr("Copy the Switch Frame Tap zip to the SD card and restart the console.", "请将 Switch 端压缩包解压到 SD 卡根目录并重启主机。"); }
            if (!running) {
                if (!boot) { return sftlang::Tr("Turn on \"Start with the console\" below, then restart.", "请开启下方「开机自启」，然后重启主机。"); }
                return LowMemoryBoot() ? sftlang::Tr("Other sysmodules use the memory it needs - see Setup.", "其他系统模块占用了所需内存，请查看「安装检查」。")
                                       : sftlang::Tr("It starts about 30 seconds after boot, once the HOME menu is up.", "系统模块会在开机进入主菜单约 30 秒后启动。");
            }
            if (!have_status) { return sftlang::Tr("An older version answered - update the sysmodule.", "检测到旧版本系统模块响应，请更新文件。"); }
            switch (st.state) {
                case 0: return sftlang::Tr("It waits for a game.", "正在等待游戏启动。");
                case 1: return sftlang::Tr("Turn on \"Stream to PC\" below to stream again.", "开启下方「串流到电脑」即可恢复串流。");
                case 2:
                    if (RunningWebcam()) { return sftlang::Tr("Open a camera app on the PC (OBS, Camera, a browser) and pick Switch Frame Tap.", "请在电脑端打开摄像头软件（OBS / 系统相机 / 浏览器）并选择 Switch Frame Tap。"); }
                    if (RunningNetwork()) {
                        return sftlang::TrFmt("Open the viewer on the PC, set it to Network and connect to {ip}.",
                                              "请在电脑端打开接收端并切换到网络模式，连接到 {ip}。",
                                              { { "{ip}", IpString() } });
                    }
                    return sftlang::Tr("Open the viewer on the PC and connect the USB-C cable.", "请打开电脑接收端并通过 USB-C 数据线连接主机。");
                case 3: return sftlang::Tr("Start a game to stream it.", "启动任意游戏即可开始串流。");
                case 4: {
                    char res[32];
                    std::snprintf(res, sizeof(res), "%u x %u", st.width, st.height);
                    const char *via = NetworkViewer() ? sftlang::Tr(" over the network", "（网络模式）")
                                    : RunningWebcam() ? sftlang::Tr(" to the camera app", "（摄像头模式）")
                                    : sftlang::Tr(" over USB", "（USB 模式）");
                    return sftlang::TrFmt("{res}{via}", "{res} {via}", { { "{res}", res }, { "{via}", via } });
                }
                case 5: return sftlang::Tr("Restart the console to stream again.", "请重启 Switch 以恢复串流。");
                case 6: return sftlang::Tr("Live mode is not on in the test arm file.", "测试 arm 文件中未开启实时模式。");
                case 7: return sftlang::Tr("Streaming is off on this firmware - update Switch Frame Tap, or see Setup, Allow untested firmware.", "当前系统版本未经测试，请更新本软件或在「安装检查」中开启允许未测试固件。");
                case 8: return sftlang::Tr("It is on the never-streamed list (Stream, Apps never streamed).", "当前应用位于忽略列表中（可在「串流 -> 忽略串流的应用」中管理）。");
                default: return "";
            }
        }

        SDL_Color StreamColor() {
            if (!installed || (running && have_status && (st.state == 5 || st.state == 7))) { return ui::Bad; }
            if (!running || !have_status) { return ui::Warn; }
            if (st.state == 4) { return ui::Good; }
            return st.state == 1 ? ui::Faint : ui::Acc;
        }

        std::string ConnShort() {
            switch (RunningConn()) {
                case 1: return sftlang::Tr("Webcam (OBS)", "摄像头 (OBS)");
                case 2: return sftlang::Tr("Webcam (any app)", "摄像头 (通用)");
                case ConnNetwork: return std::string(sftlang::Tr("NetworkChip", "网络")) + "  " + IpString();
                default: return sftlang::Tr("USB", "USB");
            }
        }

        bool StreamOn() { return have_status ? st.enabled != 0 : stream_file_on; }

        void SetStream(bool on) {
            if (have_status) {
                if (!SftapSetEnabled(on)) { Toast(sftlang::Tr("The sysmodule did not answer", "系统模块无响应")); }
                else { Toast(on ? sftlang::Tr("Streaming turned on", "已开启串流") : sftlang::Tr("Streaming turned off", "已关闭串流")); }
            } else {
                mkdir("sdmc:/config", 0777);
                mkdir(ConfigDir, 0777);
                if (on) { std::remove(StreamOff); } else { TouchFile(StreamOff); }
                Toast(on ? sftlang::Tr("Streaming on from the next boot", "已设置为下次开机开启串流")
                         : sftlang::Tr("Streaming off from the next boot", "已设置为下次开机关闭串流"));
            }
        }

        void SetBoot(bool on) {
            if (!installed) { Toast(sftlang::Tr("The sysmodule is not installed", "尚未安装系统模块")); return; }
            std::remove(OldBootFlag);
            if (on) {
                mkdir(LauncherDir, 0777);
                mkdir((std::string(LauncherDir) + "/flags").c_str(), 0777);
                if (!TouchFile(BootFlag)) { Toast(sftlang::Tr("Could not write the boot flag", "无法写入开机启动标记")); return; }
            } else {
                std::remove(BootFlag);
            }
            Toast(on ? sftlang::Tr("Starts with the console from the next boot", "已启用开机自启（下次重启生效）")
                     : sftlang::Tr("Will not start at the next boot", "已关闭开机自启（下次重启生效）"));
        }

        std::string FwText() {
            char b[64];
            std::snprintf(b, sizeof(b), "%u.%u.%u%s", HOSVER_MAJOR(fw), HOSVER_MINOR(fw), HOSVER_MICRO(fw),
                          FwTested() ? "" : sftlang::Tr(" - untested", " - 未测试"));
            return b;
        }
        bool FwTested() { return HOSVER_MAJOR(fw) >= 21 && HOSVER_MAJOR(fw) <= 23; }
        std::string AmsText() {
            if (ams == 0) { return sftlang::Tr("UnknownVersion", "未知"); }
            char b[48];
            std::snprintf(b, sizeof(b), "%u.%u.%u", static_cast<u32>((ams >> 56) & 0xFF), static_cast<u32>((ams >> 48) & 0xFF), static_cast<u32>((ams >> 40) & 0xFF));
            return b;
        }

        static std::string Check(bool ok) { return ok ? sftlang::Tr("Installed", "已安装") : sftlang::Tr("Not found", "未找到"); }

        void Build() {
            pages.clear();
            ReadLauncher();
            const std::string boot_help = sftlang::Tr(
                "boot_help",
                "控制是否随开机启动（进入主菜单约 30 秒后运行，且需其他系统模块未耗尽共享内存）。修改后将在下次开机生效；若需彻底停用建议关闭此项。");

            /* ---- Home ---- */
            {
                Page p{ sftlang::Tr("Home", "主页"), {} };
                p.rows.push_back({ Kind::Hero, "", nullptr, nullptr, nullptr, "", nullptr, {} });
                p.rows.push_back(Toggle(sftlang::Tr("Stream to PC", "串流到电脑"), [this] { return StreamOn(); }, [this](int) { SetStream(!StreamOn()); },
                    sftlang::Tr("stream_toggle_help",
                                "关闭后系统模块将停止附加到游戏（金手指等工具可正常使用），不再发送画面与音频。与悬浮层中的串流开关同步，重启后记忆。")));
                p.rows.push_back(Toggle(sftlang::Tr("Start with the console", "开机自启"), [this] { return installed && boot; }, [this](int) { SetBoot(!boot); }, boot_help,
                    [this] { return installed ? std::string() : std::string(sftlang::Tr("Not installed", "未安装")); }, [] { return ui::Bad; }));
                p.rows.push_back({ Kind::Tiles, "", nullptr, nullptr, nullptr, "", nullptr, {
                    { sftlang::Tr("Firmware", "系统固件"), [this] { return FwText(); }, [this] { return FwTested() ? ui::Ink : ui::Warn; } },
                    { sftlang::Tr("Atmosphere", "大气层版本"), [this] { return AmsText(); }, nullptr },
                    { sftlang::Tr("Free memory at boot", "开机可用内存"), [this] { return free_mem.empty() ? std::string("-") : free_mem; }, nullptr },
                    { sftlang::Tr("ScreenshotsTile", "截图数量"), [this] {
                          char nb[24];
                          std::snprintf(nb, sizeof(nb), "%zu", shot_files);
                          return sftlang::TrFmt("{n} saved", "已存 {n} 张", { { "{n}", nb } });
                      }, nullptr },
                } });
                pages.push_back(std::move(p));
            }

            /* ---- Stream ---- */
            {
                Page p{ sftlang::Tr("StreamPage", "串流"), {} };
                p.rows.push_back(Choice(sftlang::Tr("Connection", "连接方式"), [this] {
                        std::string v = ConnName(set.conn);
                        if (have_status && RunningConn() != set.conn) { v += sftlang::Tr(" - after a restart", "（重启后生效）"); }
                        else if (set.conn == ConnNetwork) { v += "  " + IpString(); }
                        return v;
                    },
                    [this](int d) {
                        set.conn = (set.conn + (d > 0 ? 1 : ConnCount - 1)) % ConnCount;
                        SavedForBoot("switch the connection", "切换连接方式");
                    },
                    sftlang::Tr("connection_help",
                                "串流传输方式（同时仅启用一种）：USB — 电脑接收端（掌机模式，带音频且延迟最低）；USB — 摄像头 (OBS)（最高 1080p60 H.264，仅画面）；USB — 摄像头 (通用)（免驱未压缩画面，支持系统相机/浏览器/Discord/Zoom，720p25 或 432p60）；网络串流（通过 Wi-Fi 或底座网口连接电脑接收端，支持底座 1080p 游玩，需将接收端同样设为网络模式，建议有线网或强 5GHz Wi-Fi 配中画质）。修改需重启主机生效。"),
                    [this] { return (have_status && RunningConn() != set.conn) ? ui::Warn : ui::Ink; }));
                p.rows.push_back(Toggle(sftlang::Tr("Game audio", "游戏音频"), [this] { return set.audio; }, [this](int) { set.audio = !set.audio; Saved(); },
                    sftlang::Tr("audio_help",
                                "将游戏声音同步传输至电脑接收端（接收端按 M 可静音）。音频来自主机内置录屏功能（与 SysDVR 相同），禁止录屏的游戏需同时开启下方「禁录游戏声音补丁」才有声音。USB 摄像头模式受协议限制不包含音频。"),
                    [this] {
                        if (!set.audio || !have_status || st.version < 4) { return std::string(); }
                        switch (st.reserved & 0xFF) {
                            case 1: return std::string(sftlang::Tr("Playing", "播放中"));
                            case 2: return std::string(sftlang::Tr("Recorder unavailable", "录音通道不可用"));
                            case 3: return std::string(sftlang::Tr("Could not start", "未能启动音频"));
                            default: return std::string();
                        }
                    },
                    [this] { return (st.reserved & 0xFF) >= 2 ? ui::Warn : ui::Good; }));
                p.rows.push_back(Toggle(sftlang::Tr("Sound in no-record games", "禁录游戏声音补丁"), [this] { return sound == sftsound::State::On; },
                    [this](int) {
                        if (sound == sftsound::State::Missing) { Toast(sftlang::Tr("The patches are not on the SD card - reinstall the Switch Frame Tap zip", "SD 卡上未找到补丁文件，请重新安装整合包")); return; }
                        const bool on = sound != sftsound::State::On;
                        if (sftsound::Set(on)) { sound_changed = !sound_changed; Toast(on ? sftlang::Tr("On - restart the console to apply", "已开启 — 请重启主机以生效") : sftlang::Tr("Off - restart the console to apply", "已关闭 — 请重启主机以生效")); }
                        else { Toast(sftlang::Tr("Could not change it - check the SD card", "更改失败，请检查 SD 卡")); }
                    },
                    sftlang::Tr("sound_patch_help",
                                "部分游戏（如《任天堂明星大乱斗 特别版》）会禁用系统录屏导致无法获取音频。此项将启用随附的 dvr-patches（exelix11 制作）以解除限制。默认关闭，开关后需重启主机；若某游戏启用后崩溃（产生 0100000000000023 报错），请关闭此项。"),
                    [this] { return sound == sftsound::State::Missing ? std::string(sftlang::Tr("Not installed", "未安装")) : sound_changed ? std::string(sftlang::Tr("Restart to apply", "重启后生效")) : std::string(); },
                    [] { return ui::Warn; }));
                p.rows.push_back(Toggle(sftlang::Tr("Screen off while streaming", "串流时熄屏"), [this] { return set.screen_off; }, [this](int) { set.screen_off = !set.screen_off; Saved(); },
                    sftlang::Tr("screen_off_help",
                                "在电脑端游玩串流画面时自动熄灭 Switch 主机屏幕以省电；关闭接收端、按下 HOME 键或停止串流时立即亮屏。仅限掌机模式，不影响底座 TV 输出。")));
                p.rows.push_back(Action(sftlang::Tr("Apps never streamed", "忽略串流的应用"), [this] {
                        if (confirm_clear) { return std::string(sftlang::Tr("Press A to clear", "再按 A 清空列表")); }
                        char nb[24];
                        std::snprintf(nb, sizeof(nb), "%zu", excluded);
                        return sftlang::TrFmt("{n} apps", "{n} 个应用", { { "{n}", nb } });
                    },
                    [this](int) {
                        if (excluded == 0) { Toast(sftlang::Tr("No app is excluded", "当前没有已排除的应用")); return; }
                        if (!confirm_clear) { confirm_clear = true; return; }
                        confirm_clear = false;
                        std::remove(ExclFile);
                        if (have_status) { SftapReload(); }
                        Toast(sftlang::Tr("Every app is streamed again", "已清空，所有应用均可正常串流"));
                    },
                    sftlang::Tr("excluded_help",
                                "部分带防调试保护的自制或加密应用无法在调试挂钩下运行。运行此类应用时在悬浮插件中关闭「串流当前应用」，此后将不再附加它。按 A 可清空忽略列表。"),
                    [this] { return confirm_clear ? ui::Warn : ui::Dim; }));
                pages.push_back(std::move(p));
            }

            /* ---- Picture ---- */
            {
                Page p{ sftlang::Tr("Picture", "画面"), {} };
                p.rows.push_back(Choice(sftlang::Tr("Quality", "画质档位"), [this] { return std::string(QualityName(set.quality)); },
                    [this](int d) { set.quality = (set.quality + (d > 0 ? 1 : 2)) % 3; Saved(); },
                    sftlang::Tr("quality_help",
                                "高画质最清晰（高速 1080p 画面约 80 Mbps，电脑录制每分钟约 600 MB）；中画质码率约一半；低画质约三分之一且依旧清晰，720p 或慢节奏游戏占用更少。若传输或电脑解码卡顿可适当调低。")));
                p.rows.push_back(Choice(sftlang::Tr("Keyframes", "关键帧间隔"), [this] { return std::string(KeyframeName(set.keyframe)); },
                    [this](int d) { set.keyframe = (set.keyframe + (d > 0 ? 1 : 3)) % 4; Saved(); },
                    sftlang::Tr("keyframe_help",
                                "关键帧为完整画面帧，中间帧仅记录变化。关键帧更频繁则在花屏/丢包后恢复更快，间隔更长则更节省带宽。")));
                p.rows.push_back(Choice(sftlang::Tr("Maximum resolution", "最大分辨率"), [this] { return std::string(set.cap720 ? sftlang::Tr("720p", "720p") : sftlang::Tr("1080p (native)", "1080p（原生）")); },
                    [this](int) { set.cap720 = !set.cap720; Saved(); },
                    sftlang::Tr("max_res_help",
                                "1080p 将直接串流游戏在底座模式（或掌机配合 ReverseNX-RT）下渲染的原生画面；720p 会将其缩放降低带宽，且无需超频即可流畅运行。")));
                p.rows.push_back(Toggle(sftlang::Tr("Faster memory while streaming", "串流时提升内存频率"), [this] { return set.mem_boost; },
                    [this](int) { set.mem_boost = !set.mem_boost; Saved(); },
                    sftlang::Tr("mem_boost_help",
                                "串流期间将主机内存运行在 1600 MHz（底座默认频率）或更高，让重负载游戏帧拷贝更快、未超频时帧率更稳（略微增加耗电）。若你已手动超频更高则无影响。下次串流生效。")));
                p.rows.push_back(Toggle(sftlang::Tr("Scale other docked sizes up to 1080p", "将非标准底座画面放大至 1080p"), [this] { return set.scale1080; },
                    [this](int) { set.scale1080 = !set.scale1080; Saved(); },
                    sftlang::Tr("scale1080_help",
                                "部分游戏在底座模式下渲染介于 720p 与 1080p 之间的分辨率（如《超级马力欧 奥德赛》为 1600x900）。默认会降为 720p；开启后会放大至 1080p，大屏观感更好但增加带宽并多约 1 帧延迟。下次串流生效。")));
                pages.push_back(std::move(p));
            }

            /* ---- Screenshots ---- */
            {
                Page p{ sftlang::Tr("Screenshots", "截图"), {} };
                p.rows.push_back(Toggle(sftlang::Tr("Screenshot button", "原生截图快捷键"), [this] { return set.shot; }, [this](int) { set.shot = !set.shot; Saved(); },
                    sftlang::Tr("shot_toggle_help",
                                "在游戏中按下组合键即可将游戏当前渲染分辨率（底座或配合 ReverseNX-RT 为 1920x1080，掌机为 1280x720）的无损 PNG 原图保存到 SD 卡。无需连接电脑即可使用；如安装了 Ultrahand 会弹出保存通知。")));
                p.rows.push_back(Choice(sftlang::Tr("Buttons", "组合键"), [this] { return set.shot_combo == ComboCustom ? CustomComboText() : std::string(ComboName(set.shot_combo)); },
                    [this](int d) { set.shot_combo = (set.shot_combo + (d > 0 ? 1 : ComboCustom)) % (ComboCustom + 1); Saved(); },
                    sftlang::Tr("shot_buttons_help",
                                "同时按住这些按键触发截图。建议选择当前游戏不会用到的按键组合（L3 + R3 即双摇杆同时按下通常很少冲突）。选「自定义组合键」可使用下方录制功能。")));
                p.rows.push_back(Action(sftlang::Tr("Record your own buttons", "录制自定义按键"), [this] {
                        return set.shot_combo == ComboCustom ? std::string(sftlang::Tr("Press A, then hold them", "按 A 开始并长按组合键")) : std::string(sftlang::Tr("For Custom", "需选自定义模式"));
                    }, [](int) { g_record_combo = true; },
                    sftlang::Tr("shot_record_help",
                                "按 A 后请同时按住你想设定的按键并保持 2 秒即可录制完成。若要包含系统的「截图键（方形键）」，请使用下一项开关单独勾选（在此直接按下会误截本应用画面）。")));
                p.rows.push_back(Toggle(sftlang::Tr("Custom combo with Capture", "自定义组合包含截图键"), [this] { return set.shot_combo == ComboCustom && set.shot_capture; },
                    [this](int) { set.shot_combo = ComboCustom; set.shot_capture = !set.shot_capture; Saved(); },
                    sftlang::Tr("shot_capture_help",
                                "将 Switch 的方形「截图键」纳入自定义组合（例如 ZR + 截图键）。按下时系统仍会在相册保存自带 JPEG，因此会同时获得原生分辨率 PNG；也可仅开启此键不设其他组合键。")));
                p.rows.push_back(Choice(sftlang::Tr("Save to", "保存位置"), [this] { return std::string(set.shot_album ? sftlang::Tr("With the system's screenshots", "与系统相册放在一起") : sftlang::Tr("Switch Frame Tap folder", "Switch Frame Tap 专用目录")); },
                    [this](int) { set.shot_album = !set.shot_album; Saved(); },
                    sftlang::Tr("shot_save_to_help",
                                "选择 PNG 原图存放位置：系统相册目录（Nintendo/Album/年/月/日，虚拟系统下为其独立文件夹）方便连电脑统一整理，但系统「相册」不显示 PNG（可用下方截图浏览器查看）；专用目录为 /switch/switch-frame-tap/screenshots。")));
                p.rows.push_back(Action(sftlang::Tr("View screenshots", "浏览已保存截图"), [this] {
                        char nb[24];
                        std::snprintf(nb, sizeof(nb), "%zu", shot_files);
                        return sftlang::TrFmt("{n} saved", "已存 {n} 张", { { "{n}", nb } });
                    }, [](int) { g_open_gallery = true; },
                    sftlang::Tr("shot_view_help",
                                "浏览 SD 卡上已保存的原生 PNG 截图：按 A 全屏预览（左右键切换前后），按 Y 删除。")));
                p.rows.push_back(Info(sftlang::Tr("Taken this boot", "本次开机已截图"), [this] {
                        if (!have_status || st.version < 2) { return std::string("-"); }
                        char b[32], f[24];
                        std::snprintf(b, sizeof(b), "%u", st.shots);
                        if (st.shot_fails) {
                            std::snprintf(f, sizeof(f), "%u", st.shot_fails);
                            return sftlang::TrFmt("{n} ({fails} failed)", "{n} 张（{fails} 次失败）", { { "{n}", b }, { "{fails}", f } });
                        }
                        return sftlang::TrFmt("{n} shots", "{n} 张", { { "{n}", b } });
                    }, [this] { return (have_status && st.version >= 2 && st.shot_fails) ? ui::Warn : ui::Dim; },
                    sftlang::Tr("shot_count_help",
                                "统计本次开机以来保存的原生截图数量。每张 1080p 无压缩 PNG 原图体积约 6 MB。")));
                pages.push_back(std::move(p));
            }

            /* ---- Beta ---- */
            {
                Page p{ sftlang::Tr("Beta", "实验功能"), {} };
                p.rows.push_back(Section(sftlang::Tr("Read at boot - restart the console after a change", "开机读取设置 — 修改后需重启主机生效")));
                p.rows.push_back(Toggle(sftlang::Tr("Stream the HOME menu", "串流主菜单（HOME）"), [this] { return set.home_menu; },
                    [this](int) { set.home_menu = !set.home_menu; SavedForBoot("apply it", "使其生效"); },
                    sftlang::Tr("home_menu_help",
                                "在没有游戏运行时也可串流主菜单及系统界面：包括 HOME 主菜单、系统设置、选择用户、手柄设置、个人主页、相册及自制程序菜单（HBM）。暂不支持游戏外的系统音频。"),
                    [this] { return (have_status && RunningHomeMenu() != set.home_menu) ? std::string(sftlang::Tr("Restart to apply", "重启后生效")) : std::string(); },
                    [] { return ui::Warn; }));
                p.rows.push_back(Toggle(sftlang::Tr("Stream the overlays", "串流系统悬浮层"), [this] { return set.overlays; },
                    [this](int) { set.overlays = !set.overlays; SavedForBoot("apply it", "使其生效"); },
                    sftlang::Tr("overlays_help",
                                "将悬浮在游戏之上的系统浮层也一并串流：音量条、快捷设置（长按 HOME）、电源菜单（长按电源键）以及 Tesla / Ultrahand 菜单。每秒抓取 10–20 次，动态不如游戏顺滑。"),
                    [this] { return (have_status && RunningOverlays() != set.overlays) ? std::string(sftlang::Tr("Restart to apply", "重启后生效")) : std::string(); },
                    [] { return ui::Warn; }));
                /* v0.7.18 */
                p.rows.push_back(Section(sftlang::Tr("From the next app you start", "下次启动自制程序时生效")));
                p.rows.push_back(Toggle(sftlang::Tr("Homebrew in docked mode (1080p)", "自制程序底座模式（1080p）"), [this] { return set.hb_docked; },
                    [this](int) { set.hb_docked = !set.hb_docked; Saved(); },
                    sftlang::Tr("hb_docked_help",
                                "在通过按住 R 键启动游戏（Title Override）或桌面直装图标打开自制程序时，告知程序主机处于底座模式，让 SDL2 移植游戏或模拟器按 1080p 渲染并串流。请勿从「相册」入口使用，因相册入口可用内存不足以支持 1080p。")));
                /* v0.7.20 */
                p.rows.push_back(Section(sftlang::Tr("Right away", "立即生效")));
                p.rows.push_back(Toggle(sftlang::Tr("Controls from the viewer", "由接收端反控主机"), [this] { return set.viewer_input; },
                    [this](int) { set.viewer_input = !set.viewer_input; Saved(); },
                    sftlang::Tr("viewer_input_help",
                                "允许用电脑接收端上的手柄、键盘、鼠标（或安卓/TV 端手柄）控制 Switch：连接后主机端会多出一个虚拟 Pro 手柄，可在游戏与主菜单中操控。可在电脑端「手柄与键鼠」中调整映射；若游戏只认 P1，请在「手柄 > 更改握法/顺序」切换。需 0.7.20 及以上接收端。")));
                pages.push_back(std::move(p));
            }

            /* ---- Extras (v0.7.5: the optional tools, from their authors' GitHub releases) ---- */
            {
                Page p{ sftlang::Tr("Extras", "扩展工具"), {} };
                p.rows.push_back(Section(sftlang::Tr("Downloaded from each tool's GitHub release", "从各工具的官方 GitHub Release 下载安装")));
                auto extra = [this, &p](const extras::Tool *t, bool (*has)(), std::function<std::string()> note, std::function<std::string()> blocked, const char *help) {
                    const int idx = static_cast<int>(p.rows.size());
                    p.rows.push_back(Action(t->name, [this, idx, has, note, blocked] {
                            if (confirm_extra == idx) { return std::string(has() ? sftlang::Tr("A again: update", "再按 A：更新") : sftlang::Tr("A again: install", "再按 A：安装")); }
                            const std::string b = blocked();
                            if (!b.empty()) { return b; }
                            if (!has()) { return std::string(sftlang::Tr("Not installed", "未安装")); }
                            const std::string n = note();
                            return n.empty() ? std::string(sftlang::Tr("Installed", "已安装")) : n;
                        },
                        [this, idx, t, blocked](int) {
                            const std::string b = blocked();
                            if (!b.empty()) { Toast(b + sftlang::Tr(" - one overclock tool at a time: remove it first", " — 超频工具只能保留一个，请先移除另一个")); return; }
                            if (confirm_extra != idx) { confirm_extra = idx; return; }
                            confirm_extra = -1;
                            g_pending_install = t;
                        }, help,
                        [this, idx, has, note, blocked] {
                            if (confirm_extra == idx) { return ui::Warn; }
                            if (!blocked().empty() || !has()) { return ui::Dim; }
                            return note().empty() ? ui::Good : ui::Warn;
                        }));
                };
                auto none = [] { return std::string(); };
                extra(&extras::Ultrahand, extras::HasUltrahand, none, none,
                      sftlang::Tr("extra_ultrahand_help",
                                  "悬浮菜单框架（快捷键 L + 下 + 右摇杆）：运行 Switch Frame Tap 悬浮插件及「已保存截图」通知需安装它（含 nx-ovlloader，会替换旧版 Tesla Menu；已有设置保留）。来源 github.com/ppkantorski/Ultrahand-Overlay。"));
                extra(&extras::SaltyNX, extras::HasSaltyNX, none, none,
                      sftlang::Tr("extra_saltynx_help",
                                  "ReverseNX-RT 依赖的插件注入模块。注意它可能与部分游戏 Mod（如使用 Skyline 的大乱斗 Mod）冲突导致崩溃；若游戏闪退可尝试关闭 SaltyNX。来源 github.com/masagrator/SaltyNX。"));
                extra(&extras::ReverseNX, extras::HasReverseNX, none, none,
                      sftlang::Tr("extra_reversenx_help",
                                  "让游戏在掌机模式下按底座模式 1080p 渲染，配合 USB 串流即可获得 1080p 画面（在悬浮插件里切换）。依赖 SaltyNX，并非所有游戏都支持。来源 github.com/masagrator/ReverseNX-RT。"));
                extra(&extras::SysClk, extras::HasSysClk, none,
                      [] { return extras::HasHorizonOC() ? std::string(sftlang::Tr("Horizon OC is installed", "已安装 Horizon OC")) : std::string(); },
                      sftlang::Tr("extra_sysclk_help",
                                  "超频工具：将 CPU 调至 1785 MHz 可让 1080p 满帧 60 fps 串流（请在插件中调节）。sys-clk 与 Horizon OC 只能二选一。来源 github.com/retronx-team/sys-clk。"));
                extra(&extras::HorizonOC, extras::HasHorizonOC,
                      [] { return extras::HekateMissesHocKip() ? std::string(sftlang::Tr("Installed - Hekate needs its kip", "已安装 — Hekate 需配置 kip")) : std::string(); },
                      [] { return extras::HasSysClk() ? std::string(sftlang::Tr("sys-clk is installed", "已安装 sys-clk")) : std::string(); },
                      sftlang::Tr("extra_horizonoc_help",
                                  "超频上限更高的超频工具（支持 CPU/GPU/内存）。注意作者提示内存超频可能导致 NAND 或 SD 卡数据损坏，请先备份！会替换 atmosphere/exosphere.bin；Hekate 启动项需配 kip1=atmosphere/kips/hoc.kip 与 secmon=atmosphere/exosphere.bin。与 sys-clk 二选一。来源 github.com/Horizon-OC/Horizon-OC。"));
                pages.push_back(std::move(p));
            }

            /* ---- Setup ---- */
            {
                Page p{ sftlang::Tr("Setup", "安装检查"), {} };
                p.rows.push_back(Section(sftlang::Tr("What is on the SD card", "SD 卡安装状态检查")));
                auto check = [&p](const char *label, const char *path, bool needed, const char *help) {
                    p.rows.push_back(Info(label, [path] { return Check(FileExists(path)); },
                        [path, needed] { return FileExists(path) ? ui::Good : (needed ? ui::Bad : ui::Dim); }, help));
                };
                check(sftlang::Tr("Sysmodule", "系统模块"), ModuleNsp, true,
                      sftlang::Tr("setup_sysmodule_help", "atmosphere/contents/0100000000000C20/exefs.nsp — 核心串流后台模块。"));
                check(sftlang::Tr("Memory helper", "内存助手"), "sdmc:/atmosphere/contents/0100000000000C21/exefs.nsp", true,
                      sftlang::Tr("setup_donor_help",
                                  "atmosphere/contents/0100000000000C21/exefs.nsp — 开机后拉起系统模块，并在接收端连接期间借用小程序内存池，确保未串流时游戏手册、新闻和 eShop 正常可用。"));
                check(sftlang::Tr("Overlay", "悬浮插件"), "sdmc:/switch/.overlays/switch-frame-tap.ovl", false,
                      sftlang::Tr("setup_overlay_help",
                                  "switch/.overlays/switch-frame-tap.ovl — 可在游戏内随时开关串流、实验功能及掌机/底座分辨率切换（需配合 Ultrahand / Tesla 悬浮框架）。"));
                p.rows.push_back(Info(sftlang::Tr("System memory", "系统内存余量"),
                    [this] {
                        return free_mem.empty()
                             ? std::string(sftlang::Tr("Not measured this boot", "本次开机未记录"))
                             : sftlang::TrFmt("{mem} free before it started", "启动前剩余 {mem}", { { "{mem}", free_mem } });
                    }, nullptr,
                    sftlang::Tr("setup_mem_help",
                                "所有后台系统模块共用仅数 MB 的系统保留内存。剩余过少时会导致游戏黑屏或 Switch Frame Tap 无法自启（主机仍可正常开机），停用不用的后台模块即可释放空间。") +
                    (others.empty() ? std::string() : std::string(sftlang::Tr("setup_mem_others", "\n开机自启中的其他模块（按内存从大到小）：\n")) + others)));
                p.rows.push_back(Info(sftlang::Tr("Firmware", "系统固件"), [this] { return FwText(); }, [this] { return FwTested() ? ui::Dim : ui::Warn; },
                    sftlang::Tr("setup_fw_help",
                                "当前版本已在系统 21.x 至 23.x 上测试通过。若处于其他系统版本，需开启下方「允许未测试固件」后才会串流。")));
                p.rows.push_back(Info(sftlang::Tr("Atmosphere", "大气层版本"), [this] { return AmsText(); }, nullptr,
                    sftlang::Tr("setup_ams_help", "当前运行的 Atmosphère 虚拟/真实系统版本。")));
                p.rows.push_back(Info(sftlang::Tr("Install type", "安装模式"),
                    [this] { return std::string(test_install ? sftlang::Tr("Test (applet-mitm.armed)", "测试模式 (applet-mitm.armed)") : sftlang::Tr("Release", "正式版模式")); },
                    [this] { return test_install ? ui::Warn : ui::Dim; },
                    sftlang::Tr("setup_type_help",
                                "测试安装模式由 sdmc:/applet-mitm.armed 控制并会忽略 config.ini。日常正常使用请确保没有该文件。")));
                p.rows.push_back(Section(sftlang::Tr("Advanced", "高级选项")));
                p.rows.push_back(Choice(sftlang::Tr("Start delay after boot", "开机延迟启动"), [this] {
                        char sb[16];
                        std::snprintf(sb, sizeof(sb), "%d", DelaySeconds[set.delay]);
                        return sftlang::TrFmt("{s} s", "{s} 秒", { { "{s}", sb } });
                    },
                    [this](int d) { set.delay = (set.delay + (d > 0 ? 1 : 4)) % 5; Saved(); },
                    sftlang::Tr("setup_delay_help", "开机后等待多少秒再开始检测游戏并准备串流。修改后从下次开机起生效。")));
                p.rows.push_back(Toggle(sftlang::Tr("Allow untested firmware", "允许在未测试固件上运行"), [this] { return set.any_fw; }, [this](int) { set.any_fw = !set.any_fw; Saved(); },
                    sftlang::Tr("setup_any_fw_help",
                                "允许在未经验证的 Switch 系统版本下强行开启串流。部分版本可能正常工作，但也可能导致主机死机（需长按电源键硬关机）。下次开机生效。"), nullptr, nullptr));
                pages.push_back(std::move(p));
            }

            /* ---- Updates (v0.7.14) ---- */
            {
                Page p{ sftlang::Tr("Updates", "更新"), {} };
                p.rows.push_back(Section(sftlang::Tr("UpdatesSection", "从汉化仓库 GitHub Releases 检查更新")));
                p.rows.push_back(Action(sftlang::Tr("Check for updates", "检查更新"), [this] {
                        switch (upd) {
                            case Upd::Latest:    return std::string(sftlang::Tr("Up to date", "已是最新版本"));
                            case Upd::Found:     return sftlang::TrFmt("{tag} is available", "发现新版本 {tag}", { { "{tag}", upd_rel.tag } });
                            case Upd::Installed: return sftlang::TrFmt("{tag} installed", "已安装 {tag}", { { "{tag}", upd_rel.tag } });
                            case Upd::Failed:    return upd_msg;
                            default:             return std::string(sftlang::Tr("Not checked yet", "尚未检查"));
                        }
                    }, [](int) { g_pending_update = 1; },
                    sftlang::Tr("upd_check_help",
                                "向汉化仓库 GuoDongG/switch-frame-tap-zh 查询最新 Release（默认仅检查正式版，开启下方「包含测试版」后也会提示预览版）。需主机已联网。"),
                    [this] { return upd == Upd::Found ? ui::Good : upd == Upd::Failed ? ui::Warn : upd == Upd::Installed ? ui::Acc : ui::Dim; }));
                p.rows.push_back(Action(sftlang::Tr("Install the update", "下载并安装更新"), [this] {
                        if (upd == Upd::Installed) { return std::string(sftlang::Tr("Restart the console to finish", "请重启主机完成安装")); }
                        if (upd != Upd::Found) { return std::string("-"); }
                        return confirm_update ? sftlang::TrFmt("A again: install {tag}", "再按 A：确认安装 {tag}", { { "{tag}", upd_rel.tag } }) : upd_rel.tag;
                    }, [this](int) {
                        if (upd == Upd::Installed) { Toast(sftlang::Tr("Restart the console: hold POWER, Power Options, Restart", "请长按电源键 -> 电源选项 -> 重新启动")); return; }
                        if (upd != Upd::Found) { Toast(sftlang::Tr("Check for updates first", "请先执行检查更新")); return; }
                        if (!confirm_update) { confirm_update = true; return; }
                        confirm_update = false;
                        g_pending_update = 2;
                    },
                    sftlang::Tr("upd_install_help",
                                "从汉化仓库下载新版本 Switch 压缩包并覆盖到 SD 卡（自动保留个人配置，重启后生效）。"),
                    [this] { return confirm_update ? ui::Warn : upd == Upd::Found ? ui::Good : upd == Upd::Installed ? ui::Acc : ui::Dim; }));
                p.rows.push_back(Toggle(sftlang::Tr("Include betas", "包含测试版（Beta）"), [this] { return set.update_betas; },
                    [this](int) {
                        set.update_betas = !set.update_betas;
                        if (!SaveSettings(set)) { Toast(sftlang::Tr("Could not write config.ini", "无法写入 config.ini")); return; }
                        if (upd == Upd::Latest || upd == Upd::Found) { upd = Upd::Unknown; }
                        Toast(set.update_betas ? sftlang::Tr("Betas are offered too - check again", "已开启测试版检测 — 请重新检查更新")
                                               : sftlang::Tr("Only full releases are offered", "已恢复仅检查正式发布版"));
                    },
                    sftlang::Tr("upd_betas_help",
                                "测试版（预发布版）包含尚未进正式版的新特性，但测试不如正式版充分；关闭则只接收正式版本更新。")));
                p.rows.push_back(Info(sftlang::Tr("This version", "当前版本"), [] { return std::string(AppVersion) + sftlang::Tr(" (zh-Hans)", "（简体中文汉化版）"); }, nullptr,
                    sftlang::Tr("upd_ver_help", "当前管理端版本号，同属一套 Switch 端汉化包。")));
                pages.push_back(std::move(p));
            }

            /* ---- About ---- */
            {
                Page p{ sftlang::Tr("About", "关于"), {} };
                p.rows.push_back(Info(sftlang::Tr("Version", "版本信息"), [] { return std::string(AppVersion) + sftlang::Tr(" (zh-Hans)", "（简体中文汉化版）"); }, nullptr,
                    sftlang::Tr("about_ver_help", "Switch Frame Tap — 免采集卡通过 USB 或局域网将 Switch 画面以原生 1080p60 串流到电脑。")));
                p.rows.push_back(Info(sftlang::Tr("Source code", "开源地址"), [] { return std::string("github.com/GuoDongG/switch-frame-tap-zh"); }, nullptr,
                    sftlang::Tr("about_src_help", "基于 GPL-2.0 自由开源协议发布（汉化分支 github.com/GuoDongG/switch-frame-tap-zh，上游原版 TomasUribe/switch-frame-tap）。支持 /config/switch-frame-tap/lang/zh-Hans.json 自定义词条。")));
                p.rows.push_back(Info(sftlang::Tr("If something goes wrong", "故障排查方式"), [] { return std::string(sftlang::Tr("Hold Volume Up at boot", "开机时按住音量 + 键")); }, nullptr,
                    sftlang::Tr("about_recovery_help",
                                "在 Atmosphere 启动时按住音量+可跳过全部系统模块；也可以在本软件「主页」关闭开机自启，或在电脑删除 SD 卡内 atmosphere/contents/0100000000000C20 与 0C21 目录。")));
                p.rows.push_back(Info(sftlang::Tr("Thanks", "鸣谢"), [] { return std::string(sftlang::Tr("Bundled and optional tools", "随附组件与生态致谢")); }, nullptr,
                    sftlang::Tr("about_thanks_help",
                                "dvr-patches (exelix11)、SaltyNX & ReverseNX-RT (masagrator)、Ultrahand & libultrahand (ppkantorski)、sys-clk (RetroNX)、Horizon OC、Atmosphère (SciresM 及贡献者)。")));
                pages.push_back(std::move(p));
            }

            for (auto &pg : pages) { pg.sel = FirstSelectable(pg); }
            page = 0;
        }

        static int FirstSelectable(const Page &p) {
            for (size_t i = 0; i < p.rows.size(); ++i) { if (Selectable(p.rows[i])) { return static_cast<int>(i); } }
            return -1;
        }

        Page &Cur() { return pages[page]; }
        const Row *CurRow() { Page &p = Cur(); return (in_content && p.sel >= 0) ? &p.rows[p.sel] : nullptr; }

        void Unconfirm() { confirm_clear = false; confirm_extra = -1; confirm_update = false; }

        void GoPage(int i) {
            Unconfirm();
            page = std::clamp(i, 0, static_cast<int>(pages.size()) - 1);
            if (Cur().sel < 0) { in_content = false; }
        }

        void Move(int d) {
            Unconfirm();
            if (!in_content) { GoPage(page + d); return; }
            Page &p = Cur();
            int i = p.sel;
            do { i += d; } while (i >= 0 && i < static_cast<int>(p.rows.size()) && !Selectable(p.rows[i]));
            if (i >= 0 && i < static_cast<int>(p.rows.size())) { p.sel = i; }
        }

        void Activate(int d) {
            Page &p = Cur();
            if (p.sel < 0) { return; }
            Row &r = p.rows[p.sel];
            if (r.change) { r.change(d); Refresh(); }
        }
    };

    /* ---- drawing --------------------------------------------------------- */

    constexpr int SideW = 304;                 /* the sidebar */
    constexpr int CX = 336, CW = 912;          /* the page's column */
    constexpr int ViewTop = 92, ViewBottom = 650, BarY = 662;
    constexpr int CardH = 72, Gap = 10, Pad = 24;
    constexpr int NavY = 116, NavH = 50, NavStep = 56;

    /* where a tap lands: drawn this frame */
    enum class HitKind { Nav, Row, Left, Right, Switch };
    struct Hit { SDL_Rect r; HitKind what; int index; };
    std::vector<Hit> g_hits;
    void AddHit(int x, int y, int w, int h, HitKind k, int i) { g_hits.push_back({ { x, y, w, h }, k, i }); }

    int RowHeight(App &a, const Page &p, int i) {
        const Row &r = p.rows[i];
        switch (r.kind) {
            case Kind::Section: return 46;
            case Kind::Hero:    return 168 + Gap;
            case Kind::Tiles:   return 88 + Gap;
            default: break;
        }
        int h = CardH;
        if (a.in_content && p.sel == i && !r.help.empty()) { h = 62 + ui::TextH(r.help, ui::Body, CW - 2 * Pad) + 20; }
        return h + Gap;
    }

    void DrawHero(App &a, int x, int y, int w) {
        const int h = 168;
        ui::RRect(x, y, w, h, 20, ui::Surf);
        const SDL_Color c = a.StreamColor();
        ui::Disc(x + 40, y + 54, 16, ui::Alpha(c, 46));
        ui::Disc(x + 40, y + 54, 8, c);
        ui::Text(a.StateTitle(), x + 70, y + 30, ui::Big, ui::Ink);
        const bool streaming = a.have_status && a.st.state == 4;
        ui::Text(a.StateDetail(), x + 28, y + 88, ui::Body, ui::Dim, 0, w - 56 - (streaming ? 170 : 0));
        int cx = x + 28;
        const int cy = y + h - 46;
        cx += ui::Chip(a.ConnShort(), cx, cy, ui::Acc) + 8;
        if (a.RunningHomeMenu()) { cx += ui::Chip(sftlang::Tr("HOME menu", "HOME 菜单"), cx, cy, ui::Good) + 8; }
        if (a.RunningOverlays()) { cx += ui::Chip(sftlang::Tr("Overlays", "悬浮层"), cx, cy, ui::Good) + 8; }
        if (!a.StreamOn() && a.installed) { cx += ui::Chip(sftlang::Tr("Stream off", "串流已关"), cx, cy, ui::Faint) + 8; }
        if (a.upd == App::Upd::Found) { ui::Chip(sftlang::TrFmt("Update {tag} available", "发现新版本 {tag}", { { "{tag}", a.upd_rel.tag } }), cx, cy, ui::Warn); }
        if (streaming) {
            char b[32];
            std::snprintf(b, sizeof(b), "%u.%u", a.st.fps_x10 / 10, a.st.fps_x10 % 10);
            ui::Text(b, x + w - 30, y + 26, ui::Big, ui::Ink, 2);
            ui::Text("fps", x + w - 30, y + 76, ui::Small, ui::Dim, 2);
            if (a.st.game_fps_x10 != 0) {
                std::snprintf(b, sizeof(b), "%u.%u", a.st.game_fps_x10 / 10, a.st.game_fps_x10 % 10);
                ui::Text(sftlang::TrFmt("game {fps}", "游戏 {fps}", { { "{fps}", b } }), x + w - 30, y + 100, ui::Small, ui::Faint, 2);
            }
        }
    }

    void DrawTiles(const Row &r, int x, int y, int w) {
        const int n = static_cast<int>(r.tiles.size());
        if (n == 0) { return; }
        const int tw = (w - (n - 1) * 12) / n;
        for (int i = 0; i < n; ++i) {
            const Tile &t = r.tiles[i];
            const int tx = x + i * (tw + 12);
            ui::RRect(tx, y, tw, 88, 16, ui::Surf);
            ui::Text(t.label, tx + 20, y + 16, ui::Small, ui::Faint);
            ui::Text(t.value ? t.value() : std::string(), tx + 20, y + 44, ui::Label, t.color ? t.color() : ui::Ink);
        }
    }

    void DrawCard(App &a, Page &p, int i, int x, int y, int w, int h) {
        const Row &r = p.rows[i];
        const bool focus = a.in_content && p.sel == i;
        AddHit(x, y, w, h, HitKind::Row, i);
        if (focus) { ui::RRectRing(x - 3, y - 3, w + 6, h + 6, 19, 3, ui::Acc, ui::Surf2); }
        else { ui::RRect(x, y, w, h, 16, ui::Surf); }
        ui::Text(r.label, x + Pad, y + 22, ui::Label, ui::Ink);
        const int xr = x + w - Pad, cy = y + CardH / 2;
        const std::string v = r.value ? r.value() : std::string();
        switch (r.kind) {
            case Kind::Toggle: {
                ui::Toggle(xr, cy, r.on && r.on());
                AddHit(xr - 76, y, 76 + Pad, CardH, HitKind::Switch, i);
                if (!v.empty()) { ui::Text(v, xr - 58 - 18, y + 25, ui::Body, r.color ? r.color() : ui::Dim, 2); }
                break;
            }
            case Kind::Choice: {
                const SDL_Color cc = focus ? ui::Acc : ui::Faint;
                const int vw = ui::TextW(v, ui::Body);
                ui::Chevron(xr - 6, cy, 16, +1, cc);
                ui::Text(v, xr - 28, y + 25, ui::Body, r.color ? r.color() : ui::Ink, 2);
                ui::Chevron(xr - 28 - vw - 22, cy, 16, -1, cc);
                AddHit(xr - 28 - vw - 44, y, 44, CardH, HitKind::Left, i);
                AddHit(xr - 26, y, 26 + Pad, CardH, HitKind::Right, i);
                break;
            }
            case Kind::Action:
                ui::Chevron(xr - 6, cy, 16, +1, focus ? ui::Acc : ui::Faint);
                ui::Text(v, xr - 28, y + 25, ui::Body, r.color ? r.color() : ui::Dim, 2);
                break;
            default:
                ui::Text(v, xr, y + 25, ui::Body, r.color ? r.color() : ui::Dim, 2);
                break;
        }
        if (focus && !r.help.empty()) { ui::Text(r.help, x + Pad, y + 62, ui::Body, ui::Dim, 0, w - 2 * Pad); }
    }

    void DrawSidebar(App &a) {
        ui::Fill(0, 0, SideW, ui::H, ui::Surf);
        ui::Logo(26, 30, 40);
        ui::Text(sftlang::Tr("ManagerTitle", "Switch Frame Tap"), 100, 26, ui::Label, ui::Ink);
        ui::Text(sftlang::TrFmt("v{ver} (zh-Hans)", "v{ver} 中文版", { { "{ver}", AppVersion } }), 100, 54, ui::Small, ui::Faint);
        for (int i = 0; i < static_cast<int>(a.pages.size()); ++i) {
            const int y = NavY + i * NavStep;
            const bool cur = i == a.page;
            if (cur) {
                if (!a.in_content) { ui::RRectRing(14, y, SideW - 28, NavH, 12, 3, ui::Acc, ui::Surf3); }
                else { ui::RRect(14, y, SideW - 28, NavH, 12, ui::Surf3); }
            }
            ui::Text(a.pages[i].name, 36, y + 12, ui::Label, cur ? ui::Ink : ui::Dim);
            AddHit(14, y, SideW - 28, NavH, HitKind::Nav, i);
        }
        /* the stream, at a glance */
        const SDL_Color c = a.StreamColor();
        ui::Disc(36, ui::H - 38, 6, c);
        ui::Text(a.StateTitle(), 52, ui::H - 50, ui::Small, ui::Dim);
    }

    /* button hints, right to left: glyph, the letter the PC preview draws, label */
    struct Hint { const char *glyph; char letter; const char *label; };
    void DrawHints(std::initializer_list<Hint> list, int x0) {
        int x = ui::W - 32;
        for (const Hint &h : list) {
            x -= ui::TextW(h.label, ui::Body);
            ui::Text(h.label, x, BarY + 17, ui::Body, ui::Dim);
            x -= 8;
            int gw = 26;
            if (ui::g_glyphs != nullptr) { if (const ui::CachedText *t = ui::Render(h.glyph, 0, ui::Ink, 0, true)) { gw = t->w; } }
            x -= gw;
            ui::Button(h.glyph, h.letter, x, BarY + 29);
            x -= 30;
        }
        ui::Fill(x0, BarY, ui::W - x0, 1, ui::Line);
    }

    void DrawToast(App &a, int cx) {
        if (a.toast_frames == 0) { return; }
        --a.toast_frames;
        const Uint8 al = a.toast_frames < 20 ? static_cast<Uint8>(a.toast_frames * 255 / 20) : 255;
        const int tw = ui::TextW(a.toast, ui::Body) + 44;
        ui::RRect(cx - tw / 2, 592, tw, 46, 23, ui::Alpha(ui::Surf3, al));
        ui::Text(a.toast, cx, 603, ui::Body, ui::Alpha(ui::Ink, al), 1);
    }

    void Draw(App &a) {
        g_hits.clear();
        SDL_SetRenderDrawColor(ui::g_ren, ui::Bg.r, ui::Bg.g, ui::Bg.b, 255);
        SDL_RenderClear(ui::g_ren);
        DrawSidebar(a);

        Page &p = a.Cur();
        ui::Text(p.name, CX, 26, ui::Title, ui::Ink);

        /* the page's rows, scrolled to keep the selection in view */
        std::vector<int> ys(p.rows.size());
        int total = 0;
        for (size_t i = 0; i < p.rows.size(); ++i) { ys[i] = total; total += RowHeight(a, p, static_cast<int>(i)); }
        const int view = ViewBottom - ViewTop;
        const int max_scroll = std::max(0, total - view);
        const int follow = a.in_content ? p.sel : -1;
        if (follow != p.seen_sel) {
            p.seen_sel = follow;
            if (follow >= 0) {
                int top = ys[follow];
                if (follow > 0 && p.rows[follow - 1].kind == Kind::Section) { top = ys[follow - 1]; }
                const int bot = ys[follow] + RowHeight(a, p, follow);
                if (top < p.target) { p.target = static_cast<float>(top); }
                if (bot - p.target > view) { p.target = static_cast<float>(bot - view); }
            } else {
                p.target = 0;
            }
        }
        p.target = std::clamp(p.target, 0.0f, static_cast<float>(max_scroll));
        p.scroll += (p.target - p.scroll) * 0.35f;
        if (std::fabs(p.target - p.scroll) < 0.5f) { p.scroll = p.target; }

        SDL_Rect clip = { CX - 8, ViewTop - 6, CW + 16, view + 12 };
        SDL_RenderSetClipRect(ui::g_ren, &clip);
        for (size_t i = 0; i < p.rows.size(); ++i) {
            const int idx = static_cast<int>(i);
            const int y = ViewTop + ys[i] - static_cast<int>(p.scroll);
            const int h = RowHeight(a, p, idx) - (p.rows[i].kind == Kind::Section ? 0 : Gap);
            if (y + h < ViewTop - 6 || y > ViewBottom + 6) { continue; }
            const Row &r = p.rows[i];
            switch (r.kind) {
                case Kind::Section: ui::Text(r.label, CX + 4, y + 14, ui::Small, ui::Faint); break;
                case Kind::Hero:    DrawHero(a, CX, y, CW); break;
                case Kind::Tiles:   DrawTiles(r, CX, y, CW); break;
                default:            DrawCard(a, p, idx, CX, y, CW, h); break;
            }
        }
        SDL_RenderSetClipRect(ui::g_ren, nullptr);
        if (total > view) {   /* a thin scroll bar */
            const int th = std::max(40, view * view / total);
            const int ty = ViewTop + static_cast<int>((view - th) * (p.scroll / std::max(1, max_scroll)));
            ui::RRect(ui::W - 18, ViewTop, 4, view, 2, ui::Line);
            ui::RRect(ui::W - 18, ty, 4, th, 2, ui::Surf3);
        }

        const Row *cur = a.CurRow();
        if (a.in_content) {
            const char *act = cur == nullptr || !cur->change ? nullptr
                            : cur->kind == Kind::Action ? sftlang::Tr("Open", "打开")
                            : sftlang::Tr("Change", "切换");
            if (act != nullptr) { DrawHints({ { "", '+', sftlang::Tr("Exit", "退出") }, { "", 'B', sftlang::Tr("Back", "返回") }, { "", 'A', act } }, SideW); }
            else { DrawHints({ { "", '+', sftlang::Tr("Exit", "退出") }, { "", 'B', sftlang::Tr("Back", "返回") } }, SideW); }
        } else {
            DrawHints({ { "", '+', sftlang::Tr("Exit", "退出") }, { "", 'A', sftlang::Tr("Open", "打开") } }, SideW);
        }
        DrawToast(a, CX + CW / 2);
        SDL_RenderPresent(ui::g_ren);
    }

    /* ---- the screenshot gallery --------------------------------------------- */

    struct Gallery {
        std::vector<std::string> files;
        int sel = 0, scroll = 0;
        bool full = false;
        SDL_Texture *tex = nullptr;
        int tex_idx = -1, tw = 0, th = 0;
        long long bytes = 0;
        u32 settle = 0;             /* frames since the selection moved: load when it rests */
        int confirm = -1;           /* Y pressed once on this index */
        std::string note;

        void Open() { files = ListShots(); sel = 0; scroll = 0; full = false; confirm = -1; note.clear(); Drop(); settle = 6; }
        void Drop() { if (tex) { SDL_DestroyTexture(tex); tex = nullptr; } tex_idx = -1; }
        void Select(int i) {
            if (files.empty()) { return; }
            i = std::clamp(i, 0, static_cast<int>(files.size()) - 1);
            if (i != sel) { sel = i; settle = 0; confirm = -1; note.clear(); }
        }
        void Load() {
            if (files.empty() || tex_idx == sel || (settle < 6 && !full)) { return; }
            Drop();
            const std::string &path = files[sel];
            struct stat st;
            bytes = stat(path.c_str(), &st) == 0 ? st.st_size : 0;
            if (SDL_Surface *surf = IMG_Load(path.c_str())) {
                tex = SDL_CreateTextureFromSurface(ui::g_ren, surf);
                tw = surf->w; th = surf->h;
                SDL_FreeSurface(surf);
            } else {
                tw = th = 0;
            }
            tex_idx = sel;
        }
        void Delete() {
            if (files.empty()) { return; }
            if (confirm != sel) { confirm = sel; note = sftlang::Tr("Press Y again to delete this screenshot", "再按一次 Y 确认删除该截图"); return; }
            const std::string &path = files[sel];
            note = std::remove(path.c_str()) == 0 ? sftlang::Tr("Deleted", "已删除") : sftlang::Tr("Could not delete it", "删除失败");
            files.erase(files.begin() + sel);
            if (sel >= static_cast<int>(files.size()) && sel > 0) { --sel; }
            confirm = -1;
            full = false;
            Drop();
            settle = 0;
        }
    };

    Gallery g_gal;

    constexpr int GalRowH = 58, GalListX = 32, GalListW = 440, GalTop = 92, GalBottom = 650;
    constexpr int PrevX = 500, PrevW = 748;

    void DrawImageFit(SDL_Texture *tex, int tw, int th, int x, int y, int w, int h) {
        if (tex == nullptr || tw == 0 || th == 0) { return; }
        int dw = w, dh = w * th / tw;
        if (dh > h) { dh = h; dw = h * tw / th; }
        SDL_Rect r = { x + (w - dw) / 2, y + (h - dh) / 2, dw, dh };
        SDL_RenderCopy(ui::g_ren, tex, nullptr, &r);
    }

    /* a screen of its own: the page title, the bar */
    void ScreenTop(const char *title, const std::string &count = "") {
        SDL_SetRenderDrawColor(ui::g_ren, ui::Bg.r, ui::Bg.g, ui::Bg.b, 255);
        SDL_RenderClear(ui::g_ren);
        ui::Logo(32, 28, 36);
        ui::Text(title, 108, 24, ui::Title, ui::Ink);
        if (!count.empty()) { ui::Chip(count, ui::W - 32, 30, ui::Dim, 2); }
    }

    void DrawGallery(Gallery &g) {
        g.Load();
        ++g.settle;
        if (g.full && g.tex) {
            SDL_SetRenderDrawColor(ui::g_ren, 0, 0, 0, 255);
            SDL_RenderClear(ui::g_ren);
            DrawImageFit(g.tex, g.tw, g.th, 0, 0, ui::W, ui::H);
            ui::Fill(0, BarY, ui::W, ui::H - BarY, ui::Alpha(ui::Bg, 200));
            char idx_b[24], tot_b[24];
            std::snprintf(idx_b, sizeof(idx_b), "%d", g.sel + 1);
            std::snprintf(tot_b, sizeof(tot_b), "%zu", g.files.size());
            ui::Text(sftlang::TrFmt("{label}   ({idx} of {total})", "{label}   ({idx} / {total})",
                                    { { "{label}", ShotLabel(g.files[g.sel]) }, { "{idx}", idx_b }, { "{total}", tot_b } }),
                     32, BarY + 17, ui::Body, ui::Ink);
            DrawHints({ { "", 'B', sftlang::Tr("Back", "返回") }, { "", 'Y', sftlang::Tr("Delete", "删除") }, { "", 'R', sftlang::Tr("Next", "下一张") }, { "", 'L', sftlang::Tr("Previous", "上一张") } }, 0);
            if (!g.note.empty()) { ui::Text(g.note, ui::W / 2, 600, ui::Body, ui::Warn, 1); }
            SDL_RenderPresent(ui::g_ren);
            return;
        }
        char cnt_b[24];
        std::snprintf(cnt_b, sizeof(cnt_b), "%zu", g.files.size());
        const std::string cnt = sftlang::TrFmt("{n} screenshots", "共 {n} 张截图", { { "{n}", cnt_b } });
        ScreenTop(sftlang::Tr("Screenshots", "截图"), cnt);
        if (g.files.empty()) {
            ui::RRect(240, 200, 800, 220, 24, ui::Surf);
            ui::Text(sftlang::Tr("No screenshots yet", "暂无截图"), ui::W / 2, 250, ui::Title, ui::Ink, 1);
            ui::Text(sftlang::Tr("Turn on the screenshot button, then press the combo in a game.", "开启截图快捷键后，在游戏中按对应组合键即可保存原生截图。"), ui::W / 2, 310, ui::Body, ui::Dim, 1, 720);
            DrawHints({ { "", 'B', sftlang::Tr("Back", "返回") } }, 0);
            if (!g.note.empty()) { ui::Text(g.note, 32, BarY + 17, ui::Body, ui::Warn); }
            SDL_RenderPresent(ui::g_ren);
            return;
        }
        /* the list */
        const int view = GalBottom - GalTop;
        if (g.sel * GalRowH - g.scroll < 0) { g.scroll = g.sel * GalRowH; }
        if (g.sel * GalRowH + GalRowH - g.scroll > view) { g.scroll = g.sel * GalRowH + GalRowH - view; }
        SDL_Rect clip = { GalListX - 4, GalTop - 4, GalListW + 8, view + 8 };
        SDL_RenderSetClipRect(ui::g_ren, &clip);
        for (int i = 0; i < static_cast<int>(g.files.size()); ++i) {
            const int y = GalTop + i * GalRowH - g.scroll;
            if (y + GalRowH < GalTop || y > GalBottom) { continue; }
            if (i == g.sel) { ui::RRectRing(GalListX, y, GalListW, GalRowH - 8, 14, 3, ui::Acc, ui::Surf2); }
            else { ui::RRect(GalListX, y, GalListW, GalRowH - 8, 14, ui::Surf); }
            ui::Text(ShotLabel(g.files[i]), GalListX + 20, y + 12, ui::Body, i == g.sel ? ui::Ink : ui::Dim);
        }
        SDL_RenderSetClipRect(ui::g_ren, nullptr);
        /* the preview */
        ui::RRect(PrevX, GalTop, PrevW, view - 8, 20, ui::Surf);
        if (g.tex_idx == g.sel && g.tex) {
            DrawImageFit(g.tex, g.tw, g.th, PrevX + 20, GalTop + 20, PrevW - 40, 396);
            char info[96];
            std::snprintf(info, sizeof(info), "%d x %d    %.1f MB", g.tw, g.th, g.bytes / 1048576.0);
            ui::Text(info, PrevX + 24, GalTop + 432, ui::Label, ui::Ink);
            ui::Text(g.files[g.sel].substr(g.files[g.sel].rfind("sdmc:", 0) == 0 ? 5 : 0), PrevX + 24, GalTop + 468, ui::Small, ui::Faint, 0, PrevW - 48);
        } else if (g.tex_idx == g.sel) {
            ui::Text(sftlang::Tr("This file could not be opened.", "无法打开该截图文件。"), PrevX + PrevW / 2, GalTop + 220, ui::Body, ui::Warn, 1);
        } else {
            ui::Text(sftlang::Tr("Loading...", "正在加载..."), PrevX + PrevW / 2, GalTop + 220, ui::Body, ui::Dim, 1);
        }
        DrawHints({ { "", 'B', sftlang::Tr("Back", "返回") }, { "", 'Y', sftlang::Tr("Delete", "删除") }, { "", 'A', sftlang::Tr("View", "全屏查看") } }, 0);
        if (!g.note.empty()) { ui::Text(g.note, 32, BarY + 17, ui::Body, ui::Warn); }
        SDL_RenderPresent(ui::g_ren);
    }

    /* false: leave the gallery */
    bool GalleryInput(Gallery &g, u64 down, u64 held, u32 &hold) {
        if (down & HidNpadButton_B) {
            if (g.full) { g.full = false; return true; }
            g.Drop();
            return false;
        }
        if (down & HidNpadButton_Y) { g.Delete(); return true; }
        if (g.full) {
            if (down & (HidNpadButton_Left | HidNpadButton_StickLLeft | HidNpadButton_L)) { g.Select(g.sel - 1); }
            if (down & (HidNpadButton_Right | HidNpadButton_StickLRight | HidNpadButton_R)) { g.Select(g.sel + 1); }
            return true;
        }
        if (down & HidNpadButton_A) { if (!g.files.empty()) { g.full = true; } return true; }
        const u64 up_mask = HidNpadButton_Up | HidNpadButton_StickLUp;
        const u64 dn_mask = HidNpadButton_Down | HidNpadButton_StickLDown;
        if (down & up_mask) { g.Select(g.sel - 1); hold = 0; }
        else if (down & dn_mask) { g.Select(g.sel + 1); hold = 0; }
        else if (held & (up_mask | dn_mask)) {
            if (++hold > 24 && hold % 6 == 0) { g.Select(g.sel + ((held & up_mask) ? -1 : 1)); }
        } else { hold = 0; }
        return true;
    }

    /* touch in the gallery: tap a row to select it, tap it again (or the
     * preview) to view it full screen, tap a full-screen picture to go back */
    void GalleryTouch(Gallery &g, int tx, int ty) {
        if (g.full) { g.full = false; return; }
        if (tx >= GalListX && tx < GalListX + GalListW && ty >= GalTop && ty < GalBottom) {
            const int i = (ty - GalTop + g.scroll) / GalRowH;
            if (i >= 0 && i < static_cast<int>(g.files.size())) {
                if (i == g.sel) { g.full = true; } else { g.Select(i); }
            }
        } else if (tx >= PrevX && ty >= GalTop && ty < GalBottom && !g.files.empty()) {
            g.full = true;
        }
    }

    /* a progress screen: a card in the middle with a bar */
    void DrawProgressCard(const char *title, const std::string &line1, const std::string &line2, double frac, const char *foot) {
        ScreenTop(title);
        ui::RRect(240, 170, 800, 320, 24, ui::Surf);
        ui::Text(line1, ui::W / 2, 218, ui::Title, ui::Ink, 1);
        ui::Text(line2.empty() ? std::string(" ") : line2, ui::W / 2, 280, ui::Label, ui::Acc, 1);
        const int bx = 320, bw = 640, by = 352, bh = 14;
        ui::RRect(bx, by, bw, bh, bh / 2, ui::Surf3);
        if (frac > 0.0) { ui::RRect(bx, by, std::max(bh, static_cast<int>(bw * (frac > 1.0 ? 1.0 : frac))), bh, bh / 2, ui::Acc); }
        ui::Text(foot, ui::W / 2, 400, ui::Body, ui::Dim, 1, 700);
    }

}

namespace {

    /* v0.7.11: hold the buttons for the custom screenshot combo: the same set
     * held for two seconds is recorded; touch cancels, 20 s gives up */
    void RecordCombo(App &app, PadState &pad) {
        auto draw = [](const char *line1, const std::string &names, double frac) {
            DrawProgressCard(sftlang::Tr("Screenshot combo", "录制截图组合键"), line1, names.empty() ? std::string("-") : names, frac,
                             sftlang::Tr("The Capture button is a separate setting (pressing it here would take a picture of this app).", "方形截图键请在上一页单独勾选（在此直接按下会截屏）。"));
            ui::Fill(0, BarY, ui::W, 1, ui::Line);
            ui::Text(sftlang::Tr("Touch the screen to cancel", "轻触屏幕取消录制"), ui::W - 32, BarY + 17, ui::Body, ui::Dim, 2);
            SDL_RenderPresent(ui::g_ren);
        };
        auto names_of = [](uint32_t m) {
            char b[96];
            sft::shotbuttons::Format(m, false, b, sizeof(b));
            std::string t = b;
            for (size_t i = 0; (i = t.find('+', i)) != std::string::npos; i += 3) { t.replace(i, 1, " + "); }
            return t;
        };
        uint32_t last = 0, steady = 0;
        bool released = false, touch_free = false;   /* the tap that opened this must lift first */
        for (u32 frame = 0; frame < 60 * 20 && appletMainLoop(); ++frame) {
            padUpdate(&pad);
            HidTouchScreenState ts = {};
            const bool touched = hidGetTouchScreenStates(&ts, 1) && ts.count > 0;
            if (!touched) { touch_free = true; } else if (touch_free) { app.Toast(sftlang::Tr("Not changed", "未作修改")); return; }
            const uint32_t held = static_cast<uint32_t>(padGetButtons(&pad)) & sft::shotbuttons::AllButtons;
            if (!released) {                      /* the A that opened this first */
                if (held == 0) { released = true; }
                draw(sftlang::Tr("Let go of all buttons...", "请先松开所有按键..."), "", 0.0);
                continue;
            }
            if (held != last) { last = held; steady = 0; } else if (held != 0) { ++steady; }
            if (held != 0 && steady >= 120) {
                app.set.shot_mask = held;
                app.set.shot_combo = ComboCustom;
                app.Saved();
                app.Toast(sftlang::TrFmt("Screenshot combo: {combo}", "截图组合键：{combo}", { { "{combo}", app.CustomComboText() } }));
                return;
            }
            draw(held ? sftlang::Tr("Keep holding them...", "请继续保持按住...") : sftlang::Tr("Hold the buttons you want, together", "请同时按住你想设定的按键"), names_of(held), held ? steady / 120.0 : 0.0);
        }
        app.Toast(sftlang::Tr("Not changed", "未作修改"));
    }

    /* v0.7.5: a Get extras download, with its progress on screen; B cancels */
    void RunInstall(App &app, PadState &pad) {
        const extras::Tool &t = *g_pending_install;
        g_pending_install = nullptr;
        auto draw = [&t](const char *what, double frac) {
            DrawProgressCard(sftlang::Tr("Get extras", "安装扩展工具"), t.name, what, frac,
                             sftlang::Tr("From the official GitHub release", "下载自该工具官方 GitHub Release"));
            DrawHints({ { "", 'B', sftlang::Tr("Cancel", "取消") } }, 0);
            SDL_RenderPresent(ui::g_ren);
        };
        u32 tick = 0;
        extras::Progress progress = [&](const char *what, double frac) {
            if (!appletMainLoop()) { return false; }
            padUpdate(&pad);
            if (padGetButtonsDown(&pad) & HidNpadButton_B) { return false; }
            if ((++tick % 4) == 0 || frac < 0.0) { draw(what, frac); }
            return true;
        };
        draw(sftlang::Tr("Connecting...", "正在连接..."), -1.0);
        std::string done, err;
        if (extras::Install(t, progress, &done, &err)) { app.Toast(done); }
        else { app.Toast(std::string(t.name) + ": " + err); }
        app.Refresh();
    }

    /* v0.7.14: Check for updates / Install the update, with its progress on
     * screen; B cancels */
    void RunUpdate(App &app, PadState &pad, int mode) {
        const char *title = mode == 1 ? sftlang::Tr("Check for updates", "检查更新") : sftlang::Tr("Update", "软件更新");
        auto draw = [title](const char *what, double frac) {
            DrawProgressCard(title, "Switch Frame Tap", what, frac,
                             sftlang::Tr("From this project's GitHub releases", "查询 GitHub 汉化仓库 Releases"));
            DrawHints({ { "\uE0A1", 'B', sftlang::Tr("Cancel", "取消") } }, 0);
            SDL_RenderPresent(ui::g_ren);
        };
        u32 tick = 0;
        extras::Progress progress = [&](const char *what, double frac) {
            if (!appletMainLoop()) { return false; }
            padUpdate(&pad);
            if (padGetButtonsDown(&pad) & HidNpadButton_B) { return false; }
            if ((++tick % 4) == 0 || frac < 0.0) { draw(what, frac); }
            return true;
        };
        draw(sftlang::Tr("Connecting...", "正在连接..."), -1.0);
        std::string err, done;
        if (mode == 1) {
            const int r = extras::CheckUpdate(AppVersion, app.set.update_betas, &app.upd_rel, progress, &err);
            if (r < 0) { app.upd = App::Upd::Failed; app.upd_msg = err; app.Toast(sftlang::TrFmt("Could not check: {err}", "检查失败：{err}", { { "{err}", err } })); }
            else if (r == 0) { app.upd = App::Upd::Latest; app.Toast(sftlang::TrFmt("Switch Frame Tap {ver} is the newest", "Switch Frame Tap {ver} 已是最新", { { "{ver}", AppVersion } })); }
            else { app.upd = App::Upd::Found; app.Toast(sftlang::TrFmt("{tag} is available - Install the update below", "发现新版本 {tag}，可在下方安装更新", { { "{tag}", app.upd_rel.tag } })); }
        } else if (extras::InstallUpdate(app.upd_rel, progress, &done, &err)) {
            app.upd = App::Upd::Installed;
            app.Toast(done);
        } else {
            app.upd_msg = err;
            app.Toast(sftlang::TrFmt("The update did not finish: {err}", "更新未完成：{err}", { { "{err}", err } }));
        }
        app.Refresh();
    }

    /* touch on the main screen: a tap (lifted where it went down) acts; a
     * drag scrolls the page */
    struct Touch {
        bool down = false, dragging = false;
        int x0 = 0, y0 = 0, y_last = 0;
        float scroll0 = 0;
    };

    void TouchTap(App &app, int tx, int ty) {
        for (auto it = g_hits.rbegin(); it != g_hits.rend(); ++it) {
            const SDL_Rect &r = it->r;
            if (tx < r.x || tx >= r.x + r.w || ty < r.y || ty >= r.y + r.h) { continue; }
            if (it->what == HitKind::Nav) { app.GoPage(it->index); app.in_content = false; return; }
            Page &p = app.Cur();
            const bool was = app.in_content && p.sel == it->index;
            app.in_content = true;
            p.sel = it->index;
            switch (it->what) {
                case HitKind::Switch: app.Activate(+1); break;
                case HitKind::Left:   app.Activate(-1); break;
                case HitKind::Right:  app.Activate(+1); break;
                default:              if (was) { app.Activate(+1); } break;
            }
            return;
        }
    }

    bool InContentColumn(int tx, int ty) { return tx >= CX - 8 && tx < CX + CW + 8 && ty >= ViewTop && ty < ViewBottom; }

}

#ifndef SFT_PREVIEW
int main(int, char **) {
    plInitialize(PlServiceType_User);
    pmdmntInitialize();
    nifmInitialize(NifmServiceType_User);   /* v0.7: the console's IP, shown with Network streaming */
    splInitialize();

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    hidInitializeTouchScreen();

    SDL_Init(SDL_INIT_VIDEO);
    TTF_Init();
    IMG_Init(IMG_INIT_PNG);
    SDL_Window *win = SDL_CreateWindow("Switch Frame Tap", 0, 0, ui::W, ui::H, 0);
    ui::g_ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    SDL_SetRenderDrawBlendMode(ui::g_ren, SDL_BLENDMODE_BLEND);

    PlFontData std_font = {}, ext_font = {}, cn_font = {};
    plGetSharedFontByType(&std_font, PlSharedFontType_Standard);
    plGetSharedFontByType(&ext_font, PlSharedFontType_NintendoExt);
    if (R_FAILED(plGetSharedFontByType(&cn_font, PlSharedFontType_ChineseSimplified))) {
        cn_font = {};
    }
    ui::LoadFonts(std_font.address, std_font.size, ext_font.address, ext_font.size, cn_font.address, cn_font.size);
    sftlang::Load();

    App app;
    app.fw = hosversionGet();
    if (R_FAILED(splGetConfig(static_cast<SplConfigItem>(65000), &app.ams))) { app.ams = 0; }
    app.Refresh();
    app.Build();

    u32 frame = 0, hold = 0;
    Touch touch;
    bool gallery = false, gal_touching = false;
    while (appletMainLoop()) {
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad);
        const u64 held = padGetButtons(&pad);

        if (gallery) {
            if (down & HidNpadButton_Plus) { break; }
            HidTouchScreenState ts = {};
            if (hidGetTouchScreenStates(&ts, 1) && ts.count > 0) {
                if (!gal_touching) { gal_touching = true; GalleryTouch(g_gal, ts.touches[0].x, ts.touches[0].y); }
            } else {
                gal_touching = false;
            }
            if (!GalleryInput(g_gal, down, held, hold)) { gallery = false; app.Refresh(); continue; }
            DrawGallery(g_gal);
            continue;
        }
        if (down & HidNpadButton_Plus) { break; }
        if (down & HidNpadButton_B) {
            if (app.in_content) { app.in_content = false; app.Unconfirm(); } else { break; }
        }

        /* the pages: L / R from anywhere */
        if (down & (HidNpadButton_L | HidNpadButton_ZL)) { app.GoPage(app.page - 1); }
        if (down & (HidNpadButton_R | HidNpadButton_ZR)) { app.GoPage(app.page + 1); }

        /* D-pad / stick with auto-repeat */
        const u64 up_mask = HidNpadButton_Up | HidNpadButton_StickLUp;
        const u64 dn_mask = HidNpadButton_Down | HidNpadButton_StickLDown;
        if (down & up_mask) { app.Move(-1); hold = 0; }
        else if (down & dn_mask) { app.Move(1); hold = 0; }
        else if (held & (up_mask | dn_mask)) {
            if (++hold > 24 && hold % 6 == 0) { app.Move((held & up_mask) ? -1 : 1); }
        } else { hold = 0; }

        const u64 left = HidNpadButton_Left | HidNpadButton_StickLLeft, right = HidNpadButton_Right | HidNpadButton_StickLRight;
        if (!app.in_content) {
            if ((down & (HidNpadButton_A | right)) && app.Cur().sel >= 0) { app.in_content = true; }
        } else {
            const Row *r = app.CurRow();
            const bool choice = r != nullptr && r->kind == Kind::Choice;
            if (down & HidNpadButton_A) { app.Activate(+1); }
            else if (down & right) { if (choice) { app.Activate(+1); } }
            else if (down & left) { if (choice) { app.Activate(-1); } else { app.in_content = false; app.Unconfirm(); } }
        }

        /* touch: a tap acts on what it lands on; a drag in the page scrolls it */
        HidTouchScreenState ts = {};
        if (hidGetTouchScreenStates(&ts, 1) && ts.count > 0) {
            const int tx = ts.touches[0].x, ty = ts.touches[0].y;
            if (!touch.down) {
                touch = { true, false, tx, ty, ty, app.Cur().scroll };
            } else if (!touch.dragging && std::abs(ty - touch.y0) > 14 && InContentColumn(touch.x0, touch.y0)) {
                touch.dragging = true;
            }
            if (touch.dragging) {
                Page &p = app.Cur();
                p.target = touch.scroll0 - (ty - touch.y0);
                p.scroll = p.target;
            }
            touch.y_last = ty;
        } else if (touch.down) {
            if (!touch.dragging) { TouchTap(app, touch.x0, touch.y0); }
            touch = {};
        }

        if (g_pending_install != nullptr) { RunInstall(app, pad); touch = {}; continue; }
        if (g_pending_update != 0) { const int m = g_pending_update; g_pending_update = 0; RunUpdate(app, pad, m); touch = {}; continue; }
        if (g_record_combo) { g_record_combo = false; RecordCombo(app, pad); touch = {}; continue; }
        if (g_open_gallery) {
            g_open_gallery = false;
            g_gal.Open();
            gallery = true;
            gal_touching = true;      /* the tap that opened it must not also select in it */
            continue;
        }
        if (++frame % 30 == 0) { app.Refresh(); }
        Draw(app);
    }

    g_gal.Drop();
    extras::NetDown();
    IMG_Quit();
    ui::FreeAll();
    TTF_Quit();
    SDL_DestroyRenderer(ui::g_ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    if (g_sftap_open) { serviceClose(&g_sftap); }
    splExit();
    nifmExit();
    pmdmntExit();
    plExit();
    return 0;
}
#endif
