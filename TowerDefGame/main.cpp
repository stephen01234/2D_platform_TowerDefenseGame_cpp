#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3_ttf/SDL_ttf.h>
#include <vector>
#include <algorithm>
#include <random>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <cstdarg>
#include <string>

using namespace std;

// 全域唯一 ID 產生器
int generateId() {
    static int nextId = 1;
    return nextId++;
}

// 把貼圖等比例縮放，置中畫進 area 這個框裡（不會變形）
void drawTextureFit(SDL_Renderer* renderer, SDL_Texture* tex, const SDL_FRect& area) {
    float tw, th;
    SDL_GetTextureSize(tex, &tw, &th);
    float scale = std::min(area.w / tw, area.h / th);
    SDL_FRect dst = { area.x + (area.w - tw * scale) * 0.5f,
                      area.y + (area.h - th * scale) * 0.5f,
                      tw * scale, th * scale };
    SDL_RenderTexture(renderer, tex, nullptr, &dst);
}

// 在「exe 旁邊 → 工作資料夾 → main.cpp 旁邊」依序找檔案，回傳第一個找得到的路徑（Mac 與 Windows 皆通用）
string findAssetPath(const char* folder, const char* fileName) {
    string tail = string(folder) + "/" + fileName;
    const char* base = SDL_GetBasePath();
    string source = __FILE__;
    size_t slash = source.find_last_of("/\\");
    vector<string> candidates;
    candidates.push_back((base ? base : "") + tail);
    candidates.push_back(tail);
    if (slash != string::npos)
        candidates.push_back(source.substr(0, slash + 1) + tail);
    for (const string& path : candidates) {
        if (SDL_GetPathInfo(path.c_str(), nullptr)) return path;
    }
    return "";
}

// =====================================================================
// TextRenderer：顯示文字（中文、英文、數字都可以）
//   載入失敗時自動退回 SDL 內建 8x8 英數文字
// =====================================================================
class TextRenderer {
private:
    SDL_Renderer* renderer = nullptr;
    TTF_Font* font = nullptr;
    TTF_TextEngine* engine = nullptr;
    float fontSize = 0.0f;

    void drawString(float x, float y, SDL_Color c, const char* str) const {
        if (font && engine) {
            TTF_Text* t = TTF_CreateText(engine, font, str, 0);
            if (!t) return;
            TTF_SetTextColor(t, c.r, c.g, c.b, c.a);
            TTF_DrawRendererText(t, x, y);
            TTF_DestroyText(t);
        } else {
            float s = fontSize / 10.0f;
            SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
            SDL_SetRenderScale(renderer, s, s);
            SDL_RenderDebugText(renderer, x / s, y / s, str);
            SDL_SetRenderScale(renderer, 1.0f, 1.0f);
        }
    }

    float widthOf(const char* str) const {
        if (!font) return SDL_utf8strlen(str) * 8.0f * fontSize / 10.0f;
        int w = 0, h = 0;
        TTF_GetStringSize(font, str, 0, &w, &h);
        return static_cast<float>(w);
    }

public:
    void load(SDL_Renderer* r, const char* fileName, float size) {
        renderer = r;
        fontSize = size;
        string path = findAssetPath("fonts", fileName);
        font = TTF_OpenFont(path.c_str(), size);
        engine = TTF_CreateRendererTextEngine(renderer);
        if (!font) SDL_Log("Cannot load font %s: %s", fileName, SDL_GetError());
    }

    void close() {
        if (engine) TTF_DestroyRendererTextEngine(engine);
        if (font)   TTF_CloseFont(font);
        engine = nullptr;
        font   = nullptr;
    }

    void print(float x, float y, SDL_Color color, const char* format, ...) const {
        char buf[256];
        va_list args;
        va_start(args, format);
        SDL_vsnprintf(buf, sizeof(buf), format, args);
        va_end(args);
        drawString(x, y, color, buf);
    }

    void printRight(float right, float y, SDL_Color color, const char* format, ...) const {
        char buf[256];
        va_list args;
        va_start(args, format);
        SDL_vsnprintf(buf, sizeof(buf), format, args);
        va_end(args);
        drawString(right - widthOf(buf), y, color, buf);
    }
};

// =====================================================================
// Wallet：金錢系統（封裝於 0 ~ maxMoney 之間）
// =====================================================================
class Wallet {
private:
    float money;
    int maxMoney;
    float perSecond;

public:
    Wallet(int start, int maxM, float perSec)
        : money((float)start), maxMoney(maxM), perSecond(perSec) {}

    void update(float dt) { money = min(money + perSecond * dt, (float)maxMoney); }

    int  getMoney() const { return (int)money; }
    int  getMax()   const { return maxMoney; }
    bool canAfford(int cost) const { return getMoney() >= cost; }

    bool spend(int cost) {
        if (!canAfford(cost)) return false;
        money -= cost;
        return true;
    }

    void render(SDL_Renderer* renderer, const TextRenderer& text, const SDL_FRect& area) const {
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderFillRect(renderer, &area);
        SDL_SetRenderDrawColor(renderer, 90, 200, 200, 255);
        SDL_RenderRect(renderer, &area);
        text.print(area.x + 14.0f, area.y + 22.0f, {255, 255, 255, 255}, "$ %d/%d", getMoney(), maxMoney);
    }
};

// =====================================================================
// 按鈕階層（多型）：Button -> SummonButton / UpgradeButton
// =====================================================================
struct AppState;

class Button {
private:
    SDL_Scancode hotkey;

protected:
    int slot;
    SDL_FRect rect;

public:
    Button(int slotIndex, SDL_FRect area, SDL_Scancode key)
        : hotkey(key), slot(slotIndex), rect(area) {}
    virtual ~Button() = default;

    bool inside(float mx, float my) const {
        return mx >= rect.x && mx < rect.x + rect.w
            && my >= rect.y && my < rect.y + rect.h;
    }

    bool isHovered() const {
        float mx, my;
        SDL_GetMouseState(&mx, &my);
        return inside(mx, my);
    }

    bool isPressed(const SDL_Event* event) const {
        if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN)
            return event->button.button == SDL_BUTTON_LEFT
                && inside(event->button.x, event->button.y);
        if (event->type == SDL_EVENT_KEY_DOWN)
            return event->key.scancode == hotkey
                && !event->key.repeat;
        return false;
    }

    virtual void onPress(AppState* state) = 0;
    virtual void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const = 0;
};

