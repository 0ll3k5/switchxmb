#include "xmb_renderer.hpp"

#include <SDL2/SDL_image.h>
#include <algorithm>
#include <cmath>
#include <switch.h>

namespace xmb {

static TTF_Font* OpenSwitchSharedFont(int ptSize) {
    PlFontData fontData{};
    if (R_SUCCEEDED(plGetSharedFontByType(&fontData, PlSharedFontType_Standard))) {
        SDL_RWops* rw = SDL_RWFromConstMem(fontData.address, static_cast<int>(fontData.size));
        if (rw) {
            TTF_Font* f = TTF_OpenFontRW(rw, 1, ptSize);
            if (f) return f;
        }
    }
    return TTF_OpenFont("romfs:/font.ttf", ptSize);
}

bool XmbRenderer::Init() {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) < 0) return false;
    if ((IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG) & IMG_INIT_PNG) == 0) return false;
    if (TTF_Init() < 0) return false;

    window_ = SDL_CreateWindow(
        "SwitchXMB",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        kScreenW,
        kScreenH,
        0
    );
    if (!window_) return false;

    renderer_ = SDL_CreateRenderer(
        window_,
        -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC
    );
    if (!renderer_) return false;

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    fontTitle_  = OpenSwitchSharedFont(30);
    fontMedium_ = OpenSwitchSharedFont(21);
    fontSmall_  = OpenSwitchSharedFont(16);
    fontTiny_   = OpenSwitchSharedFont(13);

    LoadSplashTexture();

    return fontTitle_ && fontMedium_ && fontSmall_ && fontTiny_;
}

void XmbRenderer::LoadSplashTexture() {
    if (splashTex_) {
        SDL_DestroyTexture(splashTex_);
        splashTex_ = nullptr;
    }
    const char* candidates[2] = {
        "sdmc:/switch/SwitchXMB/assets/splash.jpg",
        "romfs:/splash.jpg"
    };
    for (const char* path : candidates) {
        SDL_Surface* surf = IMG_Load(path);
        if (surf) {
            splashTex_ = SDL_CreateTextureFromSurface(renderer_, surf);
            SDL_FreeSurface(surf);
            if (splashTex_) {
                SDL_QueryTexture(splashTex_, nullptr, nullptr, &splashTexW_, &splashTexH_);
                SDL_SetTextureBlendMode(splashTex_, SDL_BLENDMODE_BLEND);
                break;
            }
        }
    }
}

void XmbRenderer::Shutdown() {
    ClearIconCacheTextures();
    if (splashTex_) {
        SDL_DestroyTexture(splashTex_);
        splashTex_ = nullptr;
    }

    if (fontTitle_)  TTF_CloseFont(fontTitle_);
    if (fontMedium_) TTF_CloseFont(fontMedium_);
    if (fontSmall_)  TTF_CloseFont(fontSmall_);
    if (fontTiny_)   TTF_CloseFont(fontTiny_);

    if (renderer_) SDL_DestroyRenderer(renderer_);
    if (window_)   SDL_DestroyWindow(window_);

    TTF_Quit();
    IMG_Quit();
    SDL_Quit();
}

void XmbRenderer::ClearIconCacheTextures() {
    for (auto& kv : iconTextures_) {
        if (kv.second) SDL_DestroyTexture(kv.second);
    }
    iconTextures_.clear();
}

void XmbRenderer::NotifyIconCached(const std::string& gameId, const std::string& localPath) {
    iconPaths_[gameId] = localPath;
}

SDL_Texture* XmbRenderer::GetOrLoadIcon(const std::string& gameId) {
    auto it = iconTextures_.find(gameId);
    if (it != iconTextures_.end()) {
        return it->second;
    }
    auto pathIt = iconPaths_.find(gameId);
    if (pathIt == iconPaths_.end()) {
        return nullptr;
    }
    SDL_Surface* surf = IMG_Load(pathIt->second.c_str());
    if (!surf) return nullptr;

    SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer_, surf);
    SDL_FreeSurface(surf);
    if (tex) {
        iconTextures_[gameId] = tex;
    }
    return tex;
}

int XmbRenderer::MeasureTextWidth(TTF_Font* font, const std::string& text) {
    if (!font || text.empty()) return 0;
    int w = 0;
    int h = 0;
    if (TTF_SizeUTF8(font, text.c_str(), &w, &h) == 0) {
        return w;
    }
    return static_cast<int>(text.size() * 8);
}

void XmbRenderer::DrawTextAligned(TTF_Font* font, const std::string& text, int x, int y, SDL_Color color, TextAlign align) {
    if (!font || text.empty()) return;
    int w = MeasureTextWidth(font, text);
    int drawX = x;
    if (align == TextAlign::Center) {
        drawX = x - w / 2;
    } else if (align == TextAlign::Right) {
        drawX = x - w;
    }
    DrawText(font, text, drawX, y, color);
}

void XmbRenderer::DrawText(TTF_Font* font, const std::string& text, int x, int y, SDL_Color color, int maxWidth) {
    if (!font || text.empty()) return;
    SDL_Surface* surf = (maxWidth > 0)
        ? TTF_RenderUTF8_Blended_Wrapped(font, text.c_str(), color, static_cast<Uint32>(maxWidth))
        : TTF_RenderUTF8_Blended(font, text.c_str(), color);
    if (!surf) return;

    SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer_, surf);
    if (tex) {
        SDL_Rect dst{ x, y, surf->w, surf->h };
        SDL_RenderCopy(renderer_, tex, nullptr, &dst);
        SDL_DestroyTexture(tex);
    }
    SDL_FreeSurface(surf);
}

