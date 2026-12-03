/*
 * Switch Frame Tap overlay (libultrahand / Tesla): turn the stream on and off,
 * see what it is doing, and switch the game between handheld and docked mode
 * through ReverseNX-RT (which needs SaltyNX).
 *
 * Simplified Chinese localization + external sdmc:/config/switch-frame-tap/lang/zh-Hans.json
 * support built against libultrahand (2026-12-03).
 */
#include <exception_wrap.hpp>
#define TESLA_INIT_IMPL
#include <tesla.hpp>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include "../../common/sound_patch.hpp"
#include "../../common/config_ini.hpp"
#include "../../common/sft_i18n_fmt.hpp"

namespace {

    /* ---- localization (zh-Hans.json with built-in Simplified Chinese defaults) ---- */

    std::unordered_map<std::string, std::string> g_lang;
    bool g_lang_loaded = false;

    void LoadLang() {
        if (g_lang_loaded) { return; }
        g_lang_loaded = true;
        std::unique_ptr<ult::json_t, ult::JsonDeleter> root(
            ult::readJsonFromFile("sdmc:/config/switch-frame-tap/lang/zh-Hans.json"));
        if (!root) { return; }
        cJSON *obj = reinterpret_cast<cJSON *>(root.get());
        if (!cJSON_IsObject(obj)) { return; }
        for (cJSON *it = obj->child; it != nullptr; it = it->next) {
            if (it->string != nullptr && cJSON_IsString(it) && it->valuestring != nullptr && it->valuestring[0] != '\0') {
                g_lang[it->string] = it->valuestring;
            }
        }
    }

    const char *Tr(const char *key, const char *zh_default) {
        if (!g_lang_loaded) { LoadLang(); }
        if (auto it = g_lang.find(key); it != g_lang.end() && !it->second.empty()) {
            return it->second.c_str();
        }
        return zh_default;
    }

    std::string TrFmt(const char *key, const char *zh_default,
                      std::initializer_list<std::pair<const char *, std::string>> args) {
        return sfti18n::Fmt(Tr(key, zh_default), args);
    }

    /* ---- sftap ---------------------------------------------------------- */

    struct StreamStatus {
        u32 version, state, enabled, width, height, fps_x10, game_fps_x10, sessions;
        u32 shot_enabled, shots, shot_fails, reserved;     /* version 2 (M99) */
        u64 app_tid; u32 app_excluded, reserved3;          /* version 3 (v0.1.1b) */
    };
    static_assert(sizeof(StreamStatus) == 64);

    enum : u32 {
        LiveState_Starting = 0, LiveState_Off, LiveState_WaitViewer, LiveState_WaitGame,
        LiveState_Streaming, LiveState_Wedged, LiveState_NotArmed,
    };

    Service g_sftap;
    bool g_sftap_open = false;

    /* sm defers GetService for a name nobody registered - the overlay would
     * hang without the sysmodule. Registering the name ourselves fails when
     * it is already registered, which is the answer. */
    bool IsServiceRunning(const char *name) {
        Handle h;
        const SmServiceName sn = smEncodeName(name);
        if (R_FAILED(smRegisterService(&h, sn, false, 1))) { return true; }
        svcCloseHandle(h);
        smUnregisterService(sn);
        return false;
    }

    /* libtesla keeps no sm session open after start-up (Run Y: every sm call
     * from the GUI failed, so the toggle never reached the sysmodule): open
     * one for the lookup. Once connected the session to sftap stays open. */
    bool SftapConnect() {
        if (g_sftap_open) { return true; }
        tsl::hlp::doWithSmSession([] {
            if (IsServiceRunning("sftap")) {
                g_sftap_open = R_SUCCEEDED(smGetService(&g_sftap, "sftap"));
            }
        });
        return g_sftap_open;
    }