class SummonButton : public Button {
private:
    Uint64 CDtime;
    Uint64 last = 0;
    bool used = false;

public:
    SummonButton(int slotIndex, SDL_FRect area, SDL_Scancode key, Uint64 cd)
        : Button(slotIndex, area, key), CDtime(cd) {}

    float cooldownProgress(Uint64 now) const {
        if (!used || CDtime == 0) return 1.0f;
        Uint64 passed = now - last;
        if (passed >= CDtime) return 1.0f;
        return static_cast<float>(passed) / static_cast<float>(CDtime);
    }
    bool isReady(Uint64 now) const { return cooldownProgress(now) >= 1.0f; }
    void startCooldown(Uint64 now) { last = now; used = true; }

    void onPress(AppState* state) override;
    void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const override;
};

class UpgradeButton : public Button {
private:
    int level = 1;

public:
    using Button::Button;
    int getLevel() const { return level; }
    void onPress(AppState* state) override;
    void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const override;
};

class InfoPanel {
private:
    SDL_FRect rect;

public:
    InfoPanel(SDL_FRect area) : rect(area) {}
    void render(SDL_Renderer* renderer, const AppState* state, int slot) const;
};

// =====================================================================
// 單位、投射物、塔
// =====================================================================
enum Height {
    sky, gnd, both
};

inline bool canHitHeight(Height targetHeight, bool canHitGnd, bool canHitSky) {
    return (targetHeight == both && (canHitGnd || canHitSky)) ||
           (targetHeight == gnd  && canHitGnd) ||
           (targetHeight == sky  && canHitSky);
}

enum class UnitState {
    Moving,   // 前進索敵中
    Windup,   // 停步蓄力前搖中
    Cooldown  // 出手完畢冷卻中
};

struct STATS {
    int maxHp;
    int atk;
    bool canHitGnd = true;
    bool canHitSky = false;
    bool isAoE = false;        // false = 單點傷害, true = 範圍傷害
    float triggerRange;        // 距離敵人多少像素時停下腳步
    Uint64 windupMs;           // 前搖時間 (ms)
    Uint64 cooldownMs;         // 冷卻時間 (ms)
    float speed;               // 移動速度（統一填正數，方向由 isGood 決定）
    Height height = gnd;
};

struct Projectile {
    uint64_t id;
    SDL_FRect rect;
    bool isGood;
    int atk;
    float vx = 0.0f;
    float vy = 0.0f;
    float angle = 0.0f;        // 飛行方向角度（弧度），之後換貼圖可直接用來旋轉
    Uint64 spawnTime = 0;      // 生成時間 (ms)，預留給飛行特效／動畫使用
    float traveled = 0.0f;
    float splashRadius;
    float maxDistance;
    bool isAoE;
    bool canHitGnd;
    bool canHitSky;
    bool expired = false;
};

class Unit {
public:
    uint64_t id;
    SDL_FRect rect;
    STATS basic_stats;
    int currentHp;
    bool isGood;

    UnitState state = UnitState::Moving;
    Uint64 stateStartTime = 0;
    Uint64 attackEffectUntil = 0;
    Uint64 hurtFlashUntil = 0;

    SDL_Texture* sprite = nullptr;
    SDL_Color color = {255, 60, 60, 255};

    Unit(STATS st, bool isG) : id(generateId()), basic_stats(st), currentHp(st.maxHp), isGood(isG) {}
    virtual ~Unit() = default;
    float frontX()  const { return isGood ? (rect.x + rect.w) : rect.x; }
    bool isDead()   const { return currentHp <= 0; }
    float centerX() const { return rect.x + rect.w * 0.5f; }
    float centerY() const { return rect.y + rect.h * 0.5f; }
    virtual void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) = 0;
    virtual void renderAttackEffect(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const {}
    virtual bool removeWhenDead() const { return true; }
    virtual bool isCapturable() const { return false; }
    virtual void captureBy(bool newIsGood) {}
    void takeDamage(int dmg, Uint64 now) {
        currentHp = max(0, currentHp - dmg);
        hurtFlashUntil = now + 90;
    }
    bool canTargetHeight(Height targetHeight) const {
        return canHitHeight(targetHeight, basic_stats.canHitGnd, basic_stats.canHitSky);
    }
};

int applyDamageZone(float zoneLeft, float zoneRight, float refX, int atk, bool isAoE, bool canHitGnd, bool canHitSky, vector<Unit*>& targets, Uint64 now);
SDL_FRect worldToScreen(const SDL_FRect& worldRect, const SDL_FRect& camera);

class Melee : public Unit {
public:
    float hitOffset;
    float hitLength;
    Melee(STATS st, bool isG, float offset = 0.0f, float length = 35.0f)
        : Unit(st, isG), hitOffset(offset), hitLength(length) {}

    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override {
        const STATS& st = basic_stats;
        attackEffectUntil = now + 120;
        float zoneLeft  = isGood ? (frontX() + hitOffset) : (frontX() - hitOffset - hitLength);
        float zoneRight = zoneLeft + hitLength;
        applyDamageZone(zoneLeft, zoneRight, frontX(), st.atk, st.isAoE, st.canHitGnd, st.canHitSky, targets, now);
    }