void XmbRenderer::DrawRoundedRect(SDL_Rect rect, int radius, SDL_Color fill, SDL_Color border) {
    int r = std::min(radius, std::min(rect.w, rect.h) / 2);
    if (fill.a > 0) {
        SDL_SetRenderDrawColor(renderer_, fill.r, fill.g, fill.b, fill.a);
        SDL_Rect center{ rect.x + r, rect.y, rect.w - 2 * r, rect.h };
        SDL_Rect left{ rect.x, rect.y + r, r, rect.h - 2 * r };
        SDL_Rect right{ rect.x + rect.w - r, rect.y + r, r, rect.h - 2 * r };
        SDL_RenderFillRect(renderer_, &center);
        SDL_RenderFillRect(renderer_, &left);
        SDL_RenderFillRect(renderer_, &right);
    }
    if (border.a > 0) {
        SDL_SetRenderDrawColor(renderer_, border.r, border.g, border.b, border.a);
        SDL_RenderDrawRect(renderer_, &rect);
    }
}

void XmbRenderer::DrawRadialGlow(int cx, int cy, float radius, SDL_Color coreColor) {
    constexpr int kSlices = 24;
    std::vector<SDL_Vertex> verts;
    std::vector<int> indices;
    verts.reserve(kSlices + 2);

    SDL_Color edge{ coreColor.r, coreColor.g, coreColor.b, 0 };
    verts.push_back({{static_cast<float>(cx), static_cast<float>(cy)}, coreColor, {0, 0}});

    for (int i = 0; i <= kSlices; ++i) {
        float ang = (static_cast<float>(i) / kSlices) * 2.0f * 3.14159265f;
        float vx = static_cast<float>(cx) + std::cos(ang) * radius;
        float vy = static_cast<float>(cy) + std::sin(ang) * radius;
        verts.push_back({{vx, vy}, edge, {0, 0}});
    }

    for (int i = 1; i <= kSlices; ++i) {
        indices.push_back(0);
        indices.push_back(i);
        indices.push_back(i + 1);
    }

    SDL_RenderGeometry(
        renderer_,
        nullptr,
        verts.data(),
        static_cast<int>(verts.size()),
        indices.data(),
        static_cast<int>(indices.size())
    );
}

void XmbRenderer::DrawOledWaveBackground(
    float timeSec,
    int intensity,
    WaveTheme theme,
    SDL_Texture* currBackdrop,
    SDL_Texture* prevBackdrop,
    float fadeAlpha
) {
    SDL_Color topCol{3, 7, 15, 255};
    SDL_Color midCol{8, 24, 52, 255};
    SDL_Color botCol{2, 4, 9, 255};
    SDL_Color wave1{56, 138, 245, 38};
    SDL_Color wave2{112, 188, 255, 48};
    SDL_Color wave3{225, 244, 255, 34};
    SDL_Color particleCol{195, 232, 255, 165};

    if (theme == WaveTheme::Obsidian) {
        topCol = {0, 0, 0, 255};
        midCol = {6, 10, 18, 255};
        botCol = {0, 0, 0, 255};
        wave1 = {90, 130, 195, 22};
        wave2 = {145, 185, 235, 30};
        wave3 = {225, 238, 255, 24};
    } else if (theme == WaveTheme::Emerald) {
        topCol = {2, 9, 8, 255};
        midCol = {6, 36, 30, 255};
        botCol = {1, 5, 4, 255};
        wave1 = {34, 197, 148, 36};
        wave2 = {94, 234, 212, 44};
        wave3 = {204, 251, 241, 30};
        particleCol = {167, 243, 224, 165};
    } else if (theme == WaveTheme::Crimson) {
        topCol = {12, 3, 6, 255};
        midCol = {46, 10, 20, 255};
        botCol = {5, 2, 4, 255};
        wave1 = {225, 58, 92, 36};
        wave2 = {251, 113, 133, 44};
        wave3 = {255, 228, 230, 28};
        particleCol = {253, 186, 200, 165};
    }

    SDL_Vertex bgVerts[6] = {
        {{0.0f, 0.0f},             topCol, {0, 0}},
        {{(float)kScreenW, 0.0f},  topCol, {0, 0}},
        {{0.0f, 380.0f},           midCol, {0, 0}},
        {{(float)kScreenW, 380.0f},midCol, {0, 0}},
        {{0.0f, (float)kScreenH},  botCol, {0, 0}},
        {{(float)kScreenW, (float)kScreenH}, botCol, {0, 0}},
    };
    int bgIdx[12] = {0, 1, 2, 1, 3, 2, 2, 3, 4, 3, 5, 4};
    SDL_RenderGeometry(renderer_, nullptr, bgVerts, 6, bgIdx, 12);

    SDL_Rect fullRect{ -60, -290, kScreenW + 120, kScreenW + 120 };
    if (prevBackdrop && fadeAlpha < 1.0f) {
        Uint8 prevA = static_cast<Uint8>(64 * (1.0f - fadeAlpha));
        SDL_SetTextureAlphaMod(prevBackdrop, prevA);
        SDL_RenderCopy(renderer_, prevBackdrop, nullptr, &fullRect);
        SDL_SetTextureAlphaMod(prevBackdrop, 255);
    }
    if (currBackdrop) {
        Uint8 currA = static_cast<Uint8>(64 * fadeAlpha);
        SDL_SetTextureAlphaMod(currBackdrop, currA);
        SDL_RenderCopy(renderer_, currBackdrop, nullptr, &fullRect);
        SDL_SetTextureAlphaMod(currBackdrop, 255);
    }
    if (currBackdrop || prevBackdrop) {
        SDL_Color scrimTop{2, 5, 12, 165};
        SDL_Color scrimMid{3, 8, 20, 110};
        SDL_Color scrimBot{2, 4, 10, 205};
        SDL_Vertex scrimVerts[6] = {
            {{0.0f, 0.0f},             scrimTop, {0, 0}},
            {{(float)kScreenW, 0.0f},  scrimTop, {0, 0}},
            {{0.0f, 360.0f},           scrimMid, {0, 0}},
            {{(float)kScreenW, 360.0f},scrimMid, {0, 0}},
            {{0.0f, (float)kScreenH},  scrimBot, {0, 0}},
            {{(float)kScreenW, (float)kScreenH}, scrimBot, {0, 0}},
        };
        SDL_RenderGeometry(renderer_, nullptr, scrimVerts, 6, bgIdx, 12);
    }

    if (intensity <= 0) return;
    float alphaScale = static_cast<float>(intensity) / 100.0f;

    constexpr int kSegments = 48;
    struct WaveSpec {
        float baseY;
        float amp1;
        float amp2;
        float freq;
        float speed;
        float thickness;
        SDL_Color color;
    };

    WaveSpec waves[3] = {
        { 360.0f, 52.0f, 24.0f, 0.0042f, 0.65f, 128.0f, { wave1.r, wave1.g, wave1.b, static_cast<Uint8>(wave1.a * alphaScale) } },
        { 390.0f, 38.0f, 28.0f, 0.0056f, 0.98f,  86.0f, { wave2.r, wave2.g, wave2.b, static_cast<Uint8>(wave2.a * alphaScale) } },
        { 345.0f, 26.0f, 18.0f, 0.0068f, 1.28f,  34.0f, { wave3.r, wave3.g, wave3.b, static_cast<Uint8>(wave3.a * alphaScale) } }
    };

    for (const auto& w : waves) {
        std::vector<SDL_Vertex> verts;
        std::vector<int> indices;
        verts.reserve((kSegments + 1) * 3);

        for (int i = 0; i <= kSegments; ++i) {
            float x = (static_cast<float>(i) / kSegments) * kScreenW;
            float cy = w.baseY
                + std::sin(x * w.freq + timeSec * w.speed) * w.amp1
                + std::cos(x * w.freq * 1.7f - timeSec * w.speed * 0.6f) * w.amp2;

            SDL_Color edge{ w.color.r, w.color.g, w.color.b, 0 };
            SDL_Color core = w.color;

            verts.push_back({{x, cy - w.thickness}, edge, {0, 0}});
            verts.push_back({{x, cy}, core, {0, 0}});
            verts.push_back({{x, cy + w.thickness}, edge, {0, 0}});

            if (i < kSegments) {
                int base = i * 3;
                int next = (i + 1) * 3;
                indices.push_back(base + 0); indices.push_back(next + 0); indices.push_back(base + 1);
                indices.push_back(next + 0); indices.push_back(next + 1); indices.push_back(base + 1);
                indices.push_back(base + 1); indices.push_back(next + 1); indices.push_back(base + 2);
                indices.push_back(next + 1); indices.push_back(next + 2); indices.push_back(base + 2);
            }
        }

        SDL_RenderGeometry(
            renderer_,
            nullptr,
            verts.data(),
            static_cast<int>(verts.size()),
            indices.data(),
            static_cast<int>(indices.size())
        );
    }

    for (int i = 0; i < 24; ++i) {
        float seed = static_cast<float>(i * 37 + 13);
        float px = std::fmod(seed * 53.0f + timeSec * (14.0f + (i % 5) * 4.0f), static_cast<float>(kScreenW + 40)) - 20.0f;
        float py = 355.0f + std::sin(px * 0.0042f + timeSec * 0.65f) * 46.0f + std::sin(seed + timeSec * 0.9f) * 58.0f;
        float twinkle = 0.45f + 0.55f * std::sin(timeSec * 1.8f + seed);
        Uint8 glowAlpha = static_cast<Uint8>(particleCol.a * twinkle * alphaScale);
        float rad = 6.0f + static_cast<float>(i % 4) * 3.5f;
        DrawRadialGlow(static_cast<int>(px), static_cast<int>(py), rad, {particleCol.r, particleCol.g, particleCol.b, glowAlpha});
    }
}