    bool SftapStatus(StreamStatus *st) {
        if (!SftapConnect()) { return false; }
        if (R_FAILED(serviceDispatchOut(&g_sftap, 0, *st))) {
            serviceClose(&g_sftap);
            g_sftap_open = false;
            return false;
        }
        return true;
    }

    /* v0.1.1b: the never-attach list - for apps that refuse to run under a
     * debugger (TiCo's protected builds) */
    void SftapSetAppExcluded(u64 tid, bool excluded) {
        if (!SftapConnect()) { return; }
        const struct { u64 tid; u8 excluded; u8 pad[7]; } in = { tid, static_cast<u8>(excluded ? 1 : 0), {} };
        serviceDispatchIn(&g_sftap, 3, in);
    }

    /* v0.7.18: the module reads config.ini again (sftap 2, as the app does after saving) */
    void SftapReload() {
        if (!SftapConnect()) { return; }
        serviceDispatch(&g_sftap, 2);
    }

    /* v0.7.12: screen off while streaming - now (sftap 4); config.ini keeps it */
    void SftapSetScreenOff(bool on) {
        if (!SftapConnect()) { return; }
        const u8 v = on ? 1 : 0;
        serviceDispatchIn(&g_sftap, 4, v);
    }

    void SftapSetEnabled(bool on) {
        if (!SftapConnect()) { return; }
        const u8 v = on ? 1 : 0;
        serviceDispatchIn(&g_sftap, 1, v);
    }

    /* ---- ReverseNX-RT, through SaltyNX ---------------------------------- */

    constexpr u32 NxrtMagic = 0x5452584E;   /* "NXRT" */

    struct RnxShared {
        u32 magic;
        bool isDocked;       /* forced mode, when def is false */
        bool def;            /* true: the game's own (system) mode */
        bool pluginActive;   /* the game asked for its mode through SaltyNX's hooks */
        u8 res;
        bool wasDDRused;
    } NX_PACKED;

    SharedMemory g_shmem;
    bool g_shmem_ok = false;
    u64 g_rnx_pid = 0;
    volatile RnxShared *g_rnx = nullptr;

    /* one old-style request on the SaltySD port (SaltyNX.h: SFCI magic,
     * u64 command id, zero payload, the pid sent along) */
    Result SaltyCall(Handle port, u32 cmd, u32 payload, Handle *out) {
        void *tls = armGetTls();
        CmifRequest req = cmifMakeRequest(tls, CmifRequestFormat{ .request_id = cmd, .data_size = payload, .send_pid = 1 });
        std::memset(req.data, 0, payload);
        Result rc = svcSendSyncRequest(port);
        if (R_FAILED(rc)) { return rc; }
        HipcResponse resp = hipcParseResponse(tls);
        const auto *hdr = reinterpret_cast<const CmifOutHeader *>((reinterpret_cast<uintptr_t>(resp.data_words) + 15) & ~uintptr_t(15));
        if (hdr->magic != CMIF_OUT_HEADER_MAGIC) { return MAKERESULT(Module_Libnx, LibnxError_InvalidCmifOutHeader); }
        if (hdr->result != 0) { return hdr->result; }
        if (out != nullptr) {
            if (resp.num_copy_handles > 0)      { *out = resp.copy_handles[0]; }
            else if (resp.num_move_handles > 0) { *out = resp.move_handles[0]; }
            else { return MAKERESULT(Module_Libnx, LibnxError_BadInput); }
        }
        return 0;
    }

    bool MapSaltyShared() {
        if (g_shmem_ok) { return true; }
        Handle port = INVALID_HANDLE;
        if (R_FAILED(svcConnectToNamedPort(&port, "SaltySD"))) { return false; }
        Handle sh = INVALID_HANDLE;
        const Result rc = SaltyCall(port, 7, 16, &sh);
        SaltyCall(port, 0, 24, nullptr);    /* Term: SaltySD answers 0xf601 and closes */
        svcCloseHandle(port);
        if (R_FAILED(rc)) { return false; }
        shmemLoadRemote(&g_shmem, sh, 0x1000, Perm_Rw);
        g_shmem_ok = R_SUCCEEDED(shmemMap(&g_shmem));
        return g_shmem_ok;
    }