    void renderAttackEffect(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const override {
        if (now >= attackEffectUntil) return;
        float zoneLeft = isGood ? (frontX() + hitOffset)
                                : (frontX() - hitOffset - hitLength);
        SDL_FRect slashWorld = { zoneLeft, rect.y + 10.0f, hitLength, rect.h - 20.0f };
        SDL_FRect slashScreen = worldToScreen(slashWorld, camera);
        SDL_SetRenderDrawColor(renderer, 255, 230, 80, 200);
        SDL_RenderFillRect(renderer, &slashScreen);
    }
};

class Archer : public Unit {
public:
    float projSpeed;
    float splashRadius;
    Archer(STATS st, bool isG, float projSpd = 400.0f, float splash = 0.0f)
        : Unit(st, isG), projSpeed(projSpd), splashRadius(splash) {}

    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override {
        attackEffectUntil = now + 120;

        float startX = isGood ? frontX() : (frontX() - 14.0f);
        float startY = rect.y + rect.h * 0.4f;
        float originX = startX + 7.0f;
        float originY = startY + 4.0f;

        // 挑一個最近、且高度打得到的目標（同時支援空對空、空對地、地對空）
        const Unit* chosen = nullptr;
        float bestDist = 0.0f;
        for (const auto& t : targets) {
            if (t->isDead() || !canTargetHeight(t->basic_stats.height)) continue;
            bool inFront = isGood ? (t->centerX() >= originX)
                                  : (t->centerX() <= originX);
            if (!inFront) continue;
            float distX = isGood ? (t->centerX() - originX) : (originX - t->centerX());
            if (!chosen || distX < bestDist) {
                chosen = t;
                bestDist = distX;
            }
        }

        float vx = isGood ? projSpeed : -projSpeed;
        float vy = 0.0f;
        float maxDist = basic_stats.triggerRange + 120.0f;
        if (chosen) {
            float dx = chosen->centerX() - originX;
            float dy = chosen->centerY() - originY;
            float len = std::sqrt(dx * dx + dy * dy);
            if (len > 0.001f) {
                vx = (dx / len) * projSpeed;
                vy = (dy / len) * projSpeed;
                maxDist = std::max(maxDist, len + 120.0f);
            }
        }

        Projectile* p = new Projectile();
        p->id = generateId();
        p->isGood = isGood;
        p->rect = {startX, startY, 14.0f, 8.0f};
        p->atk = basic_stats.atk;
        p->vx = vx;
        p->vy = vy;
        p->angle = std::atan2(vy, vx);
        p->spawnTime = now;
        p->maxDistance = maxDist;
        p->splashRadius = splashRadius;
        p->isAoE = basic_stats.isAoE;
        p->canHitGnd = basic_stats.canHitGnd;
        p->canHitSky = basic_stats.canHitSky;
        projectiles.push_back(p);
    }
};

class Tower : public Unit {
public:
    bool capturable;
    SDL_Color allyColor;
    SDL_Color enemyColor;

    Tower(STATS st, bool isG, bool canCapture, SDL_Color aColor, SDL_Color eColor)
        : Unit(st, isG), capturable(canCapture), allyColor(aColor), enemyColor(eColor) {
        color = isGood ? allyColor : enemyColor;
    }

    // 塔目前只能受傷害，不主動攻擊
    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override {}

    // 死亡後不刪除，保留在場上
    bool removeWhenDead() const override { return false; }

    // 是否可被佔領
    bool isCapturable() const override { return capturable; }