void XmbRenderer::DrawTopStatusBar(const AppConfig& cfg, const SystemStatus& status) {
    int rx = kScreenW - 36;

    rx -= 34;
    SDL_Color batCol = status.batteryPercent > 20 ? SDL_Color{235, 242, 255, 225} : SDL_Color{245, 95, 95, 255};
    SDL_Rect batOutline{ rx, 26, 28, 14 };
    SDL_SetRenderDrawColor(renderer_, batCol.r, batCol.g, batCol.b, 205);
    SDL_RenderDrawRect(renderer_, &batOutline);
    SDL_Rect batTip{ rx + 28, 29, 3, 8 };
    SDL_RenderFillRect(renderer_, &batTip);
    int fillW = static_cast<int>(24 * (status.batteryPercent / 100.0f));
    SDL_Rect batFill{ rx + 2, 28, std::max(2, fillW), 10 };
    SDL_RenderFillRect(renderer_, &batFill);

    rx -= 32;
    for (int b = 0; b < 3; ++b) {
        int bh = 5 + b * 4;
        SDL_Rect bar{ rx + b * 6, 39 - bh, 4, bh };
        bool lit = static_cast<uint32_t>(b + 1) <= status.wifiStrength;
        SDL_SetRenderDrawColor(renderer_, 235, 245, 255, lit ? 230 : 55);
        SDL_RenderFillRect(renderer_, &bar);
    }

    std::string prefix = cfg.username.empty() ? "" : (cfg.username + "@");
    std::string stateWord = status.authRequired
        ? " • Вход"
        : (status.serverOnline ? " • Online" : " • Offline");
    std::string srvText = prefix + cfg.serverHost + stateWord;
    int srvW = MeasureTextWidth(fontSmall_, srvText);
    rx -= (srvW + 28);
    SDL_Color dotCol = status.authRequired
        ? SDL_Color{251, 191, 36, 255}
        : (status.serverOnline ? SDL_Color{52, 211, 153, 255} : SDL_Color{251, 113, 133, 255});
    DrawRadialGlow(rx + 4, 33, 9.0f, {dotCol.r, dotCol.g, dotCol.b, 140});
    SDL_SetRenderDrawColor(renderer_, dotCol.r, dotCol.g, dotCol.b, 255);
    SDL_Rect dot{ rx, 29, 8, 8 };
    SDL_RenderFillRect(renderer_, &dot);
    DrawText(fontSmall_, srvText, rx + 15, 23, {235, 242, 252, 235});
}

