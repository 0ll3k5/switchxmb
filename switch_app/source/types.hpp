#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace xmb {

enum class XmbCategory : int {
    Server    = 0,
    Games     = 1,
    Updates   = 2,
    Emulators = 3,
    Queue     = 4,
    Settings  = 5,
    Count     = 6
};

enum class ContentKind {
    Base,
    Update,
    Dlc,
    Rom
};

enum class JobState {
    Queued,
    Downloading,
    Installing,
    Paused,
    Completed,
    Failed,
    Cancelled
};

enum class WaveTheme : int {
    ClassicBlue = 0,
    Obsidian    = 1,
    Emerald     = 2,
    Crimson     = 3,
    Count       = 4
};

enum class SortMode : int {
    NewestFirst = 0,
    TitleAsc    = 1,
    SizeDesc    = 2,
    Count       = 3
};

struct ServerProfile {
    std::string label = "Дом LAN";
    std::string host = "192.168.1.50";
    uint16_t port = 8420;
    std::string username;
    std::string role = "guest";
    std::string accessToken;
};

struct TorrentEntry {
    std::string name;
    float progress = 0.0f;
    uint64_t speedBytes = 0;
    uint64_t sizeBytes = 0;
    std::string state;
};

struct GameEntry {
    std::string id;
    std::string title;
    std::string titleId;
    std::string version;
    uint32_t versionNum = 0;
    ContentKind kind = ContentKind::Base;
    std::string platform = "switch";
    std::string platformLabel = "Nintendo Switch";
    std::string targetSdDir = "sdmc:/switch/SwitchXMB/downloads";
    std::string format;
    uint64_t sizeBytes = 0;
    int64_t addedTs = 0;
    bool installedOnConsole = false;
    bool updateAvailable = false;
    std::string filename;
    std::string publisher;
    std::string description;
    std::string iconUrl;
    std::string downloadUrl;
};

struct DownloadJob {
    std::string jobId;
    GameEntry game;
    JobState state = JobState::Queued;
    uint64_t downloadedBytes = 0;
    uint64_t totalBytes = 0;
    double speedMBps = 0.0;
    std::string errorText;

    float Progress() const {
        if (totalBytes == 0) return 0.0f;
        float p = static_cast<float>(downloadedBytes) / static_cast<float>(totalBytes);
        return p > 1.0f ? 1.0f : (p < 0.0f ? 0.0f : p);
    }
};

struct AppConfig {
    std::string serverHost = "192.168.1.50";
    uint16_t serverPort = 8420;
    std::string accessToken;
    std::string username;
    std::string userRole = "guest";
    int activeProfileIdx = 0;
    std::vector<ServerProfile> profiles;

    bool directNcmInstall = false;
    bool autoStartQueue = true;
    int waveIntensity = 100;
    WaveTheme waveTheme = WaveTheme::ClassicBlue;
    SortMode sortMode = SortMode::NewestFirst;
    bool soundEnabled = true;

    std::string BaseUrl() const {
        return "http://" + serverHost + ":" + std::to_string(serverPort);
    }
};

struct SystemStatus {
    bool serverOnline = false;
    bool authRequired = false;
    bool loggedIn = false;
    std::string serverName = "Torrent-NAS";
    uint32_t wifiStrength = 0;
    uint32_t batteryPercent = 100;
    bool isCharging = false;
    uint64_t sdFreeBytes = 0;
    uint64_t serverFreeBytes = 0;
    uint64_t serverTotalBytes = 0;
    bool mediaLockActive = false;
    std::string clockText = "12:00";
};

inline std::string FormatBytes(uint64_t bytes) {
    char buf[64];
    constexpr double KB = 1024.0;
    constexpr double MB = KB * 1024.0;
    constexpr double GB = MB * 1024.0;

    if (bytes >= static_cast<uint64_t>(GB)) {
        std::snprintf(buf, sizeof(buf), "%.2f GB", static_cast<double>(bytes) / GB);
    } else if (bytes >= static_cast<uint64_t>(MB)) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / MB);
    } else if (bytes >= static_cast<uint64_t>(KB)) {
        std::snprintf(buf, sizeof(buf), "%.0f KB", static_cast<double>(bytes) / KB);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return std::string(buf);
}

inline std::string FormatSpeed(double mbps) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.1f MB/s", mbps);
    return std::string(buf);
}

inline std::string FormatEta(uint64_t remainingBytes, double speedMBps) {
    if (speedMBps <= 0.05 || remainingBytes == 0) return "";
    double secs = static_cast<double>(remainingBytes) / (speedMBps * 1024.0 * 1024.0);
    int totalSec = static_cast<int>(secs);
    char buf[48];
    if (totalSec >= 3600) {
        std::snprintf(buf, sizeof(buf), "~ %d ч %d мин", totalSec / 3600, (totalSec % 3600) / 60);
    } else if (totalSec >= 60) {
        std::snprintf(buf, sizeof(buf), "~ %d мин %d сек", totalSec / 60, totalSec % 60);
    } else {
        std::snprintf(buf, sizeof(buf), "~ %d сек", totalSec);
    }
    return std::string(buf);
}

inline const char* WaveThemeLabel(WaveTheme t) {
    switch (t) {
        case WaveTheme::ClassicBlue: return "Classic PS3 Blue";
        case WaveTheme::Obsidian:    return "OLED Obsidian";
        case WaveTheme::Emerald:     return "Emerald Glow";
        case WaveTheme::Crimson:     return "Crimson Pulse";
        default: return "Classic PS3 Blue";
    }
}

inline const char* SortModeLabel(SortMode m) {
    switch (m) {
        case SortMode::NewestFirst: return "Сначала новые";
        case SortMode::TitleAsc:    return "По алфавиту (А-Я)";
        case SortMode::SizeDesc:    return "По размеру";
        default: return "Сначала новые";
    }
}

inline const char* JobStateLabel(JobState st) {
    switch (st) {
        case JobState::Queued:      return "В очереди";
        case JobState::Downloading: return "Загрузка";
        case JobState::Installing:  return "Установка";
        case JobState::Paused:      return "Пауза";
        case JobState::Completed:   return "Готово";
        case JobState::Failed:      return "Ошибка";
        case JobState::Cancelled:   return "Отменено";
    }
    return "";
}

} // namespace xmb