    // 被另一陣營佔領：切換陣營、回滿血、更新顏色
    void captureBy(bool newIsGood) override {
        isGood = newIsGood;
        currentHp = basic_stats.maxHp;
        color = isGood ? allyColor : enemyColor;
        state = UnitState::Moving;
        hurtFlashUntil = 0;
    }
};

struct TargetCandidate {
    Unit* unit;
    float dist;
};

size_t getRandomIndex(size_t count) {
    static mt19937 rng(random_device{}());
    uniform_int_distribution<size_t> dist(0, count - 1);
    return dist(rng);
}

int applyDamageZone(float zoneLeft, float zoneRight, float refX, int atk, bool isAoE, bool canHitGnd, bool canHitSky, vector<Unit*>& targets, Uint64 now) {
    vector<TargetCandidate> candidates;

    for (auto& t : targets) {
        if (t->isDead()) continue;
        if (!canHitHeight(t->basic_stats.height, canHitGnd, canHitSky)) continue;

        float tLeft = t->rect.x;
        float tRight = t->rect.x + t->rect.w;
        if (zoneLeft <= tRight && zoneRight >= tLeft) {
            float dist = std::abs(t->frontX() - refX);
            candidates.push_back({t, dist});
        }
    }

    if (candidates.empty()) return 0;

    if (isAoE) {
        for (auto& c : candidates) {
            c.unit->takeDamage(atk, now);
        }
        return static_cast<int>(candidates.size());
    }

    float minDist = candidates[0].dist;
    for (const auto& c : candidates) {
        if (c.dist < minDist) minDist = c.dist;
    }

    vector<Unit*> closestGroup;
    for (const auto& c : candidates) {
        if (std::abs(c.dist - minDist) <= 0.001f) {
            closestGroup.push_back(c.unit);
        }
    }

    Unit* chosenTarget = closestGroup[getRandomIndex(closestGroup.size())];
    chosenTarget->takeDamage(atk, now);
    return 1;
}

bool hasEnemyInTriggerRange(const Unit* u, const vector<Unit*>& targets) {
    for (const auto& t : targets) {
        if (t->isDead() || !u->canTargetHeight(t->basic_stats.height)) continue;

        float dist = u->isGood ? (t->frontX() - u->frontX()) : (u->frontX() - t->frontX());
        bool inFrontOfBack = u->isGood ? (t->rect.x + t->rect.w > u->rect.x)
                                      : (t->rect.x < u->rect.x + u->rect.w);

        if (inFrontOfBack && dist <= u->basic_stats.triggerRange) {
            return true;
        }
    }
    return false;
}

void updateUnits(vector<Unit*>& units, vector<Unit*>& targets, vector<Projectile*>& projectiles, float dt, Uint64 now) {
    for (auto& u : units) {
        switch (u->state) {
            case UnitState::Moving:
                if (hasEnemyInTriggerRange(u, targets)) {
                    u->state = UnitState::Windup;
                    u->stateStartTime = now;
                } else {
                    u->rect.x += u->basic_stats.speed * (u->isGood ? 1.0f : -1.0f) * dt;
                }
                break;

            case UnitState::Windup:
                if (now - u->stateStartTime >= u->basic_stats.windupMs) {
                    u->releaseAttack(targets, projectiles, now);
                    u->state = UnitState::Cooldown;
                    u->stateStartTime = now;
                }
                break;

            case UnitState::Cooldown:
                if (now - u->stateStartTime >= u->basic_stats.cooldownMs) {
                    if (hasEnemyInTriggerRange(u, targets)) {
                        u->state = UnitState::Windup;
                        u->stateStartTime = now;
                    } else {
                        u->state = UnitState::Moving;
                    }
                }
                break;
        }
    }
}

void updateProjectiles(vector<Projectile*>& projectiles, vector<Unit*>& targets, float dt, Uint64 now) {
    for (auto& p : projectiles) {
        if (p->expired) continue;

        float dx = p->vx * dt;
        float dy = p->vy * dt;
        p->rect.x += dx;
        p->rect.y += dy;
        p->traveled += sqrt(dx * dx + dy * dy);

        if (p->traveled >= p->maxDistance || p->rect.y > 500.0f) {
            p->expired = true;
            continue;
        }

        bool hasCollided = false;
        for (const auto& t : targets) {
            if (t->isDead()) continue;
            if (!canHitHeight(t->basic_stats.height, p->canHitGnd, p->canHitSky)) continue;

            if (SDL_HasRectIntersectionFloat(&p->rect, &t->rect)) {
                hasCollided = true;
                break;
            }
        }

        if (hasCollided) {
            float impactX = p->isGood ? (p->rect.x + p->rect.w) : p->rect.x;
            float zoneLeft  = p->isAoE ? (impactX - p->splashRadius) : p->rect.x;
            float zoneRight = p->isAoE ? (impactX + p->splashRadius) : (p->rect.x + p->rect.w);

            applyDamageZone(zoneLeft, zoneRight, impactX, p->atk, p->isAoE, p->canHitGnd, p->canHitSky, targets, now);
            p->expired = true;
        }
    }
}

// 世界座標 -> 螢幕座標
SDL_FRect worldToScreen(const SDL_FRect& worldRect, const SDL_FRect& camera) {
    return {
        worldRect.x - camera.x,
        worldRect.y - camera.y,
        worldRect.w,
        worldRect.h
    };
}

void renderUnit(SDL_Renderer* renderer, const Unit* u, const SDL_FRect& camera, Uint64 now, SDL_Color bodyColor) {
    SDL_FRect unitScreen = worldToScreen(u->rect, camera);
    float topY = unitScreen.y;

    if (u->sprite) {
        float tw, th;
        SDL_GetTextureSize(u->sprite, &tw, &th);
        float drawH = u->rect.h + 10.0f;
        float drawW = drawH * tw / th;
        SDL_FRect spriteWorld = {
            u->isGood ? (u->rect.x - 10.0f) : (u->rect.x + u->rect.w + 10.0f - drawW),
            u->rect.y + u->rect.h - drawH,
            drawW, drawH
        };
        SDL_FRect spriteScreen = worldToScreen(spriteWorld, camera);
        topY = spriteScreen.y;

        if (now < u->hurtFlashUntil) SDL_SetTextureColorMod(u->sprite, 255, 110, 110);
        else                         SDL_SetTextureColorMod(u->sprite, 255, 255, 255);
        SDL_RenderTextureRotated(renderer, u->sprite, nullptr, &spriteScreen, 0.0, nullptr,
                                 u->isGood ? SDL_FLIP_NONE : SDL_FLIP_HORIZONTAL);
        SDL_SetTextureColorMod(u->sprite, 255, 255, 255);
    } else {
        if (now < u->hurtFlashUntil) {
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        } else if (u->isDead()) {
            // 死亡但保留的物件（例如塔）：變暗顯示，等待佔領
            SDL_SetRenderDrawColor(renderer, bodyColor.r / 3, bodyColor.g / 3, bodyColor.b / 3, 255);
        } else {
            SDL_SetRenderDrawColor(renderer, bodyColor.r, bodyColor.g, bodyColor.b, bodyColor.a);
        }
        SDL_RenderFillRect(renderer, &unitScreen);
    }

    u->renderAttackEffect(renderer, camera, now);

    float hpRatio = static_cast<float>(u->currentHp) / static_cast<float>(u->basic_stats.maxHp);
    SDL_FRect hpBg = { unitScreen.x, topY - 10.0f, unitScreen.w, 5.0f };
    SDL_FRect hpFg = { unitScreen.x, topY - 10.0f, unitScreen.w * hpRatio, 5.0f };

    SDL_SetRenderDrawColor(renderer, 60, 20, 20, 255);
    SDL_RenderFillRect(renderer, &hpBg);
    SDL_SetRenderDrawColor(renderer, 50, 220, 80, 255);
    SDL_RenderFillRect(renderer, &hpFg);
}

// 載入 PNG → 縮小 → 轉成貼圖 (SDL_Texture)
SDL_Texture* loadSprite(SDL_Renderer* renderer, const char* fileName, int targetH = 128) {
    string path = findAssetPath("allies", fileName);
    if (path.empty()) {
        SDL_Log("Cannot find sprite allies/%s", fileName);
        return nullptr;
    }

    SDL_Surface* surf = SDL_LoadPNG(path.c_str());
    if (!surf) {
        SDL_Log("Cannot load %s: %s", path.c_str(), SDL_GetError());
        return nullptr;
    }
    SDL_Log("Loaded sprite: %s", path.c_str());

    while (surf->h > targetH * 2) {
        SDL_Surface* half = SDL_ScaleSurface(surf, surf->w / 2, surf->h / 2, SDL_SCALEMODE_LINEAR);
        SDL_DestroySurface(surf);
        if (!half) return nullptr;
        surf = half;
    }

    SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer, surf);
    SDL_DestroySurface(surf);
    return tex;
}

// =====================================================================
// 資料定義表：UnitSlot（統一我方與敵方）、TowerSlot
// =====================================================================
enum class UnitKind {
    Melee,
    Archer
};

struct UnitSlot {
    UnitKind kind;
    STATS stats;
    SDL_Color allyColor;
    SDL_Color enemyColor;
    float w = 40.0f;
    float h = 60.0f;
    float hitOffset = 0.0f;     // Melee 用
    float hitLength = 35.0f;    // Melee 用
    float projSpeed = 450.0f;   // Archer 用
    float splashRadius = 0.0f;  // Archer 用
    SDL_Texture* sprite = nullptr;
};

struct TowerSlot {
    STATS stats;
    SDL_Color allyColor;
    SDL_Color enemyColor;
    float w = 80.0f;
    float h = 160.0f;
    bool capturable = true;
    SDL_Texture* sprite = nullptr;
};

struct AppState {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;