void XmbRenderer::DrawCategoryIcon(XmbCategory cat, int cx, int cy, bool active) {
    SDL_Color col = active ? SDL_Color{255, 255, 255, 255} : SDL_Color{210, 224, 245, 153};
    SDL_SetRenderDrawColor(renderer_, col.r, col.g, col.b, col.a);

    switch (cat) {
        case XmbCategory::Server: {
            SDL_Rect r1{ cx - 16, cy - 12, 32, 10 };
            SDL_Rect r2{ cx - 16, cy + 2,  32, 10 };
            SDL_RenderDrawRect(renderer_, &r1);
            SDL_RenderDrawRect(renderer_, &r2);
            SDL_Rect led{ cx + 8, cy - 8, 4, 3 };
            SDL_RenderFillRect(renderer_, &led);
            break;
        }
        case XmbCategory::Games: {
            SDL_Rect body{ cx - 18, cy - 9, 36, 18 };
            SDL_RenderDrawRect(renderer_, &body);
            SDL_Rect dpadV{ cx - 11, cy - 5, 3, 10 };
            SDL_Rect dpadH{ cx - 14, cy - 2, 10, 3 };
            SDL_RenderFillRect(renderer_, &dpadV);
            SDL_RenderFillRect(renderer_, &dpadH);
            SDL_Rect btnA{ cx + 9, cy - 3, 4, 4 };
            SDL_Rect btnB{ cx + 5, cy + 1, 4, 4 };
            SDL_RenderFillRect(renderer_, &btnA);
            SDL_RenderFillRect(renderer_, &btnB);
            break;
        }
        case XmbCategory::Updates: {
            SDL_Rect box{ cx - 13, cy - 13, 26, 26 };
            SDL_RenderDrawRect(renderer_, &box);
            SDL_Rect arrStem{ cx - 2, cy - 8, 4, 12 };
            SDL_Rect arrBase{ cx - 8, cy + 2, 16, 4 };
            SDL_RenderFillRect(renderer_, &arrStem);
            SDL_RenderFillRect(renderer_, &arrBase);
            break;
        }
        case XmbCategory::Emulators: {
            SDL_Rect cart{ cx - 14, cy - 14, 28, 28 };
            SDL_Rect label{ cx - 9, cy - 8, 18, 12 };
            SDL_Rect pins{ cx - 10, cy + 8, 20, 4 };
            SDL_RenderDrawRect(renderer_, &cart);
            SDL_RenderDrawRect(renderer_, &label);
            SDL_RenderFillRect(renderer_, &pins);
            break;
        }
        case XmbCategory::Queue: {
            for (int i = 0; i < 3; ++i) {
                SDL_Rect line{ cx - 14, cy - 10 + i * 9, 28, 3 };
                SDL_RenderFillRect(renderer_, &line);
            }
            break;
        }
        case XmbCategory::Settings: {
            SDL_Rect outer{ cx - 13, cy - 13, 26, 26 };
            SDL_Rect inner{ cx - 6,  cy - 6,  12, 12 };
            SDL_RenderDrawRect(renderer_, &outer);
            SDL_RenderDrawRect(renderer_, &inner);
            break;
        }
        default: break;
    }
}

void XmbRenderer::DrawHorizontalCategories(const UiState& ui) {
    const char* labels[6] = {
        "Сервер",
        "Игры",
        "Обновления/DLC",
        "Эмуляторы",
        "Очередь загрузок",
        "Настройки"
    };

    float enterClamped = std::max(0.0f, std::min(1.0f, ui.xmbEnterProgress));
    float enterEase = 1.0f - std::pow(1.0f - enterClamped, 3.0f);
    int enterOffsetX = static_cast<int>((1.0f - enterEase) * -28.0f);

    constexpr int baseX = 240;
    constexpr int baseY = 122;
    constexpr int spacing = 158;

    for (int i = 0; i < static_cast<int>(XmbCategory::Count); ++i) {
        float offset = static_cast<float>(i) - ui.animCatX;
        int cx = baseX + enterOffsetX + static_cast<int>(offset * spacing);
        if (cx < 60 || cx > kScreenW - 40) continue;
        bool active = (i == static_cast<int>(ui.activeCategory));

        if (active) {
            DrawRadialGlow(cx, baseY - 10, 52.0f, {255, 255, 255, static_cast<Uint8>(115.0f * enterEase)});
        }

        DrawCategoryIcon(static_cast<XmbCategory>(i), cx, baseY - 10, active);

        std::string label = labels[i];
        Uint8 activeAlpha = static_cast<Uint8>(255.0f * enterEase);
        Uint8 inactiveAlpha = static_cast<Uint8>(153.0f * enterEase);
        DrawTextAligned(
            fontTiny_,
            label,
            cx,
            baseY + 22,
            active ? SDL_Color{255, 255, 255, activeAlpha} : SDL_Color{210, 224, 245, inactiveAlpha},
            TextAlign::Center
        );
    }
}