    /* the game's block, found again whenever the game changes */
    volatile RnxShared *FindRnx(u64 pid) {
        if (!g_shmem_ok) { return nullptr; }
        if (pid == g_rnx_pid && g_rnx != nullptr && g_rnx->magic == NxrtMagic) { return g_rnx; }
        g_rnx = nullptr;
        g_rnx_pid = pid;
        const uintptr_t base = reinterpret_cast<uintptr_t>(shmemGetAddr(&g_shmem));
        for (uintptr_t off = 0; off + sizeof(RnxShared) <= 0x1000; off += 4) {
            if (*reinterpret_cast<volatile u32 *>(base + off) == NxrtMagic) {
                g_rnx = reinterpret_cast<volatile RnxShared *>(base + off);
                break;
            }
        }
        return g_rnx;
    }

    enum class Mode { Unavailable, Default, Handheld, Docked };

    std::string g_rnx_note;

    volatile RnxShared *CurrentRnx() {
        u64 pid = 0;
        if (R_FAILED(pmdmntGetApplicationProcessId(&pid))) { g_rnx_note = Tr("No game running", "当前没有运行中的游戏"); return nullptr; }
        if (!MapSaltyShared()) { g_rnx_note = Tr("SaltyNX not found", "未检测到 SaltyNX"); return nullptr; }
        volatile RnxShared *r = FindRnx(pid);
        if (r == nullptr) { g_rnx_note = Tr("ReverseNX-RT not loaded in this game", "当前游戏未加载 ReverseNX-RT"); return nullptr; }
        if (!r->pluginActive) { g_rnx_note = Tr("This game does not use ReverseNX-RT", "此游戏未使用 ReverseNX-RT"); return nullptr; }
        g_rnx_note.clear();
        return r;
    }

    Mode CurrentMode() {
        volatile RnxShared *r = CurrentRnx();
        if (r == nullptr) { return Mode::Unavailable; }
        if (r->def) { return Mode::Default; }
        return r->isDocked ? Mode::Docked : Mode::Handheld;
    }

    void SetMode(Mode m) {
        volatile RnxShared *r = CurrentRnx();
        if (r == nullptr || m == Mode::Unavailable) { return; }
        if (m == Mode::Default) { r->def = true; return; }
        r->isDocked = (m == Mode::Docked);
        r->def = false;
    }

    /* ---- dvr-patches: sound in games that block recording --------------- */

    /* under libultrahand sdmc: is kept mounted from __appInit until __appExit */
    using PatchState = sftsound::State;

    PatchState GetPatchState() {
        return sftsound::Get();
    }

    bool SetPatch(bool on) {
        return sftsound::Set(on);
    }

    /* ---- the GUI -------------------------------------------------------- */