    const float SCREEN_W = 1200.0f;
    const float SCREEN_H = 800.0f;
    const float WORLD_W  = 2400.0f;
    const float WORLD_H  = 600.0f;
    const float gnd_y    = 440.0f;
    const float sky_y    = 260.0f;

    SDL_FRect camera = {0, 0, 800, 600};
    float cameraSpeed = 500.0f;

    // ---- 4 個召喚按鈕與 4 個升級按鈕（位於畫面下方，對應前 4 隻地面角色） ----
    static const int BTN_COUNT = 4;
    //                                          slot   {  x,   y,   w,  h}   快速鍵           冷卻(ms)
    SummonButton summonBtns[BTN_COUNT] = {
        SummonButton(0, {100, 610, 150, 84}, SDL_SCANCODE_1, 1500),  // 1. 地面近戰單點
        SummonButton(1, {265, 610, 150, 84}, SDL_SCANCODE_2, 3000),  // 2. 地面近戰範圍
        SummonButton(2, {430, 610, 150, 84}, SDL_SCANCODE_3, 2500),  // 3. 地面遠戰單點
        SummonButton(3, {595, 610, 150, 84}, SDL_SCANCODE_4, 4500),  // 4. 地面遠戰範圍
    };
    UpgradeButton upgradeBtns[BTN_COUNT] = {
        UpgradeButton(0, {100, 706, 150, 36}, SDL_SCANCODE_Q),       // 升級 1 號
        UpgradeButton(1, {265, 706, 150, 36}, SDL_SCANCODE_W),       // 升級 2 號
        UpgradeButton(2, {430, 706, 150, 36}, SDL_SCANCODE_E),       // 升級 3 號
        UpgradeButton(3, {595, 706, 150, 36}, SDL_SCANCODE_R),       // 升級 4 號
    };
    vector<Button*> buttons;
    SDL_FRect uiArea    = {0, 600, SCREEN_W, 200};
    SDL_FRect moneyArea = {940, 610, 240, 84};
    InfoPanel infoPanel = InfoPanel({100, 702, 810, 90});
    TextRenderer smallText;
    TextRenderer bigText;

    // ---- 統一的單位定義表：我方與敵方共用 ----
    static const int SLOT_COUNT = 7;
    UnitSlot unitSlots[SLOT_COUNT] = {
        // kind, { maxHp, atk, canHitGnd, canHitSky, isAoE, triggerRange, windupMs, cooldownMs, speed, height },   allyColor,          enemyColor,         w,    h,    offset, length, projSpd, splash
        { UnitKind::Melee,  { 150, 35, true,  false, false,  30.0f, 250,  600, 150.0f, gnd }, {255,  60,  60, 255}, { 60, 180, 220, 255}, 40.f, 60.f, 0.0f,  35.0f,   0.0f,  0.0f }, // 0: 地面近戰單點
        { UnitKind::Melee,  { 220, 45, true,  false, true,   40.0f, 500, 1200, 110.0f, gnd }, {255,  60,  60, 255}, { 60, 150, 200, 255}, 40.f, 60.f, 0.0f,  55.0f,   0.0f,  0.0f }, // 1: 地面近戰範圍
        { UnitKind::Archer, {  80, 25, true,  true,  false, 320.0f, 300,  800, 120.0f, gnd }, {255, 170,  60, 255}, { 90, 210, 230, 255}, 40.f, 60.f, 0.0f,   0.0f, 650.0f,  0.0f }, // 2: 地面遠戰單點
        { UnitKind::Archer, {  70, 50, true,  false, true,  380.0f, 600, 1500, 100.0f, gnd }, {200,  90, 255, 255}, {140, 120, 255, 255}, 40.f, 60.f, 0.0f,   0.0f, 650.0f, 65.0f }, // 3: 地面遠戰範圍
        { UnitKind::Melee,  { 130, 30, false, true,  false,  30.0f, 250,  600, 150.0f, sky }, {100, 220, 255, 255}, {255, 130, 180, 255}, 40.f, 60.f, 0.0f,  35.0f,   0.0f,  0.0f }, // 4: 空中近戰單點 (5 / B)
        { UnitKind::Archer, {  80, 25, true,  true,  false, 320.0f, 300,  800, 120.0f, sky }, {160, 255, 140, 255}, {255, 190,  90, 255}, 40.f, 60.f, 0.0f,   0.0f, 650.0f,  0.0f }, // 5: 空中遠戰單點 (6 / N，可對空對地)
        { UnitKind::Archer, {  75, 45, false, true,  true,  360.0f, 600, 1500, 105.0f, sky }, {255, 120, 200, 255}, {255, 140,  70, 255}, 40.f, 60.f, 0.0f,   0.0f, 650.0f, 70.0f }, // 6: 空中遠戰範圍 (7 / V，僅對空)
    };

    // ---- 塔的定義表：我方與敵方共用同一個 class Tower（靠 isGood 區分） ----
    static const int TOWER_SLOT_COUNT = 2;
    TowerSlot towerSlots[TOWER_SLOT_COUNT] = {
        // { maxHp, atk, canHitGnd, canHitSky, isAoE, triggerRange, windupMs, cooldownMs, speed, height }, allyColor,          enemyColor,         w,    h,     capturable
        { {  600, 0, false, false, false, 0.0f, 0, 0, 0.0f, both }, { 80, 160, 255, 255}, {200,  70,  70, 255}, 70.f, 150.f, true  }, // 0: 小塔（前哨塔，可佔領）
        { { 1200, 0, false, false, false, 0.0f, 0, 0, 0.0f, both }, { 50, 120, 230, 255}, {170,  40,  40, 255}, 90.f, 190.f, false }, // 1: 主塔（基地塔，不可佔領）
    };

    // ---- 價錢、升級、金錢 ----
    int slotCost[BTN_COUNT] = { 10, 15, 40, 30 };
    int upgradeAtk = 10;
    int upgradeHp  = 15;
    Wallet wallet = Wallet(50, 1000, 10.0f);

    // 取得第 i 個角色「加上升級之後」的數值（只影響前 BTN_COUNT 隻可升級的我方角色）
    STATS getSlotStats(int i) const {
        STATS st = unitSlots[i].stats;
        if (i >= 0 && i < BTN_COUNT) {
            int bonus = upgradeBtns[i].getLevel() - 1;
            st.atk   += upgradeAtk * bonus;
            st.maxHp += upgradeHp * bonus;
        }
        return st;
    }

