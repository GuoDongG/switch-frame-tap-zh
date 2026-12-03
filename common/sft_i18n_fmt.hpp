/*
 * Shared safe placeholder formatting for Switch-side localization (overlay and manager).
 * Avoids printf-format vulnerabilities when loading user-edited zh-Hans.json strings.
 */
#pragma once
#include <initializer_list>
#include <string>
#include <utility>

namespace sfti18n {

    inline std::string Fmt(std::string tpl, std::initializer_list<std::pair<const char *, std::string>> args) {
        for (const auto &kv : args) {
            const std::string key = kv.first;
            if (key.empty()) { continue; }
            size_t pos = 0;
            while ((pos = tpl.find(key, pos)) != std::string::npos) {
                tpl.replace(pos, key.size(), kv.second);
                pos += kv.second.size();
            }
        }
        return tpl;
    }

}