void XmbRenderer::DrawVerticalList(
    const UiState& ui,
    const AppConfig& cfg,
    const std::vector<GameEntry>& items,
    const std::vector<DownloadJob>& jobs
) {
    float enterClamped = std::max(0.0f, std::min(1.0f, ui.xmbEnterProgress));
    float enterEase = 1.0f - std::pow(1.0f - enterClamped, 3.0f);
    int enterOffsetY = static_cast<int>((1.0f - enterEase) * 18.0f);

    constexpr int listX = 240;
    int anchorY = 285 + enterOffsetY;
    constexpr int rowStep = 94;

    const bool isGameList =
        ui.activeCategory == XmbCategory::Games ||
        ui.activeCategory == XmbCategory::Updates ||
        ui.activeCategory == XmbCategory::Emulators;

    if (isGameList) {
        std::string searchLine = ui.searchQuery.empty()
            ? "Поиск (Y) по названию или платформе..."
            : ("Поиск (Y): \"" + ui.searchQuery + "\"");
        DrawText(fontTiny_, searchLine, listX - 42, 184, {220, 232, 248, 175});
        SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 34);
        SDL_RenderDrawLine(renderer_, listX - 42, 206, listX + 350, 206);

        if (ui.activeCategory == XmbCategory::Emulators) {
            const char* platLabels[7] = {"Все", "PSP", "PS1", "GBA", "SNES", "N64", "NDS"};
            int fx = listX - 42;
            for (int p = 0; p < 7; ++p) {
                bool pActive = (p == ui.romPlatformFilterIdx);
                if (pActive) {
                    DrawRadialGlow(fx + 14, 219, 18.0f, {255, 255, 255, 70});
                }
                DrawText(
                    fontTiny_,
                    platLabels[p],
                    fx,
                    211,
                    pActive ? SDL_Color{255, 255, 255, 255} : SDL_Color{195, 212, 236, 130}
                );
                fx += MeasureTextWidth(fontTiny_, platLabels[p]) + 18;
            }
        }

        if (items.empty()) {
            DrawText(fontMedium_, "Список пуст. Проверьте вход в разделе Сервер.", listX - 42, anchorY, {210, 225, 245, 200});
            return;
        }

        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            float rel = static_cast<float>(i) - ui.animRowY;
            int y = anchorY + static_cast<int>(rel * rowStep);
            if (y < 224 || y > kScreenH - 70) continue;

            bool selected = (i == ui.selectedRow);
            bool batchChecked = ui.batchSelectedIds.count(items[i].id) > 0;
            int iconSize = selected ? 78 : 54;
            int iconX = listX - iconSize / 2;
            int iconY = y - iconSize / 2;

            if (selected) {
                DrawRadialGlow(listX, y, 64.0f, {255, 255, 255, 118});
            }

            SDL_Texture* tex = GetOrLoadIcon(items[i].id);
            if (tex) {
                SDL_SetTextureAlphaMod(tex, selected ? 255 : 210);
                SDL_Rect dst{ iconX, iconY, iconSize, iconSize };
                SDL_RenderCopy(renderer_, tex, nullptr, &dst);
                SDL_SetTextureAlphaMod(tex, 255);
            } else {
                DrawRoundedRect(
                    { iconX, iconY, iconSize, iconSize },
                    10,
                    { 25, 40, 68, 200 },
                    { 255, 255, 255, static_cast<Uint8>(selected ? 160 : 40) }
                );
                DrawText(fontTiny_, items[i].format, iconX + 12, iconY + iconSize / 2 - 8, {220, 235, 255, 220});
            }

            if (selected) {
                SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 165);
                SDL_Rect softEdge{ iconX - 1, iconY - 1, iconSize + 2, iconSize + 2 };
                SDL_RenderDrawRect(renderer_, &softEdge);
            }

            if (batchChecked) {
                DrawRoundedRect({ iconX - 6, iconY - 6, 20, 20 }, 10, { 255, 255, 255, 240 }, { 255, 255, 255, 255 });
                DrawText(fontTiny_, "✓", iconX - 1, iconY - 5, { 10, 18, 32, 255 });
            }

            int textX = listX + 56;
            SDL_Color titleCol = selected ? SDL_Color{255, 255, 255, 255} : SDL_Color{215, 226, 242, 185};
            DrawText(selected ? fontMedium_ : fontSmall_, items[i].title, textX, y - 16, titleCol);

            std::string sub = FormatBytes(items[i].sizeBytes) + " · " +
                (items[i].kind == ContentKind::Rom ? items[i].platformLabel : items[i].version) + " · " + items[i].format;
            if (items[i].updateAvailable) {
                sub += " · Обновление!";
            } else if (items[i].installedOnConsole) {
                sub += " · Установлено";
            }
            SDL_Color subCol = items[i].updateAvailable
                ? SDL_Color{125, 211, 252, 240}
                : (items[i].installedOnConsole ? SDL_Color{110, 231, 183, 230} : SDL_Color{210, 222, 240, selected ? 185 : 130});
            DrawText(fontTiny_, sub, textX, y + 11, subCol);
        }
        return;
    }

    if (ui.activeCategory == XmbCategory::Queue) {
        if (jobs.empty()) {
            DrawText(fontMedium_, "Очередь загрузок пуста.", listX - 42, anchorY, {210, 225, 245, 200});
            return;
        }
        for (int i = 0; i < static_cast<int>(jobs.size()); ++i) {
            float rel = static_cast<float>(i) - ui.animRowY;
            int y = anchorY + static_cast<int>(rel * 82);
            if (y < 200 || y > kScreenH - 70) continue;

            bool selected = (i == ui.selectedRow);
            if (selected) {
                DrawRadialGlow(listX + 40, y, 52.0f, {255, 255, 255, 65});
            }
            const auto& j = jobs[i];
            int pct = static_cast<int>(j.Progress() * 100.0f);
            int shiftX = selected ? listX - 28 : listX - 38;
            DrawText(selected ? fontMedium_ : fontSmall_, j.game.title, shiftX, y - 18, selected ? SDL_Color{255, 255, 255, 255} : SDL_Color{215, 226, 242, 180});
            std::string meta = std::string(JobStateLabel(j.state)) + " · " + std::to_string(pct) + "%";
            if (j.state == JobState::Downloading && j.speedMBps > 0.05) {
                meta += " · " + FormatSpeed(j.speedMBps);
            }
            DrawText(fontTiny_, meta, shiftX, y + 10, {205, 224, 248, selected ? 220 : 145});
        }
        return;
    }

    const char* serverRows[6] = {
        "Профиль сервера (LAN / VPN)",
        "Войти в сервер (Логин и пароль)",
        "Вход по PIN-коду (Smart TV)",
        "Найти сервер в сети (UDP)",
        "Адрес и порт сервера",
        "Пересканировать папки (Admin)"
    };
    const char* settingsRows[8] = {
        "Тема XMB-волны",
        "Звуки навигации XMB",
        "Сортировка списка",
        "Режим установки Switch (.nsp)",
        "Интенсивность XMB-волны",
        "Очистить завершённые загрузки",
        "Сбросить кэш обложек",
        "Повторить вступление (Coldboot)"
    };

    int rowCount = (ui.activeCategory == XmbCategory::Server) ? 6 : 8;
    for (int i = 0; i < rowCount; ++i) {
        float rel = static_cast<float>(i) - ui.animRowY;
        int y = anchorY + static_cast<int>(rel * 64);
        if (y < 195 || y > kScreenH - 70) continue;

        bool selected = (i == ui.selectedRow);
        int shiftX = selected ? listX - 28 : listX - 38;
        if (selected) {
            DrawRadialGlow(shiftX + 14, y + 6, 36.0f, {255, 255, 255, 75});
        }
        const char* label = (ui.activeCategory == XmbCategory::Server) ? serverRows[i] : settingsRows[i];
        DrawText(selected ? fontMedium_ : fontSmall_, label, shiftX, y - 8, selected ? SDL_Color{255, 255, 255, 255} : SDL_Color{210, 224, 242, 175});

        std::string val;
        if (ui.activeCategory == XmbCategory::Server) {
            if (i == 0) {
                val = cfg.profiles.empty() ? "Дом LAN" : cfg.profiles[cfg.activeProfileIdx % cfg.profiles.size()].label;
            } else if (i == 1) {
                val = cfg.username.empty() ? "Нажмите A для входа" : (cfg.username + " (" + cfg.userRole + ")");
            } else if (i == 2) {
                val = ui.activePairCode.empty() ? "Получить 6-значный PIN" : ("PIN: " + ui.activePairCode);
            } else if (i == 3) {
                val = "Автопоиск (порт 8421)";
            } else if (i == 4) {
                val = cfg.serverHost + ":" + std::to_string(cfg.serverPort);
            } else {
                val = "Нажмите A";
            }
        } else {
            if (i == 0) val = WaveThemeLabel(cfg.waveTheme);
            if (i == 1) val = cfg.soundEnabled ? "Включены" : "Выключены";
            if (i == 2) val = SortModeLabel(cfg.sortMode);
            if (i == 3) val = cfg.directNcmInstall ? "NCM Stream" : "SD Staging / Split";
            if (i == 4) val = std::to_string(cfg.waveIntensity) + "%";
            if (i == 5) val = "Нажмите A";
            if (i == 6) val = "Нажмите A";
            if (i == 7) val = "Нажмите A";
        }
        DrawText(fontTiny_, val, shiftX, y + 16, {205, 225, 248, selected ? 230 : 140});
    }
}