    SDL_FRect ground = {0, 500, WORLD_W + SCREEN_W, 100};
    vector<Unit*> ally;
    vector<Unit*> enemy;
    vector<Projectile*> allyProjectiles;
    vector<Projectile*> enemyProjectiles;

    Uint64 last = 0;
};

// 找出某陣營中「最靠近敵方」的存活塔，回傳新單位出生的世界 X 座標
float getSpawnX(const AppState* state, bool isGood, float unitW) {
    const vector<Unit*>& list = isGood ? state->ally : state->enemy;
    const Tower* frontTower = nullptr;

    for (const auto* u : list) {
        const auto* tower = dynamic_cast<const Tower*>(u);
        if (!tower || tower->isDead()) continue;

        if (!frontTower) {
            frontTower = tower;
        } else if (isGood && tower->centerX() > frontTower->centerX()) {
            frontTower = tower;
        } else if (!isGood && tower->centerX() < frontTower->centerX()) {
            frontTower = tower;
        }
    }

    if (frontTower) {
        return frontTower->centerX() - unitW * 0.5f;
    }
    return isGood ? 50.0f : 2600.0f;
}

// 統一的召喚函式：我方角色自動套用升級加成，並從最前線存活的塔出生
Unit* spawnUnit(AppState* state, int slotIdx, bool isGood) {
    if (slotIdx < 0 || slotIdx >= AppState::SLOT_COUNT) return nullptr;
    const UnitSlot& slot = state->unitSlots[slotIdx];
    STATS st = isGood ? state->getSlotStats(slotIdx) : slot.stats;

    Unit* u = nullptr;
    if (slot.kind == UnitKind::Melee) {
        u = new Melee(st, isGood, slot.hitOffset, slot.hitLength);
    } else {
        u = new Archer(st, isGood, slot.projSpeed, slot.splashRadius);
    }

    float spawnX = getSpawnX(state, isGood, slot.w);
    float spawnY = (st.height == sky) ? state->sky_y : state->gnd_y;
    u->rect   = {spawnX, spawnY, slot.w, slot.h};
    u->sprite = isGood ? slot.sprite : nullptr;
    u->color  = isGood ? slot.allyColor : slot.enemyColor;

    if (isGood) state->ally.push_back(u);
    else        state->enemy.push_back(u);
    return u;
}

// 統一的建塔函式
Tower* spawnTower(AppState* state, int slotIdx, float x, bool isGood) {
    if (slotIdx < 0 || slotIdx >= AppState::TOWER_SLOT_COUNT) return nullptr;
    const TowerSlot& slot = state->towerSlots[slotIdx];

    Tower* t = new Tower(slot.stats, isGood, slot.capturable, slot.allyColor, slot.enemyColor);
    t->rect   = { x, state->ground.y - slot.h, slot.w, slot.h };
    t->sprite = slot.sprite;

    if (isGood) state->ally.push_back(t);
    else        state->enemy.push_back(t);
    return t;
}

// 把 fromList 裡「可佔領且已死亡」的單位抽出來，轉陣營後放進 out（不 delete）
void extractCaptured(vector<Unit*>& fromList, bool newIsGood, vector<Unit*>& out) {
    vector<Unit*> remaining;
    for (Unit* u : fromList) {
        if (u->isCapturable() && u->isDead()) {
            u->captureBy(newIsGood);
            out.push_back(u);
        } else {
            remaining.push_back(u);
        }
    }
    fromList = remaining;
}

// 處理可佔領小塔被打爆後的陣營轉換（誰打爆就變成誰的塔，不 delete）
void handleTowerCaptures(AppState* state) {
    vector<Unit*> toAlly;
    vector<Unit*> toEnemy;

    extractCaptured(state->enemy, true,  toAlly);
    extractCaptured(state->ally,  false, toEnemy);

    for (Unit* u : toAlly)  state->ally.push_back(u);
    for (Unit* u : toEnemy) state->enemy.push_back(u);
}

// 按下第 i 個召喚按鈕（檢查冷卻與金錢）
void trySummon(AppState* state, int i) {
    if (i < 0 || i >= AppState::BTN_COUNT) return;
    Uint64 now = SDL_GetTicks();
    SummonButton& btn = state->summonBtns[i];
    if (!btn.isReady(now)) return;
    if (!state->wallet.spend(state->slotCost[i])) return;
    btn.startCooldown(now);

    spawnUnit(state, i, true);
}

// ---------------- 按鈕、數值欄位的實作 ----------------

void SummonButton::onPress(AppState* state) {
    trySummon(state, slot);
}

void SummonButton::render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const {
    float progress  = cooldownProgress(now);
    bool ready      = progress >= 1.0f;
    int cost        = state->slotCost[slot];
    bool affordable = state->wallet.canAfford(cost);
    bool canPress   = ready && affordable;
    const TextRenderer& text = state->smallText;
    SDL_Color white = {255, 255, 255, 255};
    SDL_Color red   = {255, 90, 90, 255};

    // 第 1 層：暗色底
    SDL_SetRenderDrawColor(renderer, 35, 45, 70, 255);
    SDL_RenderFillRect(renderer, &rect);

    // 第 2 層：進度條
    SDL_FRect bar = { rect.x, rect.y, rect.w * progress, rect.h };
    if (canPress && isHovered()) SDL_SetRenderDrawColor(renderer, 100, 180, 255, 255);
    else if (canPress)           SDL_SetRenderDrawColor(renderer, 50, 120, 220, 255);
    else                         SDL_SetRenderDrawColor(renderer, 60, 100, 160, 255);
    SDL_RenderFillRect(renderer, &bar);

    // 第 3 層：角色圖示（統一讀取 unitSlots）
    const UnitSlot& unitSlot = state->unitSlots[slot];
    SDL_Texture* icon = unitSlot.sprite;
    if (icon) {
        SDL_FRect iconArea = { rect.x + 24.0f, rect.y + 8.0f, rect.w - 70.0f, rect.h - 16.0f };
        Uint8 c = canPress ? 255 : 130;
        SDL_SetTextureColorMod(icon, c, c, c);
        drawTextureFit(renderer, icon, iconArea);
        SDL_SetTextureColorMod(icon, 255, 255, 255);
    } else {
        SDL_FRect box = { rect.x + 50.0f, rect.y + 20.0f, 28.0f, 44.0f };
        SDL_Color c = unitSlot.allyColor;
        float k = canPress ? 1.0f : 0.5f;
        SDL_SetRenderDrawColor(renderer, (Uint8)(c.r * k), (Uint8)(c.g * k), (Uint8)(c.b * k), 255);
        SDL_RenderFillRect(renderer, &box);
    }

    // 第 4 層：文字
    text.print(rect.x + 6.0f, rect.y + 2.0f, white, "%d", slot + 1);
    text.printRight(rect.x + rect.w - 6.0f, rect.y + rect.h - 28.0f, affordable ? white : red, "$%d", cost);
    if (!ready) {
        float remain = (CDtime - (now - last)) / 1000.0f;
        text.printRight(rect.x + rect.w - 6.0f, rect.y + 2.0f, white, "%.1f", remain);
    }

    // 第 5 層：外框
    if (canPress) SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    else          SDL_SetRenderDrawColor(renderer, 80, 90, 110, 255);
    SDL_RenderRect(renderer, &rect);
}

