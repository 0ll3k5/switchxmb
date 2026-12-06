#pragma once

#include "types.hpp"

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace xmb {

struct UiState {
    XmbCategory activeCategory = XmbCategory::Games;
    int selectedRow = 0;
    float animCatX = 1.0f;
    float animRowY = 0.0f;
    float waveTime = 0.0f;
    std::string searchQuery;
    int romPlatformFilterIdx = 0;
    std::unordered_set<std::string> batchSelectedIds;
    std::string activePairCode;
    std::string toastMessage;
    float toastTimer = 0.0f;

    bool splashActive = true;
    bool splashExiting = false;
    float splashTime = 0.0f;
    float splashAlpha = 0.0f;
    float splashProgress = 0.1f;
    std::string splashStatus = "Подключение к серверу...";
    float xmbEnterProgress = 0.0f;
};

class XmbRenderer {
public:
    static constexpr int kScreenW = 1280;
    static constexpr int kScreenH = 720;

    bool Init();
    void Shutdown();

    void NotifyIconCached(const std::string& gameId, const std::string& localPath);
    void ClearIconCacheTextures();
    void Render(
        const UiState& ui,
        const AppConfig& cfg,
        const SystemStatus& status,
        const std::vector<GameEntry>& categoryItems,
        const std::vector<DownloadJob>& jobs,
        const std::vector<TorrentEntry>& torrents
    );

private:
    void DrawOledWaveBackground(
        float timeSec,
        int intensity,
        WaveTheme theme,
        SDL_Texture* currBackdrop,
        SDL_Texture* prevBackdrop,
        float fadeAlpha
    );
    void DrawRadialGlow(int cx, int cy, float radius, SDL_Color coreColor);
    void DrawTopStatusBar(const AppConfig& cfg, const SystemStatus& status);
    void DrawHorizontalCategories(const UiState& ui);
    void DrawCategoryIcon(XmbCategory cat, int cx, int cy, bool active);
    void DrawVerticalList(
        const UiState& ui,
        const AppConfig& cfg,
        const std::vector<GameEntry>& items,
        const std::vector<DownloadJob>& jobs
    );
    void DrawPreviewPanel(
        const UiState& ui,
        const AppConfig& cfg,
        const SystemStatus& status,
        const std::vector<GameEntry>& items,
        const std::vector<DownloadJob>& jobs,
        const std::vector<TorrentEntry>& torrents
    );
    void DrawFooterHints(XmbCategory cat, size_t batchCount);
    void DrawSplashScreen(const UiState& ui);
    void LoadSplashTexture();

    enum class TextAlign {
        Left,
        Center,
        Right
    };

    void DrawRoundedRect(SDL_Rect rect, int radius, SDL_Color fill, SDL_Color border);
    void DrawText(TTF_Font* font, const std::string& text, int x, int y, SDL_Color color, int maxWidth = 0);
    void DrawTextAligned(TTF_Font* font, const std::string& text, int x, int y, SDL_Color color, TextAlign align);
    int MeasureTextWidth(TTF_Font* font, const std::string& text);
    SDL_Texture* GetOrLoadIcon(const std::string& gameId);

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    TTF_Font* fontTitle_ = nullptr;
    TTF_Font* fontMedium_ = nullptr;
    TTF_Font* fontSmall_ = nullptr;
    TTF_Font* fontTiny_ = nullptr;

    std::string currBackdropId_;
    std::string prevBackdropId_;
    float backdropFade_ = 1.0f;

    std::unordered_map<std::string, std::string> iconPaths_;
    std::unordered_map<std::string, SDL_Texture*> iconTextures_;

    SDL_Texture* splashTex_ = nullptr;
    int splashTexW_ = 0;
    int splashTexH_ = 0;
};

} // namespace xmb
