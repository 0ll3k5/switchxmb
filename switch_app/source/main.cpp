#include "config.hpp"
#include "download_queue.hpp"
#include "http_client.hpp"
#include "input_handler.hpp"
#include "types.hpp"
#include "xmb_audio.hpp"
#include "xmb_renderer.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <dirent.h>
#include <mutex>
#include <switch.h>
#include <sys/statvfs.h>
#include <thread>
#include <unordered_set>
#include <vector>

using namespace xmb;

static std::string OpenSwkbd(const char* header, const std::string& initialText, int maxLen = 64, bool isPassword = false) {
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) {
        return initialText;
    }
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetHeaderText(&kbd, header);
    swkbdConfigSetInitialText(&kbd, initialText.c_str());
    swkbdConfigSetStringLenMax(&kbd, maxLen);
    if (isPassword) {
        swkbdConfigSetPasswordFlag(&kbd, 1);
    }

    char outBuf[128] = {0};
    Result rc = swkbdShow(&kbd, outBuf, sizeof(outBuf));
    swkbdClose(&kbd);
    if (R_SUCCEEDED(rc) && outBuf[0] != '\0') {
        return std::string(outBuf);
    }
    return initialText;
}

static bool ContainsCaseInsensitive(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return true;
    auto it = std::search(
        haystack.begin(), haystack.end(),
        needle.begin(), needle.end(),
        [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
        }
    );
    return it != haystack.end();
}

static std::unordered_set<uint64_t> QueryInstalledApplicationIds() {
    std::unordered_set<uint64_t> ids;
    if (R_FAILED(nsInitialize())) {
        return ids;
    }

    constexpr s32 kBatch = 128;
    std::vector<NsApplicationRecord> records(kBatch);
    s32 offset = 0;
    s32 outCount = 0;
    while (R_SUCCEEDED(nsListApplicationRecord(records.data(), kBatch, offset, &outCount)) && outCount > 0) {
        for (s32 i = 0; i < outCount; ++i) {
            ids.insert(records[i].application_id);
        }
        offset += outCount;
        if (outCount < kBatch) break;
    }

    nsExit();
    return ids;
}

static uint64_t ParseBaseTitleIdHex(const std::string& tidHex) {
    if (tidHex.size() != 16) return 0;
    uint64_t val = std::strtoull(tidHex.c_str(), nullptr, 16);
    return val & ~0xFFFULL;
}

static void PurgeIconCacheDir() {
    DIR* dir = opendir(ConfigManager::kCacheDir);
    if (!dir) return;
    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr) {
        std::string name = ent->d_name;
        if (name == "." || name == "..") continue;
        std::string full = std::string(ConfigManager::kCacheDir) + "/" + name;
        std::remove(full.c_str());
    }
    closedir(dir);
}

static const char* kRomFilterIds[7] = {"all", "psp", "psx", "gba", "snes", "n64", "nds"};

static std::vector<GameEntry> FilterAndSortGames(
    const std::vector<GameEntry>& all,
    XmbCategory cat,
    const std::string& searchQuery,
    int romFilterIdx,
    SortMode sortMode
) {
    std::vector<GameEntry> out;
    for (const auto& g : all) {
        bool catMatch = false;
        if (cat == XmbCategory::Games && g.kind == ContentKind::Base) {
            catMatch = true;
        } else if (cat == XmbCategory::Updates && (g.kind == ContentKind::Update || g.kind == ContentKind::Dlc)) {
            catMatch = true;
        } else if (cat == XmbCategory::Emulators && g.kind == ContentKind::Rom) {
            if (romFilterIdx > 0 && romFilterIdx < 7) {
                catMatch = (g.platform == kRomFilterIds[romFilterIdx]);
            } else {
                catMatch = true;
            }
        }
        if (!catMatch) continue;
        if (!searchQuery.empty() &&
            !ContainsCaseInsensitive(g.title, searchQuery) &&
            !ContainsCaseInsensitive(g.platformLabel, searchQuery)) {
            continue;
        }
        out.push_back(g);
    }

    if (sortMode == SortMode::NewestFirst) {
        std::sort(out.begin(), out.end(), [](const GameEntry& a, const GameEntry& b) {
            if (a.addedTs != b.addedTs) return a.addedTs > b.addedTs;
            return a.title < b.title;
        });
    } else if (sortMode == SortMode::SizeDesc) {
        std::sort(out.begin(), out.end(), [](const GameEntry& a, const GameEntry& b) {
            if (a.sizeBytes != b.sizeBytes) return a.sizeBytes > b.sizeBytes;
            return a.title < b.title;
        });
    } else {
        std::sort(out.begin(), out.end(), [](const GameEntry& a, const GameEntry& b) {
            return a.title < b.title;
        });
    }

    return out;
}