void UpgradeButton::onPress(AppState* state) {
    level++;
    STATS st = state->getSlotStats(slot);
    SDL_Log("Slot %d -> Lv.%d (HP %d, ATK %d)", slot + 1, level, st.maxHp, st.atk);
}

void UpgradeButton::render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const {
    (void)now;
    const char* keyNames[] = { "Q", "W", "E", "R" };
    SDL_Color white = {255, 255, 255, 255};
    if (isHovered()) SDL_SetRenderDrawColor(renderer, 60, 190, 90, 255);
    else             SDL_SetRenderDrawColor(renderer, 30, 140, 60, 255);
    SDL_RenderFillRect(renderer, &rect);
    state->smallText.print(rect.x + 8.0f, rect.y + 5.0f, white, "%s 升級", keyNames[slot]);
    state->smallText.printRight(rect.x + rect.w - 8.0f, rect.y + 5.0f, white, "Lv.%d", level);
}

void InfoPanel::render(SDL_Renderer* renderer, const AppState* state, int slot) const {
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderFillRect(renderer, &rect);
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    SDL_RenderRect(renderer, &rect);

    // ★★★ 數值欄位的內容寫在這裡 ★★★
    // 下面是範例，把 /* 和 */ 刪掉就能看到效果：
    /*
    const TextRenderer& text = state->smallText;
    SDL_Color white = {255, 255, 255, 255};
    STATS st = state->getSlotStats(slot);
    const char* names[] = { "劍士", "重劍士", "弓箭手", "法師" };
    text.print(rect.x + 20.0f,  rect.y + 14.0f, white, "%s", names[slot]);
    text.print(rect.x + 20.0f,  rect.y + 48.0f, white, "血量：%d", st.maxHp);
    text.print(rect.x + 200.0f, rect.y + 48.0f, white, "攻擊力：%d", st.atk);
    text.print(rect.x + 400.0f, rect.y + 48.0f, white, "射程：%.0f", st.triggerRange);
    */
    (void)state;
    (void)slot;
}

// Initialization
SDL_AppResult SDL_AppInit(void** appstate, int argc, char** argv) {
    if (!SDL_Init(SDL_INIT_VIDEO))
        return SDL_APP_FAILURE;
    if (!TTF_Init()) SDL_Log("TTF_Init failed: %s", SDL_GetError());

    auto* state = new AppState();
    *appstate = state;

    if (!SDL_CreateWindowAndRenderer("Summon & Scroll Camera", (int)state->SCREEN_W, (int)state->SCREEN_H, 0, &state->window, &state->renderer)) {
        return SDL_APP_FAILURE;
    }
    SDL_SetRenderDrawBlendMode(state->renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderVSync(state->renderer, 1);
    state->last = SDL_GetTicks();

    // 載入角色圖片：按鈕 1、2 的角色
    state->unitSlots[0].sprite = loadSprite(state->renderer, "ally1.png");
    state->unitSlots[1].sprite = loadSprite(state->renderer, "ally2.png");

    // 載入字型：同一個字型檔，開兩種大小
    state->smallText.load(state->renderer, "NotoSansTC-Regular.otf", 18.0f);
    state->bigText.load(state->renderer, "NotoSansTC-Regular.otf", 28.0f);

    // 註冊全部 8 個按鈕（多型）
    for (int i = 0; i < AppState::BTN_COUNT; i++) {
        state->buttons.push_back(&state->summonBtns[i]);
        state->buttons.push_back(&state->upgradeBtns[i]);
    }

    // 放置測試用的我方／敵方塔（共用同一個 class Tower，靠 isGood 區分）
    spawnTower(state, 1,   20.0f, true);   // 我方主塔
    spawnTower(state, 0, 1100.0f, false);  // 敵方前哨塔（打爆後可佔領）
    spawnTower(state, 1, 2200.0f, false);  // 敵方主塔

    return SDL_APP_CONTINUE;
}

// Event
SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event) {
    auto* state = static_cast<AppState*>(appstate);

    if (event->type == SDL_EVENT_QUIT)
        return SDL_APP_SUCCESS;

    // 8 個按鈕（滑鼠點擊、數字鍵 1~4、Q/W/E/R）用多型統一處理
    for (Button* b : state->buttons) {
        if (b->isPressed(event)) b->onPress(state);
    }

    // 測試用快捷鍵：5~7 我方空中單位、SPACE/M/B/N/V 敵方單位
    if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat) {
        if (event->key.scancode == SDL_SCANCODE_5) spawnUnit(state, 4, true);  // 我方空中近戰
        if (event->key.scancode == SDL_SCANCODE_6) spawnUnit(state, 5, true);  // 我方空中遠戰單點
        if (event->key.scancode == SDL_SCANCODE_7) spawnUnit(state, 6, true);  // 我方空中遠戰範圍

        if (event->key.scancode == SDL_SCANCODE_SPACE) spawnUnit(state, 2, false); // 敵方地面遠戰單點
        if (event->key.scancode == SDL_SCANCODE_M)     spawnUnit(state, 3, false); // 敵方地面遠戰範圍
        if (event->key.scancode == SDL_SCANCODE_B)     spawnUnit(state, 4, false); // 敵方空中近戰
        if (event->key.scancode == SDL_SCANCODE_N)     spawnUnit(state, 5, false); // 敵方空中遠戰單點
        if (event->key.scancode == SDL_SCANCODE_V)     spawnUnit(state, 6, false); // 敵方空中遠戰範圍
    }

    return SDL_APP_CONTINUE;
}

