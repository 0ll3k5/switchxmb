#pragma once

#include "types.hpp"
#include <string>

namespace xmb {

class ConfigManager {
public:
    static constexpr const char* kRootDir   = "sdmc:/switch/SwitchXMB";
    static constexpr const char* kCacheDir  = "sdmc:/switch/SwitchXMB/cache";
    static constexpr const char* kDlDir     = "sdmc:/switch/SwitchXMB/downloads";
    static constexpr const char* kConfigPath = "sdmc:/switch/SwitchXMB/config.json";

    static void EnsureDirectories();
    static AppConfig Load();
    static bool Save(const AppConfig& cfg);
};

} // namespace xmb