int main(int argc, char* argv[]) {
    socketInitializeDefault();
    romfsInit();
    plInitialize(PlServiceType_User);
    psmInitialize();
    nifmInitialize(NifmServiceType_User);
    HttpClient::GlobalInit();

    AppConfig config = ConfigManager::Load();
    SystemStatus sysStatus{};

    XmbRenderer renderer;
    if (!renderer.Init()) {
        HttpClient::GlobalCleanup();
        nifmExit();
        psmExit();
        plExit();
        romfsExit();
        socketExit();
        return -1;
    }

    XmbAudio audio;
    audio.Init();

    InputHandler input;
    input.Init();

    DownloadQueue queue;
    queue.Start(config);

    std::mutex libMutex;
    std::vector<GameEntry> fullLibrary;
    std::vector<TorrentEntry> activeTorrents;
    std::atomic<bool> refreshRequested{true};
    std::atomic<bool> torrentsRequested{true};
    std::atomic<bool> firstLibraryDone{false};
    std::atomic<bool> appRunning{true};

    std::thread netThread([&]() {
        int torrentTick = 0;
        while (appRunning.load()) {
            if (refreshRequested.exchange(false)) {
                AppConfig cfgSnap = config;
                HealthInfo healthInfo = HttpClient::FetchHealth(cfgSnap);
                LibraryResponse resp = HttpClient::FetchLibrary(cfgSnap);
                auto installedAppIds = QueryInstalledApplicationIds();

                if (resp.ok) {
                    std::unordered_set<uint64_t> updateBaseIds;
                    for (const auto& item : resp.items) {
                        if (item.kind == ContentKind::Update) {
                            updateBaseIds.insert(ParseBaseTitleIdHex(item.titleId));
                        }
                    }
                    for (auto& g : resp.items) {
                        if (g.kind != ContentKind::Rom) {
                            uint64_t baseId = ParseBaseTitleIdHex(g.titleId);
                            g.installedOnConsole = (baseId != 0 && installedAppIds.count(baseId) > 0);
                            if (g.kind == ContentKind::Base && g.installedOnConsole && updateBaseIds.count(baseId) > 0) {
                                g.updateAvailable = true;
                            }
                        }
                    }
                }

                {
                    std::lock_guard<std::mutex> lock(libMutex);
                    sysStatus.serverOnline = resp.ok || healthInfo.ok;
                    sysStatus.authRequired = resp.authRequired;
                    if (healthInfo.ok) {
                        sysStatus.serverFreeBytes = healthInfo.diskFreeBytes;
                        sysStatus.serverTotalBytes = healthInfo.diskTotalBytes;
                        if (!healthInfo.serverName.empty()) {
                            sysStatus.serverName = healthInfo.serverName;
                        }
                    }
                    if (resp.ok) {
                        sysStatus.serverName = resp.serverName;
                        fullLibrary = resp.items;
                    }
                }
                firstLibraryDone.store(true);
                if (resp.ok) {
                    for (const auto& g : resp.items) {
                        if (!appRunning.load()) break;
                        std::string localPath;
                        if (HttpClient::EnsureIconCached(cfgSnap, g, localPath)) {
                            renderer.NotifyIconCached(g.id, localPath);
                        }
                    }
                }
            }

            if (torrentsRequested.exchange(false) || (++torrentTick >= 75)) {
                torrentTick = 0;
                auto tList = HttpClient::FetchTorrents(config);
                std::lock_guard<std::mutex> lock(libMutex);
                activeTorrents = std::move(tList);
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(80));
        }
    });

    UiState ui;
    auto prevTime = std::chrono::steady_clock::now();
    float statusPollTimer = 0.0f;
    float pairPollTimer = 0.0f;

    while (appletMainLoop() && appRunning.load()) {
        auto now = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(now - prevTime).count();
        prevTime = now;
        if (dt > 0.05f) dt = 0.05f;

        ui.waveTime += dt;
        if (ui.toastTimer > 0.0f) ui.toastTimer -= dt;

        // Poll PIN pairing approval if an active PIN is waiting
        if (!ui.activePairCode.empty()) {
            pairPollTimer -= dt;
            if (pairPollTimer <= 0.0f) {
                pairPollTimer = 2.0f;
                AuthResult pr = HttpClient::PollPairStatus(config, ui.activePairCode);
                if (pr.ok) {
                    config.accessToken = pr.token;
                    config.username = pr.username;
                    config.userRole = pr.role;
                    if (!config.profiles.empty()) {
                        auto& prof = config.profiles[config.activeProfileIdx % config.profiles.size()];
                        prof.accessToken = pr.token;
                        prof.username = pr.username;
                        prof.role = pr.role;
                    }
                    ConfigManager::Save(config);
                    queue.UpdateConfig(config);
                    ui.activePairCode.clear();
                    refreshRequested.store(true);
                    ui.toastMessage = "Вход выполнен: " + pr.username + " (" + pr.role + ")";
                    ui.toastTimer = 2.6f;
                    audio.PlayConfirm(config.soundEnabled);
                } else if (!pr.pending && !pr.error.empty()) {
                    ui.activePairCode.clear();
                    ui.toastMessage = pr.error;
                    ui.toastTimer = 2.0f;
                }
            }
        }

        statusPollTimer -= dt;
        if (statusPollTimer <= 0.0f) {
            statusPollTimer = 2.0f;
            u32 bat = 100;
            if (R_SUCCEEDED(psmGetBatteryChargePercentage(&bat))) {
                sysStatus.batteryPercent = bat;
            }
            NifmInternetConnectionType connType;
            u32 wifiStr = 0;
            NifmInternetConnectionStatus connStat;
            if (R_SUCCEEDED(nifmGetInternetConnectionStatus(&connType, &wifiStr, &connStat))) {
                sysStatus.wifiStrength = (connStat == NifmInternetConnectionStatus_Connected) ? wifiStr : 0;
            }
            struct statvfs sdmcStat {};
            if (statvfs("sdmc:/", &sdmcStat) == 0) {
                sysStatus.sdFreeBytes = static_cast<uint64_t>(sdmcStat.f_bavail) * static_cast<uint64_t>(sdmcStat.f_frsize);
            }
            std::time_t tt = std::time(nullptr);
            if (std::tm* lt = std::localtime(&tt)) {
                char tbuf[16];
                std::snprintf(tbuf, sizeof(tbuf), "%02d:%02d", lt->tm_hour, lt->tm_min);
                sysStatus.clockText = tbuf;
            }
        }

        bool needAwake = queue.HasActiveOrQueued();
        if (needAwake != sysStatus.mediaLockActive) {
            appletSetMediaPlaybackState(needAwake);
            sysStatus.mediaLockActive = needAwake;
        }

        std::vector<GameEntry> libCopy;
        std::vector<TorrentEntry> torrentsCopy;
        {
            std::lock_guard<std::mutex> lock(libMutex);
            libCopy = fullLibrary;
            torrentsCopy = activeTorrents;
        }
        auto visibleGames = FilterAndSortGames(
            libCopy,
            ui.activeCategory,
            ui.searchQuery,
            ui.romPlatformFilterIdx,
            config.sortMode
        );
        auto jobsSnapshot = queue.Snapshot();

        int maxRows = 0;
        if (ui.activeCategory == XmbCategory::Games ||
            ui.activeCategory == XmbCategory::Updates ||
            ui.activeCategory == XmbCategory::Emulators) {
            maxRows = static_cast<int>(visibleGames.size());
        } else if (ui.activeCategory == XmbCategory::Queue) {
            maxRows = static_cast<int>(jobsSnapshot.size());
        } else if (ui.activeCategory == XmbCategory::Server) {
            maxRows = 6;
        } else {
            maxRows = 8;
        }

        if (maxRows == 0) {
            ui.selectedRow = 0;
        } else if (ui.selectedRow >= maxRows) {
            ui.selectedRow = maxRows - 1;
        }

        InputState in = input.Poll(dt);
        if (in.exitApp) {
            appRunning.store(false);
            break;
        }

        if (ui.splashActive) {
            ui.splashTime += dt;
            if (!ui.splashExiting) {
                ui.splashAlpha = std::min(1.0f, ui.splashTime / 0.6f);
                if (ui.splashTime < 1.1f && !firstLibraryDone.load()) {
                    ui.splashStatus = "Подключение к серверу...";
                    ui.splashProgress = std::min(0.55f, 0.12f + (ui.splashTime / 1.1f) * 0.43f);
                } else {
                    ui.splashStatus = "Загрузка библиотеки...";
                    float tProg = 0.55f + std::min(0.39f, std::max(0.0f, ui.splashTime - 1.1f) * 0.30f);
                    ui.splashProgress = firstLibraryDone.load() ? std::max(tProg, 0.90f) : tProg;
                }

                bool skipPressed = in.confirm || in.back || in.touchTap;
                bool readyAuto = (ui.splashTime >= 2.3f && firstLibraryDone.load()) || (ui.splashTime >= 6.0f);
                if (skipPressed || readyAuto) {
                    if (skipPressed) {
                        audio.PlayConfirm(config.soundEnabled);
                    }
                    ui.splashExiting = true;
                    ui.splashProgress = 1.0f;
                    ui.xmbEnterProgress = 0.0f;
                }
            } else {
                ui.splashAlpha = std::max(0.0f, ui.splashAlpha - dt / 0.7f);
                ui.xmbEnterProgress = std::min(1.0f, ui.xmbEnterProgress + dt / 0.7f);
                if (ui.splashAlpha <= 0.0f) {
                    ui.splashActive = false;
                    ui.splashExiting = false;
                    ui.xmbEnterProgress = 1.0f;
                }
            }
        }

        bool blockNav = (ui.splashActive && !ui.splashExiting);

        if (!blockNav && in.left) {
            int c = static_cast<int>(ui.activeCategory);
            ui.activeCategory = static_cast<XmbCategory>((c + static_cast<int>(XmbCategory::Count) - 1) % static_cast<int>(XmbCategory::Count));
            ui.selectedRow = 0;
            audio.PlayTick(config.soundEnabled);
        }
        if (!blockNav && in.right) {
            int c = static_cast<int>(ui.activeCategory);
            ui.activeCategory = static_cast<XmbCategory>((c + 1) % static_cast<int>(XmbCategory::Count));
            ui.selectedRow = 0;
            audio.PlayTick(config.soundEnabled);
        }
        if (!blockNav && in.up && maxRows > 0) {
            ui.selectedRow = (ui.selectedRow - 1 + maxRows) % maxRows;
            audio.PlayTick(config.soundEnabled);
        }
        if (!blockNav && in.down && maxRows > 0) {
            ui.selectedRow = (ui.selectedRow + 1) % maxRows;
            audio.PlayTick(config.soundEnabled);
        }
        if (!blockNav && in.pageUp) {
            int c = static_cast<int>(ui.activeCategory);
            ui.activeCategory = static_cast<XmbCategory>((c + static_cast<int>(XmbCategory::Count) - 1) % static_cast<int>(XmbCategory::Count));
            ui.selectedRow = 0;
            audio.PlayTick(config.soundEnabled);
        }
        if (!blockNav && in.pageDown) {
            int c = static_cast<int>(ui.activeCategory);
            ui.activeCategory = static_cast<XmbCategory>((c + 1) % static_cast<int>(XmbCategory::Count));
            ui.selectedRow = 0;
            audio.PlayTick(config.soundEnabled);
        }
        if (!blockNav && ui.activeCategory == XmbCategory::Emulators) {
            if (in.filterPrev) {
                ui.romPlatformFilterIdx = (ui.romPlatformFilterIdx + 6) % 7;
                ui.selectedRow = 0;
                audio.PlayTick(config.soundEnabled);
            }
            if (in.filterNext) {
                ui.romPlatformFilterIdx = (ui.romPlatformFilterIdx + 1) % 7;
                ui.selectedRow = 0;
                audio.PlayTick(config.soundEnabled);
            }
        }
        if (!blockNav && in.cycleSort) {
            int nextSort = (static_cast<int>(config.sortMode) + 1) % static_cast<int>(SortMode::Count);
            config.sortMode = static_cast<SortMode>(nextSort);
            ConfigManager::Save(config);
            ui.toastMessage = "Сортировка: " + std::string(SortModeLabel(config.sortMode));
            ui.toastTimer = 1.8f;
            audio.PlayTick(config.soundEnabled);
        }
        if (!blockNav && in.toggleSelect &&
            (ui.activeCategory == XmbCategory::Games ||
             ui.activeCategory == XmbCategory::Updates ||
             ui.activeCategory == XmbCategory::Emulators) &&
            !visibleGames.empty()) {
            const auto& g = visibleGames[ui.selectedRow];
            if (ui.batchSelectedIds.count(g.id)) {
                ui.batchSelectedIds.erase(g.id);
            } else {
                ui.batchSelectedIds.insert(g.id);
            }
            audio.PlayTick(config.soundEnabled);
        }
        if (!blockNav && in.search) {
            if (!ui.searchQuery.empty()) {
                ui.searchQuery.clear();
                ui.toastMessage = "Фильтр поиска сброшен";
                ui.toastTimer = 1.8f;
            } else {
                ui.searchQuery = OpenSwkbd("Поиск игр / ROM (пусто — отмена)", "", 40);
                ui.selectedRow = 0;
            }
            audio.PlayConfirm(config.soundEnabled);
        }
        if (!blockNav && in.refresh) {
            ui.activeCategory = (ui.activeCategory == XmbCategory::Queue)
                ? XmbCategory::Games
                : XmbCategory::Queue;
            ui.selectedRow = 0;
            audio.PlayTick(config.soundEnabled);
        }

        if (!blockNav && in.confirm) {
            const bool isItemList =
                ui.activeCategory == XmbCategory::Games ||
                ui.activeCategory == XmbCategory::Updates ||
                ui.activeCategory == XmbCategory::Emulators;

            if (isItemList && !visibleGames.empty()) {
                audio.PlayConfirm(config.soundEnabled);
                if (!ui.batchSelectedIds.empty()) {
                    int addedCount = 0;
                    uint64_t totalBatchBytes = 0;
                    std::vector<GameEntry> batch;
                    for (const auto& item : libCopy) {
                        if (ui.batchSelectedIds.count(item.id)) {
                            batch.push_back(item);
                            totalBatchBytes += item.sizeBytes;
                        }
                    }
                    if (sysStatus.sdFreeBytes > 0 && sysStatus.sdFreeBytes < totalBatchBytes + (32ULL * 1024ULL * 1024ULL)) {
                        ui.toastMessage = "Недостаточно места на SD для выбранных файлов!";
                    } else {
                        for (const auto& item : batch) {
                            if (queue.Enqueue(item)) ++addedCount;
                        }
                        ui.batchSelectedIds.clear();
                        ui.toastMessage = "Добавлено в очередь: " + std::to_string(addedCount) + " шт.";
                    }
                    ui.toastTimer = 2.4f;
                } else {
                    const auto& g = visibleGames[ui.selectedRow];
                    if (sysStatus.sdFreeBytes > 0 && sysStatus.sdFreeBytes < g.sizeBytes + (32ULL * 1024ULL * 1024ULL)) {
                        ui.toastMessage = "Недостаточно места на SD-карте!";
                    } else if (queue.Enqueue(g)) {
                        ui.toastMessage = "Добавлено в очередь: " + g.title;
                    } else {
                        ui.toastMessage = "Уже в очереди: " + g.title;
                    }
                    ui.toastTimer = 2.4f;
                }
            } else if (ui.activeCategory == XmbCategory::Queue && !jobsSnapshot.empty()) {
                audio.PlayConfirm(config.soundEnabled);
                queue.TogglePause(jobsSnapshot[ui.selectedRow].jobId);
            } else if (ui.activeCategory == XmbCategory::Server) {
                audio.PlayConfirm(config.soundEnabled);
                if (ui.selectedRow == 0 && !config.profiles.empty()) {
                    config.activeProfileIdx = (config.activeProfileIdx + 1) % static_cast<int>(config.profiles.size());
                    const auto& prof = config.profiles[config.activeProfileIdx];
                    config.serverHost = prof.host;
                    config.serverPort = prof.port;
                    config.accessToken = prof.accessToken;
                    config.username = prof.username;
                    config.userRole = prof.role;
                    ConfigManager::Save(config);
                    queue.UpdateConfig(config);
                    refreshRequested.store(true);
                    torrentsRequested.store(true);
                    ui.toastMessage = "Профиль: " + prof.label + " (" + prof.host + ")";
                    ui.toastTimer = 2.2f;
                } else if (ui.selectedRow == 1) {
                    std::string user = OpenSwkbd("Логин на сервере (например admin)", config.username.empty() ? "admin" : config.username, 32);
                    std::string pass = OpenSwkbd("Пароль или токен доступа", "", 64, true);
                    if (!user.empty()) {
                        AuthResult ar = HttpClient::Login(config, user, pass);
                        if (ar.ok) {
                            config.accessToken = ar.token;
                            config.username = ar.username;
                            config.userRole = ar.role;
                            if (!config.profiles.empty()) {
                                auto& prof = config.profiles[config.activeProfileIdx % config.profiles.size()];
                                prof.accessToken = ar.token;
                                prof.username = ar.username;
                                prof.role = ar.role;
                            }
                            ConfigManager::Save(config);
                            queue.UpdateConfig(config);
                            refreshRequested.store(true);
                            ui.toastMessage = "Вход выполнен: " + ar.username;
                        } else {
                            ui.toastMessage = ar.error.empty() ? "Ошибка входа" : ar.error;
                        }
                        ui.toastTimer = 2.4f;
                    }
                } else if (ui.selectedRow == 2) {
                    AuthResult pr = HttpClient::RequestPairCode(config);
                    if (pr.ok) {
                        ui.activePairCode = pr.pairCode;
                        pairPollTimer = 1.5f;
                        ui.toastMessage = "PIN: " + pr.pairCode + " (подтвердите на /pair)";
                    } else {
                        ui.toastMessage = pr.error;
                    }
                    ui.toastTimer = 3.0f;
                } else if (ui.selectedRow == 3) {
                    DiscoveredServer found = HttpClient::DiscoverServerUdp(1200);
                    if (found.found) {
                        config.serverHost = found.host;
                        config.serverPort = found.port;
                        if (!config.profiles.empty()) {
                            config.profiles[config.activeProfileIdx % config.profiles.size()].host = found.host;
                            config.profiles[config.activeProfileIdx % config.profiles.size()].port = found.port;
                        }
                        ConfigManager::Save(config);
                        queue.UpdateConfig(config);
                        refreshRequested.store(true);
                        ui.toastMessage = "Найден сервер: " + found.name + " (" + found.host + ")";
                    } else {
                        ui.toastMessage = "Сервер в сети не ответил на UDP 8421";
                    }
                    ui.toastTimer = 2.6f;
                } else if (ui.selectedRow == 4) {
                    config.serverHost = OpenSwkbd("IP-адрес торрент-сервера", config.serverHost, 48);
                    std::string pStr = OpenSwkbd("Порт сервера", std::to_string(config.serverPort), 6);
                    int p = std::atoi(pStr.c_str());
                    if (p > 0 && p <= 65535) {
                        config.serverPort = static_cast<uint16_t>(p);
                    }
                    if (!config.profiles.empty()) {
                        config.profiles[config.activeProfileIdx % config.profiles.size()].host = config.serverHost;
                        config.profiles[config.activeProfileIdx % config.profiles.size()].port = config.serverPort;
                    }
                    ConfigManager::Save(config);
                    queue.UpdateConfig(config);
                    refreshRequested.store(true);
                } else if (ui.selectedRow == 5) {
                    refreshRequested.store(true);
                    torrentsRequested.store(true);
                    ui.toastMessage = "Пересканирование библиотеки...";
                    ui.toastTimer = 2.0f;
                }
            } else if (ui.activeCategory == XmbCategory::Settings) {
                audio.PlayConfirm(config.soundEnabled);
                if (ui.selectedRow == 0) {
                    int nextTheme = (static_cast<int>(config.waveTheme) + 1) % static_cast<int>(WaveTheme::Count);
                    config.waveTheme = static_cast<WaveTheme>(nextTheme);
                    ConfigManager::Save(config);
                } else if (ui.selectedRow == 1) {
                    config.soundEnabled = !config.soundEnabled;
                    ConfigManager::Save(config);
                } else if (ui.selectedRow == 2) {
                    int nextSort = (static_cast<int>(config.sortMode) + 1) % static_cast<int>(SortMode::Count);
                    config.sortMode = static_cast<SortMode>(nextSort);
                    ConfigManager::Save(config);
                } else if (ui.selectedRow == 3) {
                    config.directNcmInstall = !config.directNcmInstall;
                    ConfigManager::Save(config);
                    queue.UpdateConfig(config);
                } else if (ui.selectedRow == 4) {
                    config.waveIntensity = (config.waveIntensity + 25) % 125;
                    ConfigManager::Save(config);
                } else if (ui.selectedRow == 5) {
                    queue.ClearFinished();
                    ui.toastMessage = "Очередь очищена";
                    ui.toastTimer = 1.8f;
                } else if (ui.selectedRow == 6) {
                    renderer.ClearIconCacheTextures();
                    PurgeIconCacheDir();
                    HttpClient::ClearServerCache(config);
                    refreshRequested.store(true);
                    ui.toastMessage = "Кэш обложек сброшен";
                    ui.toastTimer = 1.8f;
                } else if (ui.selectedRow == 7) {
                    firstLibraryDone.store(false);
                    refreshRequested.store(true);
                    ui.splashActive = true;
                    ui.splashExiting = false;
                    ui.splashTime = 0.0f;
                    ui.splashAlpha = 0.0f;
                    ui.splashProgress = 0.12f;
                    ui.splashStatus = "Подключение к серверу...";
                    ui.xmbEnterProgress = 0.0f;
                }
            }
        }

        if (!blockNav && in.back && ui.activeCategory == XmbCategory::Queue && !jobsSnapshot.empty()) {
            audio.PlayCancel(config.soundEnabled);
            queue.Cancel(jobsSnapshot[ui.selectedRow].jobId);
        } else if (!blockNav && in.back && !ui.batchSelectedIds.empty()) {
            audio.PlayCancel(config.soundEnabled);
            ui.batchSelectedIds.clear();
            ui.toastMessage = "Выделение снято";
            ui.toastTimer = 1.5f;
        } else if (!blockNav && in.back && !ui.activePairCode.empty()) {
            audio.PlayCancel(config.soundEnabled);
            ui.activePairCode.clear();
        }

        float targetX = static_cast<float>(static_cast<int>(ui.activeCategory));
        float targetY = static_cast<float>(ui.selectedRow);
        ui.animCatX += (targetX - ui.animCatX) * std::min(1.0f, dt * 13.0f);
        ui.animRowY += (targetY - ui.animRowY) * std::min(1.0f, dt * 14.0f);

        renderer.Render(ui, config, sysStatus, visibleGames, jobsSnapshot, torrentsCopy);
    }

    if (sysStatus.mediaLockActive) {
        appletSetMediaPlaybackState(false);
    }
    appRunning.store(false);
    if (netThread.joinable()) netThread.join();
    queue.Stop();
    audio.Shutdown();
    renderer.Shutdown();

    HttpClient::GlobalCleanup();
    nifmExit();
    psmExit();
    plExit();
    romfsExit();
    socketExit();
    return 0;
}