    std::string StatusText(bool have, const StreamStatus &st) {
        if (!have) { return Tr("Sysmodule not running", "系统模块未运行"); }
        switch (st.state) {
            case LiveState_Starting:   return Tr("Starting (waits for a game)", "正在启动（等待游戏运行）");
            case LiveState_Off:        return Tr("Off", "已关闭");
            case LiveState_WaitViewer:
                return (st.reserved3 & 1) ? Tr("Waiting for a camera app", "等待摄像头软件")
                     : (st.reserved3 & 2) ? Tr("Waiting for the viewer (USB/network)", "等待接收端连接（USB / 网络）")
                                          : Tr("Waiting for the PC viewer", "等待电脑接收端连接");
            case LiveState_WaitGame:   return Tr("Waiting for a game", "等待游戏启动");
            case LiveState_Streaming: {
                char wh[32], fps[24];
                std::snprintf(wh, sizeof(wh), "%ux%u", st.width, st.height);
                std::snprintf(fps, sizeof(fps), "%u.%u", st.fps_x10 / 10, st.fps_x10 % 10);
                return TrFmt("Streaming {res}, {fps} fps", "正在串流 {res}，{fps} fps",
                             { { "{res}", wh }, { "{fps}", fps } });
            }
            case LiveState_Wedged:     return Tr("Encoder stalled - reboot to stream again", "编码器卡死 - 请重启主机后再试");
            case LiveState_NotArmed:   return Tr("Live mode not armed (arm file)", "实时模式未启用（arm 文件）");
            case 7:                    return Tr("Firmware not tested - see the manager app", "固件未经测试 - 请查看管理端");
            case 8:                    return Tr("Not streaming this app (excluded)", "当前应用已排除（不串流）");
            default:                   return Tr("Unknown", "未知状态");
        }
    }