// Update & Render
SDL_AppResult SDL_AppIterate(void* appstate) {
    auto* state = static_cast<AppState*>(appstate);

    // 1. Delta Time
    Uint64 now = SDL_GetTicks();
    float dt = (now - state->last) / 1000.0f;
    state->last = now;

    // 2. 攝影機控制
    const bool* keys = SDL_GetKeyboardState(nullptr);
    if (keys[SDL_SCANCODE_A]) state->camera.x -= state->cameraSpeed * dt;
    if (keys[SDL_SCANCODE_D]) state->camera.x += state->cameraSpeed * dt;
    state->camera.x = SDL_clamp(state->camera.x, 0.0f, state->WORLD_W - state->camera.w);

    // 3. 金錢、單位、投射物與塔佔領更新
    state->wallet.update(dt);

    updateUnits(state->ally, state->enemy, state->allyProjectiles, dt, now);
    updateUnits(state->enemy, state->ally, state->enemyProjectiles, dt, now);

    updateProjectiles(state->allyProjectiles, state->enemy, dt, now);
    updateProjectiles(state->enemyProjectiles, state->ally, dt, now);

    // 可佔領小塔被打爆時轉換陣營（主塔不可佔領，維持死亡保留）
    handleTowerCaptures(state);

    // 統一清除死亡單位（塔除外）、超出地圖邊界單位與過期子彈
    state->ally.erase(
        std::remove_if(state->ally.begin(), state->ally.end(),
            [state](Unit* u) {
                if ((u->isDead() && u->removeWhenDead()) || u->rect.x > state->WORLD_W) { delete u; return true; }
                return false;
            }),
        state->ally.end()
    );

    state->enemy.erase(
        std::remove_if(state->enemy.begin(), state->enemy.end(),
            [](Unit* u) {
                if ((u->isDead() && u->removeWhenDead()) || (u->rect.x + u->rect.w) < 0.0f) { delete u; return true; }
                return false;
            }),
        state->enemy.end()
    );

    state->allyProjectiles.erase(
        std::remove_if(state->allyProjectiles.begin(), state->allyProjectiles.end(),
            [](Projectile* p) {
                if (p->expired) { delete p; return true; }
                return false;
            }),
        state->allyProjectiles.end()
    );

    state->enemyProjectiles.erase(
        std::remove_if(state->enemyProjectiles.begin(), state->enemyProjectiles.end(),
            [](Projectile* p) {
                if (p->expired) { delete p; return true; }
                return false;
            }),
        state->enemyProjectiles.end()
    );

    // 4. Render
    SDL_Renderer* renderer = state->renderer;
    SDL_SetRenderDrawColor(renderer, 30, 30, 40, 255);
    SDL_RenderClear(renderer);

    // 背景參考柱子
    SDL_SetRenderDrawColor(renderer, 70, 70, 90, 255);
    for (float x = 100.0f; x < state->WORLD_W; x += 200.0f) {
        SDL_FRect pillar = {x, 300.0f, 30.0f, 200.0f};
        SDL_FRect pillarScreen = worldToScreen(pillar, state->camera);
        SDL_RenderFillRect(renderer, &pillarScreen);
    }

    // 地板
    SDL_SetRenderDrawColor(renderer, 0, 180, 0, 255);
    SDL_FRect groundScreen = worldToScreen(state->ground, state->camera);
    SDL_RenderFillRect(renderer, &groundScreen);

    // 繪製雙方單位與塔（含血條、閃白與揮砍框）
    for (const auto& u : state->ally) {
        renderUnit(renderer, u, state->camera, now, u->color);
    }
    for (const auto& u : state->enemy) {
        renderUnit(renderer, u, state->camera, now, u->color);
    }

    // 繪製飛行中的投射物
    SDL_SetRenderDrawColor(renderer, 255, 220, 100, 255);
    for (const auto& p : state->allyProjectiles) {
        SDL_FRect pScreen = worldToScreen(p->rect, state->camera);
        SDL_RenderFillRect(renderer, &pScreen);
    }
    SDL_SetRenderDrawColor(renderer, 255, 100, 220, 255);
    for (const auto& p : state->enemyProjectiles) {
        SDL_FRect pScreen = worldToScreen(p->rect, state->camera);
        SDL_RenderFillRect(renderer, &pScreen);
    }

    // ---- 下方 UI（後畫的會蓋住先畫的，所以數值欄位最後畫） ----
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderFillRect(renderer, &state->uiArea);
    state->wallet.render(renderer, state->bigText, state->moneyArea);
    for (Button* b : state->buttons) b->render(renderer, state, now);
    for (int i = 0; i < AppState::BTN_COUNT; i++) {
        if (state->summonBtns[i].isHovered()) state->infoPanel.render(renderer, state, i);
    }

    SDL_RenderPresent(renderer);
    return SDL_APP_CONTINUE;
}

// Cleanup
void SDL_AppQuit(void* appstate, SDL_AppResult result) {
    (void)result;
    auto* state = static_cast<AppState*>(appstate);
    if (state) {
        for (auto* u : state->ally)             delete u;
        for (auto* u : state->enemy)            delete u;
        for (auto* p : state->allyProjectiles)  delete p;
        for (auto* p : state->enemyProjectiles) delete p;
        for (auto& slot : state->unitSlots) {
            if (slot.sprite) SDL_DestroyTexture(slot.sprite);
        }
        for (auto& slot : state->towerSlots) {
            if (slot.sprite) SDL_DestroyTexture(slot.sprite);
        }
        state->smallText.close();
        state->bigText.close();
        TTF_Quit();
        if (state->renderer) SDL_DestroyRenderer(state->renderer);
        if (state->window)   SDL_DestroyWindow(state->window);
        delete state;
    }
}