void XmbRenderer::DrawPreviewPanel(
    const UiState& ui,
    const AppConfig& cfg,
    const SystemStatus& status,
    const std::vector<GameEntry>& items,
    const std::vector<DownloadJob>& jobs,
    const std::vector<TorrentEntry>& torrents
) {
    constexpr int px = 700;
    constexpr int py = 212;
    constexpr int pw = 520;

    const bool isGameList =
        ui.activeCategory == XmbCategory::Games ||
        ui.activeCategory == XmbCategory::Updates ||
        ui.activeCategory == XmbCategory::Emulators;

    if (isGameList && ui.selectedRow >= 0 && ui.selectedRow < static_cast<int>(items.size())) {
        const GameEntry& g = items[ui.selectedRow];

        SDL_Rect coverRect{ px, py, 142, 142 };
        SDL_Texture* tex = GetOrLoadIcon(g.id);
        if (tex) {
            SDL_RenderCopy(renderer_, tex, nullptr, &coverRect);
            SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 60);
            SDL_RenderDrawRect(renderer_, &coverRect);
        } else {
            DrawRoundedRect(coverRect, 14, {22, 38, 68, 190}, {255, 255, 255, 80});
        }

        DrawText(fontTitle_, g.title, px + 164, py - 2, {255, 255, 255, 255}, pw - 168);
        std::string platLine = g.platformLabel + " · " + g.format + " · " + FormatBytes(g.sizeBytes) + " · " + g.version;
        if (g.installedOnConsole) platLine += " · Установлено";
        DrawText(fontSmall_, platLine, px + 164, py + 76, g.installedOnConsole ? SDL_Color{110, 231, 183, 240} : SDL_Color{220, 232, 248, 200});
        DrawText(
            fontTiny_,
            (g.kind == ContentKind::Rom ? ("Папка: " + g.targetSdDir) : ("TitleID: " + g.titleId)),
            px + 164,
            py + 104,
            {210, 224, 244, 205}
        );
        DrawText(fontTiny_, "Версия: " + g.version + " · Размер: " + FormatBytes(g.sizeBytes), px + 164, py + 126, {210, 224, 244, 205});

        std::string btnLabel = ui.batchSelectedIds.empty()
            ? (g.kind == ContentKind::Rom ? "Скачать ROM (A)" : "Установить (A)")
            : ("Установить выбранные (" + std::to_string(ui.batchSelectedIds.size()) + ")");
        DrawRadialGlow(px + 132, py + 206, 95.0f, {255, 255, 255, 42});
        DrawRoundedRect({ px, py + 182, 264, 48 }, 24, { 255, 255, 255, 38 }, { 255, 255, 255, 175 });
        DrawText(fontMedium_, btnLabel, px + 38, py + 193, {255, 255, 255, 255});

        std::string freeStr = status.sdFreeBytes > 0
            ? ("Свободно: " + FormatBytes(status.sdFreeBytes))
            : "Свободно: -- GB";
        DrawText(fontSmall_, freeStr, px + 292, py + 196, {225, 236, 250, 220});

        const DownloadJob* activeJob = nullptr;
        for (const auto& j : jobs) {
            if (j.game.id == g.id && (j.state == JobState::Downloading || j.state == JobState::Installing || j.state == JobState::Completed)) {
                activeJob = &j;
                break;
            }
        }
        if (!activeJob) {
            for (const auto& j : jobs) {
                if (j.state == JobState::Downloading || j.state == JobState::Installing) {
                    activeJob = &j;
                    break;
                }
            }
        }

        if (activeJob) {
            float prog = activeJob->Progress();
            int pct = static_cast<int>(prog * 100.0f);
            DrawText(fontTiny_, "Передача: " + activeJob->game.title, px, py + 260, {235, 244, 255, 235});

            SDL_Rect barBg{ px, py + 284, pw - 40, 8 };
            DrawRoundedRect(barBg, 4, {255, 255, 255, 38}, {0, 0, 0, 0});
            int fillW = static_cast<int>((pw - 40) * prog);
            if (fillW > 0) {
                DrawRoundedRect({ px, py + 284, fillW, 8 }, 4, {235, 246, 255, 245}, {0, 0, 0, 0});
            }

            std::string stats = std::to_string(pct) + "%  •  " +
                FormatBytes(activeJob->downloadedBytes) + " / " + FormatBytes(activeJob->totalBytes);
            if (activeJob->speedMBps > 0.05) {
                stats += "  (" + FormatSpeed(activeJob->speedMBps) + ")";
                uint64_t rem = activeJob->totalBytes > activeJob->downloadedBytes
                    ? (activeJob->totalBytes - activeJob->downloadedBytes)
                    : 0;
                std::string eta = FormatEta(rem, activeJob->speedMBps);
                if (!eta.empty()) {
                    stats += "  •  " + eta;
                }
            }
            DrawText(fontTiny_, stats, px, py + 302, {210, 228, 250, 215});
        }
        return;
    }

    if (ui.activeCategory == XmbCategory::Server) {
        if (!ui.activePairCode.empty()) {
            DrawText(fontTitle_, "PIN-код входа: " + ui.activePairCode, px, py + 12, {255, 255, 255, 255});
            DrawText(
                fontSmall_,
                "Откройте с телефона или ПК:\n" + cfg.BaseUrl() + "/pair\nи введите этот 6-значный код.",
                px,
                py + 64,
                {215, 232, 250, 225},
                pw - 24
            );
            return;
        }

        DrawText(fontTitle_, status.serverName + " (" + cfg.serverHost + ")", px, py + 10, {255, 255, 255, 255});
        std::string userInfo = cfg.username.empty()
            ? "Гостевое подключение (без входа)"
            : ("Аккаунт: " + cfg.username + " • Роль: " + cfg.userRole);
        if (status.serverFreeBytes > 0) {
            userInfo += "   •   NAS свободно: " + FormatBytes(status.serverFreeBytes);
        }
        DrawText(fontSmall_, userInfo, px, py + 54, {160, 225, 255, 230});

        DrawText(fontSmall_, "Активные торренты на сервере:", px, py + 104, {245, 250, 255, 235});
        if (torrents.empty()) {
            DrawText(fontTiny_, "Нет активных загрузок qBittorrent / Transmission.", px, py + 134, {185, 205, 230, 185});
        } else {
            int maxShow = std::min(4, static_cast<int>(torrents.size()));
            for (int i = 0; i < maxShow; ++i) {
                const auto& t = torrents[i];
                int ty = py + 134 + i * 48;
                int pct = static_cast<int>(t.progress * 100.0f);
                DrawText(fontTiny_, t.name, px, ty, {240, 246, 255, 235}, pw - 110);
                std::string sp = std::to_string(pct) + "% · " + FormatSpeed(static_cast<double>(t.speedBytes) / (1024.0 * 1024.0));
                DrawText(fontTiny_, sp, px, ty + 18, {140, 210, 255, 215});
            }
        }
        return;
    }

    DrawText(fontTitle_, "SwitchXMB", px, py + 12, {255, 255, 255, 255});
    DrawText(
        fontSmall_,
        "Крестовина и L/R для навигации по категориям. Нажмите A для запуска загрузки или (-) для пакетного выбора.",
        px,
        py + 62,
        {215, 228, 245, 205},
        pw - 32
    );
    std::string freeStr = status.sdFreeBytes > 0 ? FormatBytes(status.sdFreeBytes) : "-- GB";
    DrawText(fontSmall_, "В очереди: " + std::to_string(jobs.size()) + "   •   Свободно: " + freeStr, px, py + 148, {220, 236, 252, 225});
}