    class MainGui : public tsl::Gui {
        public:
            tsl::elm::Element *createUI() override {
                LoadLang();
                auto *frame = new tsl::elm::OverlayFrame(
                    Tr("OverlayTitle", "Switch Frame Tap"),
                    Tr("OverlaySubtitle", "v0.7.23 中文版"));
                auto *list = new tsl::elm::List();
                const char *onText = Tr("On", "开");
                const char *offText = Tr("OffShort", "关");

                list->addItem(new tsl::elm::CategoryHeader(Tr("Stream to PC", "串流到电脑")));
                m_have = SftapStatus(&m_st);
                m_toggle = new tsl::elm::ToggleListItem(
                    Tr("Stream", "开启串流"), m_have && m_st.enabled != 0, onText, offText);
                m_toggle->setStateChangedListener([this](bool on) {
                    SftapSetEnabled(on);
                    m_tick = 0;
                });
                list->addItem(m_toggle);
                m_app = new tsl::elm::ListItem(Tr("Stream this app", "串流当前应用"));
                m_app->setClickListener([this](u64 keys) {
                    if ((keys & HidNpadButton_A) && m_have && m_st.version >= 3 && m_st.app_tid != 0) {
                        SftapSetAppExcluded(m_st.app_tid, m_st.app_excluded == 0);
                        m_tick = 0;
                        return true;
                    }
                    return false;
                });
                list->addItem(m_app);
                {
                    std::string v;
                    const bool on = sftini::Get("screen_off", &v) && v == "1";
                    auto *scr = new tsl::elm::ToggleListItem(
                        Tr("Screen off while streaming", "串流时熄屏"), on, onText, offText);
                    scr->setStateChangedListener([](bool on) {
                        sftini::Set("screen_off", on ? "1" : "0");
                        SftapSetScreenOff(on);
                    });
                    list->addItem(scr);
                }
                list->addItem(new tsl::elm::CustomDrawer([this](tsl::gfx::Renderer *r, s32 x, s32 y, s32 w, s32 h) {
                    r->drawString(m_status.c_str(), false, x + 15, y + 22, 18, r->a(tsl::style::color::ColorText));
                    r->drawString(m_game.c_str(), false, x + 15, y + 46, 16, r->a(tsl::style::color::ColorDescription));
                }), 60);

                list->addItem(new tsl::elm::CategoryHeader(Tr("Game sound", "游戏声音")));
                m_patch_state = GetPatchState();
                m_patch = new tsl::elm::ToggleListItem(
                    Tr("Enable sound in no-record games", "启用禁录游戏声音"),
                    m_patch_state == PatchState::On, onText, offText);
                m_patch->setStateChangedListener([this](bool on) {
                    if (m_patch_state == PatchState::Missing) { m_patch->setState(false); return; }
                    if (SetPatch(on)) { m_patch_changed = !m_patch_changed; }
                    m_patch_state = GetPatchState();
                    m_patch->setState(m_patch_state == PatchState::On);
                });
                list->addItem(m_patch);
                list->addItem(new tsl::elm::CustomDrawer([this](tsl::gfx::Renderer *r, s32 x, s32 y, s32 w, s32 h) {
                    const char *l1 = m_patch_state == PatchState::Missing
                                   ? Tr("Not installed - see the README", "未安装补丁 - 请检查随附文件")
                                   : m_patch_changed
                                   ? Tr("Restart the console to apply", "请重启 Switch 以生效")
                                   : Tr("For games like Smash. Turn off if a game crashes.", "用于大乱斗等禁录游戏；若崩溃请关闭");
                    r->drawString(l1, false, x + 15, y + 22, 16, r->a(m_patch_changed ? tsl::style::color::ColorHighlight : tsl::style::color::ColorDescription));
                }), 36);

                list->addItem(new tsl::elm::CategoryHeader(Tr("Beta (from the next restart)", "实验功能（重启后生效）")));
                {
                    std::string v;
                    m_cfg_home = sftini::Get("home_menu", &v) && v == "1";
                    m_cfg_ovl = sftini::Get("overlays", &v) && v == "1";
                    auto *home = new tsl::elm::ToggleListItem(
                        Tr("Stream the HOME menu", "串流主菜单（HOME）"), m_cfg_home, onText, offText);
                    home->setStateChangedListener([this](bool on) {
                        sftini::Set("home_menu", on ? "1" : "0");
                        m_cfg_home = on;
                    });
                    list->addItem(home);
                    auto *ovl = new tsl::elm::ToggleListItem(
                        Tr("Stream the overlays", "串流系统悬浮层"), m_cfg_ovl, onText, offText);
                    ovl->setStateChangedListener([this](bool on) {
                        sftini::Set("overlays", on ? "1" : "0");
                        m_cfg_ovl = on;
                    });
                    list->addItem(ovl);
                }
                list->addItem(new tsl::elm::CustomDrawer([this](tsl::gfx::Renderer *r, s32 x, s32 y, s32 w, s32 h) {
                    const bool pending = m_have && (((m_st.reserved3 & 16) != 0) != m_cfg_home || ((m_st.reserved3 & 32) != 0) != m_cfg_ovl);
                    const char *l1 = pending
                                   ? Tr("Restart the console to apply", "请重启 Switch 以生效")
                                   : Tr("Overlays: volume bar, quick settings, power menu, this menu", "悬浮层含音量、快捷设置、电源及本插件");
                    r->drawString(l1, false, x + 15, y + 22, 16, r->a(pending ? tsl::style::color::ColorHighlight : tsl::style::color::ColorDescription));
                }), 36);

                list->addItem(new tsl::elm::CategoryHeader(Tr("Display mode (ReverseNX-RT)", "显示模式（ReverseNX-RT）")));
                const char *names[4] = {
                    "",
                    Tr("Game default", "游戏默认"),
                    Tr("Handheld (720p)", "掌机模式（720p）"),
                    Tr("Docked (1080p)", "底座模式（1080p）")
                };
                for (int i = 1; i <= 3; ++i) {
                    auto *item = new tsl::elm::ListItem(names[i]);
                    const Mode m = static_cast<Mode>(i);
                    item->setClickListener([this, m](u64 keys) {
                        if (keys & HidNpadButton_A) { SetMode(m); m_tick = 0; return true; }
                        return false;
                    });
                    m_modes[i] = item;
                    list->addItem(item);
                }
                list->addItem(new tsl::elm::CustomDrawer([this](tsl::gfx::Renderer *r, s32 x, s32 y, s32 w, s32 h) {
                    const char *note = !g_rnx_note.empty() ? g_rnx_note.c_str() : Tr("1080p60 wants CPU 1785 MHz", "1080p60 建议 CPU 1785 MHz");
                    r->drawString(note, false, x + 15, y + 22, 16, r->a(tsl::style::color::ColorDescription));
                }), 36);

                list->addItem(new tsl::elm::CategoryHeader(Tr("Homebrew (beta)", "自制程序（实验功能）")));
                {
                    std::string v;
                    const bool on = sftini::Get("homebrew_docked", &v) && v == "1";
                    auto *hb = new tsl::elm::ToggleListItem(
                        Tr("Docked mode (1080p)", "底座模式（1080p）"), on, onText, offText);
                    hb->setStateChangedListener([](bool on) {
                        sftini::Set("homebrew_docked", on ? "1" : "0");
                        SftapReload();
                    });
                    list->addItem(hb);
                }
                list->addItem(new tsl::elm::CustomDrawer([](tsl::gfx::Renderer *r, s32 x, s32 y, s32 w, s32 h) {
                    r->drawString(Tr("Next app: R over a game, or a forwarder", "下个应用生效：按住 R 启动游戏或直装图标"),
                                  false, x + 15, y + 22, 16, r->a(tsl::style::color::ColorDescription));
                }), 36);

                frame->setContent(list);
                this->Refresh();
                return frame;
            }

