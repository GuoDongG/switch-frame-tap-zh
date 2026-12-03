/*
 * Localization helper for the Switch Frame Tap manager app (.nro).
 * Reads sdmc:/config/switch-frame-tap/lang/zh-Hans.json if present and falls
 * back to built-in Simplified Chinese strings.
 */
#pragma once
#include <string>
#include <unordered_map>
#include "../../common/sft_i18n_fmt.hpp"
#ifndef SFT_PREVIEW
#include <jansson.h>
#endif

namespace sftlang {

    inline std::unordered_map<std::string, std::string> g_map;
    inline bool g_loaded = false;

    inline void Load(const char *path = "sdmc:/config/switch-frame-tap/lang/zh-Hans.json") {
        if (g_loaded) { return; }
        g_loaded = true;
#ifndef SFT_PREVIEW
        json_error_t err;
        json_t *root = json_load_file(path, 0, &err);
        if (root == nullptr) { return; }
        if (json_is_object(root)) {
            const char *k = nullptr;
            json_t *v = nullptr;
            json_object_foreach(root, k, v) {
                if (k != nullptr && json_is_string(v)) {
                    const char *s = json_string_value(v);
                    if (s != nullptr && s[0] != '\0') { g_map[k] = s; }
                }
            }
        }
        json_decref(root);
#else
        (void)path;
#endif
    }

    inline const char *Tr(const char *key, const char *zh_default) {
        if (!g_loaded) { Load(); }
        if (auto it = g_map.find(key); it != g_map.end() && !it->second.empty()) {
            return it->second.c_str();
        }
        return zh_default;
    }

    inline std::string TrFmt(const char *key, const char *zh_default,
                             std::initializer_list<std::pair<const char *, std::string>> args) {
        return sfti18n::Fmt(Tr(key, zh_default), args);
    }

}