void XmbRenderer::DrawFooterHints(XmbCategory cat, size_t batchCount) {
    std::string hint = "(A) Установить     (Y) Поиск     (X) Очередь     (L)/(R) Категория";
    if (cat == XmbCategory::Emulators) {
        hint = "(A) Скачать ROM     (ZL)/(ZR) Фильтр     (Y) Поиск     (X) Очередь     (L)/(R) Категория";
    } else if (cat == XmbCategory::Queue) {
        hint = "(A) Пауза/Продолжить     (B) Отменить     (X) К играм     (L)/(R) Категория";
    }
    if (batchCount > 0 && (cat == XmbCategory::Games || cat == XmbCategory::Updates || cat == XmbCategory::Emulators)) {
        hint = "Выбрано: " + std::to_string(batchCount) + "     (A) Установить все     (-) Снять     (L)/(R) Категория";
    }
    DrawTextAligned(fontSmall_, hint, kScreenW - 36, kScreenH - 42, {225, 236, 250, 215}, TextAlign::Right);
}

void XmbRenderer::DrawSplashScreen(const UiState& ui) {
    float clampedAlpha = std::max(0.0f, std::min(1.0f, ui.splashAlpha));
    Uint8 masterAlpha = static_cast<Uint8>(255.0f * clampedAlpha);

    // Pure black backdrop (stays solid on fade-in, dissolves together on fade-out)
    Uint8 blackAlpha = ui.splashExiting ? masterAlpha : 255;
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, blackAlpha);
    SDL_Rect screenRect{ 0, 0, kScreenW, kScreenH };
    SDL_RenderFillRect(renderer_, &screenRect);

    if (splashTex_ && splashTexW_ > 0 && splashTexH_ > 0) {
        float zoom = 1.0f + 0.04f * std::min(1.0f, ui.splashTime / 4.5f);
        float baseScale = std::max(
            static_cast<float>(kScreenW) / static_cast<float>(splashTexW_),
            static_cast<float>(kScreenH) / static_cast<float>(splashTexH_)
        );
        int drawW = static_cast<int>(splashTexW_ * baseScale * zoom);
        int drawH = static_cast<int>(splashTexH_ * baseScale * zoom);
        SDL_Rect dst{
            (kScreenW - drawW) / 2,
            (kScreenH - drawH) / 2,
            drawW,
            drawH
        };
        SDL_SetTextureAlphaMod(splashTex_, masterAlpha);
        SDL_RenderCopy(renderer_, splashTex_, nullptr, &dst);
        SDL_SetTextureAlphaMod(splashTex_, 255);
    } else {
        // Subtle dark fallback if splash.jpg is missing
        DrawRadialGlow(kScreenW / 2, kScreenH / 2, 340.0f, {34, 211, 238, static_cast<Uint8>(45.0f * clampedAlpha)});
    }

    // Bottom dark gradient scrim for crisp minimalist overlay (keeps center clear)
    SDL_Color scrimTop{0, 0, 0, 0};
    SDL_Color scrimBot{0, 0, 0, static_cast<Uint8>(195.0f * clampedAlpha)};
    SDL_Vertex scrimVerts[4] = {
        {{0.0f, 510.0f},               scrimTop, {0, 0}},
        {{(float)kScreenW, 510.0f},    scrimTop, {0, 0}},
        {{0.0f, (float)kScreenH},      scrimBot, {0, 0}},
        {{(float)kScreenW, (float)kScreenH}, scrimBot, {0, 0}},
    };
    int scrimIdx[6] = {0, 1, 2, 1, 3, 2};
    SDL_RenderGeometry(renderer_, nullptr, scrimVerts, 4, scrimIdx, 6);

    // Thin glowing cyan progress line near bottom center
    constexpr int barW = 340;
    constexpr int barX = (kScreenW - barW) / 2;
    constexpr int barY = 638;
    float prog = std::max(0.06f, std::min(1.0f, ui.splashProgress));
    int fillW = static_cast<int>(barW * prog);

    SDL_SetRenderDrawColor(renderer_, 255, 255, 255, static_cast<Uint8>(38.0f * clampedAlpha));
    SDL_Rect track{ barX, barY, barW, 2 };
    SDL_RenderFillRect(renderer_, &track);

    if (fillW > 0) {
        DrawRadialGlow(barX + fillW, barY + 1, 22.0f, {34, 211, 238, static_cast<Uint8>(135.0f * clampedAlpha)});
        SDL_SetRenderDrawColor(renderer_, 34, 211, 238, static_cast<Uint8>(110.0f * clampedAlpha));
        SDL_Rect glowBar{ barX, barY - 1, fillW, 4 };
        SDL_RenderFillRect(renderer_, &glowBar);

        SDL_SetRenderDrawColor(renderer_, 103, 232, 249, static_cast<Uint8>(245.0f * clampedAlpha));
        SDL_Rect coreBar{ barX, barY, fillW, 2 };
        SDL_RenderFillRect(renderer_, &coreBar);
    }

    DrawTextAligned(
        fontSmall_,
        ui.splashStatus,
        kScreenW / 2,
        barY + 14,
        {230, 246, 255, static_cast<Uint8>(220.0f * clampedAlpha)},
        TextAlign::Center
    );

    DrawTextAligned(
        fontTiny_,
        "Нажмите (A), чтобы пропустить",
        kScreenW - 36,
        kScreenH - 36,
        {215, 230, 248, static_cast<Uint8>(145.0f * clampedAlpha)},
        TextAlign::Right
    );
}