            void update() override {
                if (++m_tick % 30 == 1) { this->Refresh(); }
            }

        private:
            void Refresh() {
                m_have = SftapStatus(&m_st);
                m_status = StatusText(m_have, m_st);
                if (m_have && m_st.state == LiveState_Streaming && m_st.game_fps_x10 != 0) {
                    char fps[24];
                    std::snprintf(fps, sizeof(fps), "%u.%u", m_st.game_fps_x10 / 10, m_st.game_fps_x10 % 10);
                    m_game = TrFmt("game {fps} fps", "游戏 {fps} fps", { { "{fps}", fps } });
                } else {
                    m_game.clear();
                }
                if (m_app != nullptr) {
                    if (!m_have || m_st.version < 3 || m_st.app_tid == 0) { m_app->setValue(Tr("No app", "无应用"), true); }
                    else { m_app->setValue(m_st.app_excluded ? Tr("OffShort", "关") : Tr("On", "开"), m_st.app_excluded != 0); }
                }
                if (m_toggle != nullptr && m_have && m_toggle->getState() != (m_st.enabled != 0)) {
                    m_toggle->setState(m_st.enabled != 0);
                }
                const Mode cur = CurrentMode();
                for (int i = 1; i <= 3; ++i) {
                    if (m_modes[i] == nullptr) { continue; }
                    if (cur == Mode::Unavailable) { m_modes[i]->setValue("-", true); }
                    else { m_modes[i]->setValue(static_cast<int>(cur) == i ? Tr("Active", "当前") : "", false); }
                }
            }

            StreamStatus m_st = {};
            bool m_have = false;
            u32 m_tick = 0;
            std::string m_status, m_game;
            tsl::elm::ToggleListItem *m_toggle = nullptr;
            tsl::elm::ListItem *m_app = nullptr;
            tsl::elm::ListItem *m_modes[4] = {};
            tsl::elm::ToggleListItem *m_patch = nullptr;
            PatchState m_patch_state = PatchState::Missing;
            bool m_patch_changed = false;     /* toggled since the last restart (in this overlay session) */
            bool m_cfg_home = false, m_cfg_ovl = false;   /* config.ini: what the next boot runs */
    };

    class FrameTapOverlay : public tsl::Overlay {
        public:
            void initServices() override {
                LoadLang();
            }
            void exitServices() override {
                if (g_sftap_open) { serviceClose(&g_sftap); g_sftap_open = false; }
                if (g_shmem_ok) { shmemClose(&g_shmem); g_shmem_ok = false; }
            }
            std::unique_ptr<tsl::Gui> loadInitialGui() override { return initially<MainGui>(); }
    };

}

int main(int argc, char **argv) {
    return tsl::loop<FrameTapOverlay>(argc, argv);
}