void XmbRenderer::Render(
    const UiState& ui,
    const AppConfig& cfg,
    const SystemStatus& status,
    const std::vector<GameEntry>& categoryItems,
    const std::vector<DownloadJob>& jobs,
    const std::vector<TorrentEntry>& torrents
) {
    SDL_SetRenderDrawColor(renderer_, 2, 5, 10, 255);
    SDL_RenderClear(renderer_);

    if (!ui.splashActive || ui.splashExiting) {
        std::string targetId;
        if ((ui.activeCategory == XmbCategory::Games ||
             ui.activeCategory == XmbCategory::Updates ||
             ui.activeCategory == XmbCategory::Emulators) &&
            ui.selectedRow >= 0 && ui.selectedRow < static_cast<int>(categoryItems.size())) {
            targetId = categoryItems[ui.selectedRow].id;
        }

        if (!targetId.empty() && targetId != currBackdropId_) {
            prevBackdropId_ = currBackdropId_;
            currBackdropId_ = targetId;
            backdropFade_ = 0.0f;
        }
        backdropFade_ = std::min(1.0f, backdropFade_ + 0.06f);

        SDL_Texture* currTex = currBackdropId_.empty() ? nullptr : GetOrLoadIcon(currBackdropId_);
        SDL_Texture* prevTex = prevBackdropId_.empty() ? nullptr : GetOrLoadIcon(prevBackdropId_);

        DrawOledWaveBackground(ui.waveTime, cfg.waveIntensity, cfg.waveTheme, currTex, prevTex, backdropFade_);
        DrawTopStatusBar(cfg, status);
        DrawHorizontalCategories(ui);
        DrawVerticalList(ui, cfg, categoryItems, jobs);
        DrawPreviewPanel(ui, cfg, status, categoryItems, jobs, torrents);
        DrawFooterHints(ui.activeCategory, ui.batchSelectedIds.size());

        if (ui.toastTimer > 0.0f && !ui.toastMessage.empty()) {
            DrawRoundedRect({ 360, kScreenH - 92, 560, 40 }, 20, { 15, 22, 36, 225 }, { 255, 255, 255, 90 });
            DrawText(fontSmall_, ui.toastMessage, 388, kScreenH - 82, {255, 255, 255, 255});
        }
    }

    if (ui.splashActive) {
        DrawSplashScreen(ui);
    }

    SDL_RenderPresent(renderer_);
}

} // namespace xmb
