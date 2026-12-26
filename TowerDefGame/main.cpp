#define SDL_MAIN_USE_CALLBACKS 1

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <vector>
#include <algorithm>
#include <random>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <string>

using namespace std;

// 【修正 1】補上全域唯一 ID 產生器
int generateId() {
    static int nextId = 1;
    return nextId++;
}

// 把貼圖等比例縮放，置中畫進 area 這個框裡（不會變形）
void drawTextureFit(SDL_Renderer* renderer, SDL_Texture* tex, const SDL_FRect& area) {
    float tw, th;
    SDL_GetTextureSize(tex, &tw, &th);                       // 取得貼圖原始寬高
    float scale = std::min(area.w / tw, area.h / th);        // 取「比較小」的縮放比例，才塞得進框
    SDL_FRect dst = { area.x + (area.w - tw * scale) * 0.5f,
                      area.y + (area.h - th * scale) * 0.5f,
                      tw * scale, th * scale };
    SDL_RenderTexture(renderer, tex, nullptr, &dst);         // nullptr = 使用整張圖
}

const SDL_Color WHITE = {255, 255, 255, 255};
const SDL_Color RED   = {255, 90, 90, 255};

struct AppState;     // 前向宣告，內容在後面
struct ButtonSlot;

// =====================================================================
// 介面的 class 關係
//
//   UIElement（抽象）─┬─ Button（抽象）─┬─ SummonButton   召喚角色、冷卻
//                     │                 └─ UpgradeButton  升級、記錄等級
//                     ├─ MoneyPanel     顯示金錢
//                     └─ InfoPanel      顯示角色數值
//
//   GameUI：擁有並管理以上所有元件（組合）
//   Wallet：金錢資料，和「怎麼顯示」分開
// =====================================================================
class UIElement {
protected:
    SDL_FRect rect = {0, 0, 0, 0};   // 在螢幕上的位置與大小，由 GameUI 排版時設定

    void drawBox(SDL_Renderer* renderer, SDL_Color fill, SDL_Color border) const;

    // 用 SDL 內建字型畫字（只支援英文、數字、符號）。每個字 8x8 像素，scale = 放大倍數
    // 數字要先轉成字串，例如 "HP: " + to_string(hp)
    // alignRight = true 時，x 是文字的右邊界
    static void drawText(SDL_Renderer* renderer, float x, float y, float scale,
                         SDL_Color color, const string& text, bool alignRight = false);

public:
    virtual ~UIElement() = default;
    void setRect(const SDL_FRect& area) { rect = area; }
    virtual void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const = 0;
};

class Button : public UIElement {
private:
    SDL_Scancode hotkey;

protected:
    int slot;   // 對應第幾個角色，從 0 開始
    bool contains(float x, float y) const;

public:
    Button(int slotIndex, SDL_Scancode key) : hotkey(key), slot(slotIndex) {}
    int getSlot() const { return slot; }
    bool isHovered() const;                         // 滑鼠是否停在按鈕上
    bool isPressed(const SDL_Event* event) const;   // 滑鼠左鍵點擊，或按下快速鍵
    virtual void onPress(AppState* state) = 0;
};

class SummonButton : public Button {
private:
    Uint64 cooldownMs;
    Uint64 lastPress = 0;
    bool used = false;   // 還沒按過 → 開局不用先等冷卻

    float cooldownProgress(Uint64 now) const;   // 0 = 剛按下，1 = 冷卻完成

public:
    SummonButton(int slotIndex, SDL_Scancode key, Uint64 cd) : Button(slotIndex, key), cooldownMs(cd) {}
    void onPress(AppState* state) override;
    void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const override;
};

class UpgradeButton : public Button {
private:
    int level = 1;

public:
    using Button::Button;   // 沿用 Button 的建構子
    int getLevel() const { return level; }
    void onPress(AppState*) override { level++; }
    void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const override;
};

class MoneyPanel : public UIElement {
public:
    void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const override;
};

class InfoPanel : public UIElement {
public:
    void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const override;
};

class Wallet {
private:
    float money;       // 用 float：每一幀只增加零點幾元，用 int 會被捨去成 0
    int maxMoney;
    float perSecond;

public:
    Wallet(int start, int maxM, float perSec) : money((float)start), maxMoney(maxM), perSecond(perSec) {}
    void update(float dt) { money = min(money + perSecond * dt, (float)maxMoney); }
    int  getMoney() const { return (int)money; }
    int  getMax()   const { return maxMoney; }
    bool canAfford(int cost) const { return getMoney() >= cost; }
    bool spend(int cost);   // 錢夠就扣款並回傳 true
};

class GameUI {
private:
    vector<UIElement*> elements;   // 全部元件，依照繪製順序（後面的會蓋住前面的）；由 GameUI 負責 delete
    vector<SummonButton*> summonBtns;
    vector<UpgradeButton*> upgradeBtns;
    vector<Button*> buttons;       // 以上兩種按鈕，處理輸入時一起檢查
    MoneyPanel* moneyPanel;
    InfoPanel* infoPanel;
    SDL_FRect background = {0, 0, 0, 0};

public:
    static constexpr float HEIGHT = 200.0f;   // 下方 UI 的高度

    GameUI(const ButtonSlot* slots, int count);
    ~GameUI();
    GameUI(const GameUI&) = delete;           // 裡面有自己 new 的指標，禁止複製
    GameUI& operator=(const GameUI&) = delete;

    void layout(float screenW, float screenH);   // 依照螢幕大小置中排列
    void handleEvent(AppState* state, const SDL_Event* event);
    void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const;
    int  getLevel(int slot) const { return upgradeBtns[slot]->getLevel(); }
    int  hoveredSlot() const;                    // 滑鼠停在第幾個角色按鈕上，沒有則回傳 -1
};

enum Height {
    sky, gnd
};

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
    float triggerRange;   // 距離敵人多少像素時停下腳步
    Uint64 windupMs;      // 前搖時間 (ms)，時間到才真正出手
    Uint64 cooldownMs;    // 冷卻時間 (ms)，時間到才進行下一輪判定
    float speed;// 移動速度 (統一填正數，方向由 isGood 決定)
    Height height = gnd;
};

struct Projectile {
    uint64_t id;
    SDL_FRect rect;
    bool isGood;
    int atk;
    float speed;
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

    SDL_Texture* sprite = nullptr;          // 角色圖片（nullptr = 沒有圖，畫色塊）
    SDL_Color color = {255, 60, 60, 255};   // 沒有圖時的顏色

    Unit(STATS st, bool isG) : id(generateId()), basic_stats(st), currentHp(st.maxHp), isGood(isG) {}
    virtual ~Unit() = default; // 必加！確保透過父類別指標刪除時，子類別能正確解構
    float frontX()  const { return isGood ? (rect.x + rect.w) : rect.x; }
    bool isDead()   const { return currentHp <= 0; }
    float centerX() const { return rect.x + rect.w * 0.5f; }
    virtual void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now)=0;
    virtual void renderAttackEffect(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const {}
    void takeDamage(int dmg, Uint64 now) {
        currentHp = max(0, currentHp - dmg);
        hurtFlashUntil = now + 90;
    }
    bool canTargetHeight(Height targetHeight) const {
        return (targetHeight == gnd && basic_stats.canHitGnd) ||
               (targetHeight == sky && basic_stats.canHitSky);
    }
};
int applyDamageZone(float zoneLeft, float zoneRight, float refX,int atk, bool isAoE, bool canHitGnd, bool canHitSky,vector<Unit*>& targets, Uint64 now);
SDL_FRect worldToScreen(const SDL_FRect& worldRect, const SDL_FRect& camera);

class Melee :public Unit{
public:
    float hitOffset;
    float hitLength;
    Melee(STATS st, bool isG, float offset = 0.0f, float length = 35.0f): Unit(st, isG), hitOffset(offset), hitLength(length) {}
    
    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override
    {
        const STATS& st = basic_stats;
        attackEffectUntil = now + 120;
        float zoneLeft  = isGood ? (frontX() + hitOffset): (frontX() - hitOffset - hitLength);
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

class Archer :public Unit{
public:
    float projSpeed;
    float splashRadius;
    Archer(STATS st, bool isG, float projSpd = 400.0f, float splash = 0.0f): Unit(st, isG), projSpeed(projSpd), splashRadius(splash) {}
    
    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override {
            attackEffectUntil = now + 120;
            Projectile* p = new Projectile();
            p->id = generateId();
            p->isGood = isGood;
            p->rect = {isGood ? frontX() : (frontX() - 14.0f),rect.y + rect.h * 0.4f,14.0f,8.0f};
            p->atk = basic_stats.atk;
            p->speed = isGood ? projSpeed : -projSpeed;
            p->maxDistance = basic_stats.triggerRange + 80.0f;
            p->splashRadius = splashRadius;
            p->isAoE = basic_stats.isAoE;
            p->canHitGnd = basic_stats.canHitGnd;
            p->canHitSky = basic_stats.canHitSky;
            projectiles.push_back(p);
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

int applyDamageZone(float zoneLeft, float zoneRight, float refX,int atk, bool isAoE, bool canHitGnd, bool canHitSky,vector<Unit*>& targets, Uint64 now)
{
    vector<TargetCandidate> candidates;

    for (auto& t : targets) {
        if (t->isDead()) continue;

        bool heightOk = (t->basic_stats.height == gnd && canHitGnd) ||
                        (t->basic_stats.height == sky && canHitSky);
        if (!heightOk) continue;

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

bool hasEnemyInTriggerRange(const Unit* u, const vector<Unit*>& targets)
{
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

        float step = p->speed * dt;
        p->rect.x += step;
        p->traveled += std::abs(step);

        if (p->traveled >= p->maxDistance) {
            p->expired = true;
            continue;
        }

        bool hasCollided = false;
        for (const auto& t : targets) {
            if (t->isDead()) continue;

            bool heightOk = (t->basic_stats.height == gnd && p->canHitGnd) ||
                            (t->basic_stats.height == sky && p->canHitSky);
            if (!heightOk) continue;

            if (p->rect.x <= t->rect.x + t->rect.w && p->rect.x + p->rect.w >= t->rect.x) {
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

// 【修正 6】補上單位渲染函式 (本體、受擊閃白、近戰揮砍框、血條)
void renderUnit(SDL_Renderer* renderer, const Unit* u, const SDL_FRect& camera, Uint64 now, SDL_Color bodyColor) {
    SDL_FRect unitScreen = worldToScreen(u->rect, camera);
    float topY = unitScreen.y;   // 角色畫面最上緣，血條畫在它上面

    if (u->sprite) {
        // ---- 有圖片：畫圖 ----
        // 碰撞框 (rect) 不變，只是畫的時候換成圖片。
        // 圖片的身體在左邊、劍往右伸出去，所以圖片比碰撞框寬，往左多留 10px 讓身體對齊碰撞框。
        float tw, th;
        SDL_GetTextureSize(u->sprite, &tw, &th);
        float drawH = u->rect.h + 10.0f;     // 高度：比碰撞框高一點
        float drawW = drawH * tw / th;      // 寬度：照原圖比例，才不會變形
        SDL_FRect spriteWorld = {
            u->isGood ? (u->rect.x - 10.0f) : (u->rect.x + u->rect.w + 10.0f - drawW),
            u->rect.y + u->rect.h - drawH,    // 底部貼齊碰撞框底部（站在地上）
            drawW, drawH
        };
        SDL_FRect spriteScreen = worldToScreen(spriteWorld, camera);
        topY = spriteScreen.y;

        // 受傷：用 ColorMod 把圖片染紅（只能變暗/變色，不能變白）
        if (now < u->hurtFlashUntil) SDL_SetTextureColorMod(u->sprite, 255, 110, 110);
        else                        SDL_SetTextureColorMod(u->sprite, 255, 255, 255);
        // 圖片面向右邊；敵方要面向左邊時就水平翻轉
        SDL_RenderTextureRotated(renderer, u->sprite, nullptr, &spriteScreen, 0.0, nullptr,
                                 u->isGood ? SDL_FLIP_NONE : SDL_FLIP_HORIZONTAL);
        SDL_SetTextureColorMod(u->sprite, 255, 255, 255);
    } else {
        // ---- 沒有圖片：畫色塊（原本的做法） ----
        if (now < u->hurtFlashUntil) {
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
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

// =====================================================================
// 載入 PNG → 縮小 → 轉成貼圖 (SDL_Texture)
//   SDL_Surface：放在「記憶體」的圖片，可以用 CPU 修改（例如縮放）
//   SDL_Texture：放在「顯示卡」的圖片，畫起來快，畫圖都用這個
// =====================================================================
SDL_Texture* loadSprite(SDL_Renderer* renderer, const char* fileName, int targetH = 128) {
    // 只用相對位置找圖，不寫死絕對路徑；路徑一律用 '/'，Mac 和 Windows 都通用。依序找：
    //   1. exe 所在資料夾的 allies/（分享給別人時用）
    //   2. 目前工作資料夾的 allies/
    //   3. main.cpp 所在資料夾的 allies/（開發時用，__FILE__ 由編譯器自動填入）
    const char* base = SDL_GetBasePath();   // exe 所在的資料夾（SDL 會自動加上結尾的斜線）
    if (!base) base = "";
    char candidates[3][512];
    char* cwd = SDL_GetCurrentDirectory();  // 目前工作資料夾（只用來印出除錯訊息）
    const char* sourceFile = __FILE__;
    // 找最後一個分隔符號：Mac 是 '/'，Windows 可能是 '\'
    const char* lastSlash     = strrchr(sourceFile, '/');
    const char* lastBackslash = strrchr(sourceFile, '\\');
    const char* sourceSlash   = lastSlash;
    if (lastBackslash && (!sourceSlash || lastBackslash > sourceSlash)) sourceSlash = lastBackslash;
    SDL_snprintf(candidates[0], 512, "%sallies/%s", base, fileName);   // 1. exe 旁邊的 allies/
    SDL_snprintf(candidates[1], 512, "allies/%s", fileName);           // 2. 目前工作資料夾的 allies/
    if (sourceSlash) {
        SDL_snprintf(candidates[2], 512, "%.*s/allies/%s",
                     (int)(sourceSlash - sourceFile), sourceFile, fileName); // 3. main.cpp 所在資料夾的 allies/
    } else {
        candidates[2][0] = '\0';
    }
    SDL_Log("Sprite search: base=%s cwd=%s source=%s", base, cwd ? cwd : "(unknown)", sourceFile);

    SDL_Surface* surf = nullptr;
    for (auto& path : candidates) {
        surf = SDL_LoadPNG(path);           // SDL 3.4 內建讀 PNG，不需要 SDL3_image
        if (surf) { SDL_Log("Loaded sprite: %s", path); break; }
    }
    if (!surf) {
        SDL_Log("Cannot load %s. Tried: %s, %s, %s. SDL error: %s",
                fileName, candidates[0], candidates[1], candidates[2], SDL_GetError());
        if (cwd) SDL_free(cwd);
        return nullptr;                     // 找不到圖：回傳 nullptr，角色會改畫色塊
    }
    if (cwd) SDL_free(cwd);

    // 原圖約 3000x2000，遠比畫面上需要的大。
    // 每次縮一半、直到接近目標高度：比一次縮 20 倍的畫質好很多（一次縮太多會有鋸齒雜點）
    while (surf->h > targetH * 2) {
        SDL_Surface* half = SDL_ScaleSurface(surf, surf->w / 2, surf->h / 2, SDL_SCALEMODE_LINEAR);
        SDL_DestroySurface(surf);
        if (!half) return nullptr;
        surf = half;
    }

    SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer, surf);
    SDL_DestroySurface(surf);               // 轉成貼圖後，記憶體裡那份就不需要了
    return tex;
}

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
    SDL_Texture* sprite = nullptr; // 目前只給我方 1、2 號用，之後可再擴充
};

// 召喚按鈕的設定
struct ButtonSlot {
    int cost;
    Uint64 cooldownMs;
    const char* image;   // allies/ 裡的檔名，nullptr = 用色塊顯示
};

struct AppState {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;

    float SCREEN_W = 1200.0f;   // 視窗模式的大小；實際大小由 updateLayout 更新
    float SCREEN_H = 800.0f;
    const float WORLD_W  = 2400.0f;
    const float WORLD_H  = 600.0f;

    SDL_FRect camera = {0, 0, 800, 600};
    float cameraSpeed = 500.0f;

    // ================= 可調整的數值 =================
    static const bool FULLSCREEN = true;   // false = 1200x800 視窗，用中斷點除錯時比較方便
    static const int BTN_COUNT = 9;        // 召喚按鈕的數量，2 ~ 9
    static_assert(BTN_COUNT >= 2 && BTN_COUNT <= 9, "BTN_COUNT must be 2 ~ 9");

    static const int SLOT_COUNT = 9;
    ButtonSlot buttonSlots[SLOT_COUNT] = {
        // 價錢, 冷卻(ms), 圖片
        { 10, 1500, "ally1.png" }, // 1
        { 15, 3000, "ally2.png" }, // 2
        { 40, 2500, nullptr     }, // 3
        { 30, 4500, nullptr     }, // 4
        { 10, 1500, "ally1.png" }, // 5（5~9 先複製 1、2 號，之後再改）
        { 15, 3000, "ally2.png" }, // 6
        { 10, 1500, "ally1.png" }, // 7
        { 15, 3000, "ally2.png" }, // 8
        { 10, 1500, "ally1.png" }, // 9
    };
    UnitSlot unitSlots[SLOT_COUNT] = {
        // kind, { maxHp, atk, canHitGnd, canHitSky, isAoE, triggerRange, windupMs, cooldownMs, speed, height }, allyColor, enemyColor, w, h, offset, length, projSpd, splash
        { UnitKind::Melee,  { 150, 35, true, false, false,  30.0f, 250,  600, 150.0f, gnd }, {255,  60,  60, 255}, {60, 180, 220, 255}, 40.f, 60.f, 0.0f, 35.0f,   0.0f,  0.0f }, // 1 近戰單點
        { UnitKind::Melee,  { 220, 45, true, false, true,   40.0f, 500, 1200, 110.0f, gnd }, {255,  60,  60, 255}, {60, 180, 220, 255}, 40.f, 60.f, 0.0f, 55.0f,   0.0f,  0.0f }, // 2 近戰範圍
        { UnitKind::Archer, {  80, 25, true, true,  false, 320.0f, 300,  800, 120.0f, gnd }, {255, 170,  60, 255}, {60, 180, 220, 255}, 40.f, 60.f, 0.0f,  0.0f, 450.0f,  0.0f }, // 3 遠戰單點
        { UnitKind::Archer, {  70, 50, true, true,  true,  380.0f, 600, 1500, 100.0f, gnd }, {200,  90, 255, 255}, {60, 180, 220, 255}, 40.f, 60.f, 0.0f,  0.0f, 320.0f, 65.0f }, // 4 遠戰範圍
        { UnitKind::Melee,  { 150, 35, true, false, false,  30.0f, 250,  600, 150.0f, gnd }, {255,  60,  60, 255}, {60, 180, 220, 255}, 40.f, 60.f, 0.0f, 35.0f,   0.0f,  0.0f }, // 5 複製 1
        { UnitKind::Melee,  { 220, 45, true, false, true,   40.0f, 500, 1200, 110.0f, gnd }, {255,  60,  60, 255}, {60, 180, 220, 255}, 40.f, 60.f, 0.0f, 55.0f,   0.0f,  0.0f }, // 6 複製 2
        { UnitKind::Melee,  { 150, 35, true, false, false,  30.0f, 250,  600, 150.0f, gnd }, {255,  60,  60, 255}, {60, 180, 220, 255}, 40.f, 60.f, 0.0f, 35.0f,   0.0f,  0.0f }, // 7 複製 1
        { UnitKind::Melee,  { 220, 45, true, false, true,   40.0f, 500, 1200, 110.0f, gnd }, {255,  60,  60, 255}, {60, 180, 220, 255}, 40.f, 60.f, 0.0f, 55.0f,   0.0f,  0.0f }, // 8 複製 2
        { UnitKind::Melee,  { 150, 35, true, false, false,  30.0f, 250,  600, 150.0f, gnd }, {255,  60,  60, 255}, {60, 180, 220, 255}, 40.f, 60.f, 0.0f, 35.0f,   0.0f,  0.0f }, // 9 複製 1
    };
    int upgradeAtk = 10;                        // 每升 1 級增加的攻擊力
    int upgradeHp  = 15;                        // 每升 1 級增加的血量
    Wallet wallet = Wallet(50, 1000, 10.0f);    // 開局金額、上限、每秒增加
    // ================================================

    GameUI ui = GameUI(buttonSlots, BTN_COUNT);

    // 第 i 個角色加上升級之後的數值（unitSlots 保持原始數值）
    STATS getUpgradedStats(int i) const {
        STATS st = unitSlots[i].stats;
        int bonus = ui.getLevel(i) - 1;
        st.atk   += upgradeAtk * bonus;
        st.maxHp += upgradeHp * bonus;
        return st;
    }

    SDL_FRect ground = {0, 500, WORLD_W+SCREEN_W, 100};
    vector<Unit*> ally;
    vector<Unit*> enemy;
    vector<Projectile*> allyProjectiles;
    vector<Projectile*> enemyProjectiles;

    Uint64 last = 0;
};

// 召喚第 slotIdx 個角色，數值會加上升級的加成
Unit* spawnAlly(AppState* state, int slotIdx) {
    const UnitSlot& slot = state->unitSlots[slotIdx];
    STATS stats = state->getUpgradedStats(slotIdx);

    Unit* u = nullptr;
    if (slot.kind == UnitKind::Melee) {
        u = new Melee(stats, true, slot.hitOffset, slot.hitLength);
    } else {
        u = new Archer(stats, true, slot.projSpeed, slot.splashRadius);
    }
    u->rect   = {50.0f, 440.0f, slot.w, slot.h};
    u->sprite = slot.sprite;
    u->color  = slot.allyColor;
    state->ally.push_back(u);
    return u;
}

// 依照目前的螢幕大小，重新計算攝影機和 UI 的位置（啟動時、畫面大小改變時呼叫）
void updateLayout(AppState* state) {
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(state->renderer, &w, &h);
    state->SCREEN_W = (float)w;
    state->SCREEN_H = (float)h;

    state->camera.w = state->SCREEN_W;
    state->camera.h = state->SCREEN_H - GameUI::HEIGHT;
    // 讓地板底部剛好貼齊 UI 上緣。螢幕越高，上方看到的天空越多，東西大小不變
    state->camera.y = state->WORLD_H - state->camera.h;
    state->ground.w = state->WORLD_W + state->SCREEN_W;

    state->ui.layout(state->SCREEN_W, state->SCREEN_H);
}

// ---------------------------- UIElement ----------------------------

void UIElement::drawBox(SDL_Renderer* renderer, SDL_Color fill, SDL_Color border) const {
    SDL_SetRenderDrawColor(renderer, fill.r, fill.g, fill.b, fill.a);
    SDL_RenderFillRect(renderer, &rect);
    SDL_SetRenderDrawColor(renderer, border.r, border.g, border.b, border.a);
    SDL_RenderRect(renderer, &rect);
}

void UIElement::drawText(SDL_Renderer* renderer, float x, float y, float scale,
                         SDL_Color color, const string& text, bool alignRight) {
    if (alignRight) x -= text.size() * SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE * scale;
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    // 內建字型不能選大小，所以先放大整個座標系再畫；座標也會被放大，要先除回來
    SDL_SetRenderScale(renderer, scale, scale);
    SDL_RenderDebugText(renderer, x / scale, y / scale, text.c_str());
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);   // 一定要還原，否則之後畫的東西都會變大
}

// ---------------------------- Button ----------------------------

bool Button::contains(float x, float y) const {
    SDL_FPoint p = {x, y};
    return SDL_PointInRectFloat(&p, &rect);
}

bool Button::isHovered() const {
    float mx, my;
    SDL_GetMouseState(&mx, &my);
    return contains(mx, my);
}

bool Button::isPressed(const SDL_Event* event) const {
    if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN)
        return event->button.button == SDL_BUTTON_LEFT && contains(event->button.x, event->button.y);
    if (event->type == SDL_EVENT_KEY_DOWN)
        return event->key.scancode == hotkey && !event->key.repeat;   // repeat：長按時系統重複送出的事件
    return false;
}

// ---------------------------- SummonButton ----------------------------

float SummonButton::cooldownProgress(Uint64 now) const {
    if (!used || cooldownMs == 0) return 1.0f;
    return min(1.0f, (float)(now - lastPress) / (float)cooldownMs);
}

void SummonButton::onPress(AppState* state) {
    Uint64 now = SDL_GetTicks();
    if (cooldownProgress(now) < 1.0f) return;
    if (!state->wallet.spend(state->buttonSlots[slot].cost)) return;   // 錢不夠，也不會進入冷卻
    lastPress = now;
    used = true;
    spawnAlly(state, slot);
}

void SummonButton::render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const {
    int cost        = state->buttonSlots[slot].cost;
    float progress  = cooldownProgress(now);
    bool ready      = progress >= 1.0f;
    bool affordable = state->wallet.canAfford(cost);
    bool usable     = ready && affordable;

    // 底色 + 由左往右填滿的冷卻進度條
    drawBox(renderer, {35, 45, 70, 255}, {35, 45, 70, 255});
    SDL_FRect bar = { rect.x, rect.y, rect.w * progress, rect.h };
    if (usable && isHovered()) SDL_SetRenderDrawColor(renderer, 100, 180, 255, 255);
    else if (usable)           SDL_SetRenderDrawColor(renderer, 50, 120, 220, 255);
    else                       SDL_SetRenderDrawColor(renderer, 60, 100, 160, 255);
    SDL_RenderFillRect(renderer, &bar);

    // 角色圖（右邊留空間給價錢），不能使用時變暗
    SDL_FRect iconArea = { rect.x + rect.w * 0.16f, rect.y + 8.0f, rect.w * 0.53f, rect.h - 16.0f };
    const UnitSlot& unit = state->unitSlots[slot];
    if (unit.sprite) {
        Uint8 c = usable ? 255 : 130;
        SDL_SetTextureColorMod(unit.sprite, c, c, c);
        drawTextureFit(renderer, unit.sprite, iconArea);
        SDL_SetTextureColorMod(unit.sprite, 255, 255, 255);   // 戰場上的角色用同一張貼圖，要還原
    } else {
        float k = usable ? 1.0f : 0.5f;
        SDL_FRect box = { iconArea.x + iconArea.w * 0.5f - 14.0f, rect.y + 20.0f, 28.0f, 44.0f };
        SDL_SetRenderDrawColor(renderer, (Uint8)(unit.allyColor.r * k), (Uint8)(unit.allyColor.g * k), (Uint8)(unit.allyColor.b * k), 255);
        SDL_RenderFillRect(renderer, &box);
    }

    // 左上：按鍵編號，右下：價錢，右上：剩餘秒數
    float right = rect.x + rect.w - 6.0f;
    drawText(renderer, rect.x + 6.0f, rect.y + 6.0f, 2.0f, WHITE, to_string(slot + 1));
    drawText(renderer, right, rect.y + rect.h - 22.0f, 2.0f, affordable ? WHITE : RED, "$" + to_string(cost), true);
    if (!ready) {
        char buf[16];
        SDL_snprintf(buf, sizeof(buf), "%.1f", (1.0f - progress) * cooldownMs / 1000.0f);   // 小數點後 1 位
        drawText(renderer, right, rect.y + 6.0f, 2.0f, WHITE, buf, true);
    }

    if (usable) SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    else        SDL_SetRenderDrawColor(renderer, 80, 90, 110, 255);
    SDL_RenderRect(renderer, &rect);
}

// ---------------------------- UpgradeButton ----------------------------

void UpgradeButton::render(SDL_Renderer* renderer, const AppState*, Uint64) const {
    SDL_Color green = isHovered() ? SDL_Color{60, 190, 90, 255} : SDL_Color{30, 140, 60, 255};
    drawBox(renderer, green, green);
    float scale = rect.w >= 140.0f ? 2.0f : 1.0f;   // 按鈕被壓縮時改用小字
    float y = rect.y + (rect.h - 8.0f * scale) * 0.5f;
    drawText(renderer, rect.x + 6.0f, y, scale, WHITE, string(1, "QWERTYUIO"[slot]) + " UP");
    drawText(renderer, rect.x + rect.w - 6.0f, y, scale, WHITE, "L" + to_string(level), true);
}

// ---------------------------- MoneyPanel / InfoPanel ----------------------------

void MoneyPanel::render(SDL_Renderer* renderer, const AppState* state, Uint64) const {
    drawBox(renderer, {0, 0, 0, 255}, {90, 200, 200, 255});
    float right = rect.x + rect.w - 12.0f;
    drawText(renderer, right, rect.y + 14.0f, 4.0f, WHITE, "$" + to_string(state->wallet.getMoney()), true);
    drawText(renderer, right, rect.y + 56.0f, 2.0f, {170, 170, 170, 255}, "/" + to_string(state->wallet.getMax()), true);
}

void InfoPanel::render(SDL_Renderer* renderer, const AppState* state, Uint64) const {
    int slot = state->ui.hoveredSlot();
    if (slot < 0) return;   // 滑鼠不在角色按鈕上 → 不顯示
    drawBox(renderer, {0, 0, 0, 255}, WHITE);

    // ★ 數值欄位的內容寫在這裡，座標從 rect.x、rect.y 開始加。範例：
    // STATS st = state->getUpgradedStats(slot);
    // drawText(renderer, rect.x + 20.0f,  rect.y + 36.0f, 2.0f, WHITE, "HP: " + to_string(st.maxHp));
    // drawText(renderer, rect.x + 220.0f, rect.y + 36.0f, 2.0f, WHITE, "ATK: " + to_string(st.atk));
}

// ---------------------------- Wallet ----------------------------

bool Wallet::spend(int cost) {
    if (!canAfford(cost)) return false;
    money -= cost;
    return true;
}

// ---------------------------- GameUI ----------------------------

GameUI::GameUI(const ButtonSlot* slots, int count) {
    const SDL_Scancode upgradeKeys[] = {
        SDL_SCANCODE_Q, SDL_SCANCODE_W, SDL_SCANCODE_E, SDL_SCANCODE_R, SDL_SCANCODE_T,
        SDL_SCANCODE_Y, SDL_SCANCODE_U, SDL_SCANCODE_I, SDL_SCANCODE_O
    };
    for (int i = 0; i < count; i++) {
        // SDL_SCANCODE_1 ~ 9 的值是連續的，所以可以直接加 i
        summonBtns.push_back(new SummonButton(i, (SDL_Scancode)(SDL_SCANCODE_1 + i), slots[i].cooldownMs));
        upgradeBtns.push_back(new UpgradeButton(i, upgradeKeys[i]));
        buttons.push_back(summonBtns[i]);
        buttons.push_back(upgradeBtns[i]);
    }
    moneyPanel = new MoneyPanel();
    infoPanel  = new InfoPanel();

    for (Button* b : buttons) elements.push_back(b);
    elements.push_back(moneyPanel);
    elements.push_back(infoPanel);   // 最後畫，才能蓋住升級按鈕
}

GameUI::~GameUI() {
    for (UIElement* e : elements) delete e;   // 解構子是 virtual，會呼叫到正確的衍生類別
}

void GameUI::layout(float screenW, float screenH) {
    const float GAP = 15.0f, MONEY_W = 190.0f, BTN_H = 84.0f;
    int count = (int)summonBtns.size();
    background = { 0, screenH - HEIGHT, screenW, HEIGHT };
    float top = background.y + 10.0f;

    // 左右各保留一個金錢欄位的寬度，按鈕置中後才不會重疊；放不下時按鈕會變窄
    float available = screenW - 2.0f * (MONEY_W + GAP * 2.0f);
    float btnW   = min(150.0f, (available - GAP * (count - 1)) / count);
    float totalW = btnW * count + GAP * (count - 1);
    float startX = (screenW - totalW) * 0.5f;

    for (int i = 0; i < count; i++) {
        float x = startX + i * (btnW + GAP);
        summonBtns[i]->setRect({ x, top, btnW, BTN_H });
        upgradeBtns[i]->setRect({ x, top + 96.0f, btnW, 36.0f });
    }
    moneyPanel->setRect({ screenW - MONEY_W - GAP, top, MONEY_W, BTN_H });

    float infoW = max(totalW, 810.0f);
    infoPanel->setRect({ (screenW - infoW) * 0.5f, top + 92.0f, infoW, 90.0f });
}

void GameUI::handleEvent(AppState* state, const SDL_Event* event) {
    for (Button* b : buttons) {
        if (b->isPressed(event)) b->onPress(state);
    }
}

void GameUI::render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const {
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderFillRect(renderer, &background);
    for (const UIElement* e : elements) e->render(renderer, state, now);
}

int GameUI::hoveredSlot() const {
    for (const SummonButton* b : summonBtns) {
        if (b->isHovered()) return b->getSlot();
    }
    return -1;
}

// Initialization
SDL_AppResult SDL_AppInit(void** appstate, int argc, char** argv) {
    if (!SDL_Init(SDL_INIT_VIDEO))
        return SDL_APP_FAILURE;

    auto* state = new AppState();
    *appstate = state;

    if (!SDL_CreateWindowAndRenderer("Summon & Scroll Camera", (int)state->SCREEN_W, (int)state->SCREEN_H, AppState::FULLSCREEN ? SDL_WINDOW_FULLSCREEN : 0, &state->window, &state->renderer)) {
        return SDL_APP_FAILURE;
    }
    SDL_SetRenderDrawBlendMode(state->renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderVSync(state->renderer, 1);
    state->last = SDL_GetTicks();

    for (int i = 0; i < AppState::BTN_COUNT; i++) {
        if (state->buttonSlots[i].image)
            state->unitSlots[i].sprite = loadSprite(state->renderer, state->buttonSlots[i].image);
    }
    updateLayout(state);

    return SDL_APP_CONTINUE;
}

// Event
SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event) {
    auto* state = static_cast<AppState*>(appstate);

    if (event->type == SDL_EVENT_QUIT)
        return SDL_APP_SUCCESS;

    // 全螢幕沒有關閉按鈕，用 ESC 離開
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.scancode == SDL_SCANCODE_ESCAPE)
        return SDL_APP_SUCCESS;
    if (event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
        updateLayout(state);

    state->ui.handleEvent(state, event);

    // 【修正 3】空白鍵召喚敵方單位，速度填正數 140.0f (方向由 isGood=false 控制)
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.scancode == SDL_SCANCODE_SPACE && !event->key.repeat) {
        STATS st = {140, 20, true, false, false, 30.0f, 250, 700, 140.0f, gnd};
        Unit* newUnit1 = new Melee(st, false, 0.0f, 35.0f);
        newUnit1->rect = {2600.0f, 440.0f, 40.0f, 60.0f};
        state->enemy.push_back(newUnit1);
    }
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.scancode == SDL_SCANCODE_M && !event->key.repeat) {
        STATS st = {1400, 20, true, false, false, 30.0f, 250, 700, 140.0f, gnd};
        Unit* newUnit1 = new Melee(st, false, 0.0f, 35.0f);
        newUnit1->rect = {2600.0f, 440.0f, 40.0f, 60.0f};
        state->enemy.push_back(newUnit1);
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
    state->camera.x = SDL_clamp(state->camera.x, 0.0f, max(0.0f, state->WORLD_W - state->camera.w));

    state->wallet.update(dt);

    // 【修正 4】改為呼叫新版的單位狀態機與投射物更新
    updateUnits(state->ally, state->enemy, state->allyProjectiles, dt, now);
    updateUnits(state->enemy, state->ally, state->enemyProjectiles, dt, now);

    updateProjectiles(state->allyProjectiles, state->enemy, dt, now);
    updateProjectiles(state->enemyProjectiles, state->ally, dt, now);

    // 【修正 5】統一清除死亡單位、超出地圖邊界單位與過期子彈（記得 delete 避免記憶體洩漏）
    state->ally.erase(
        std::remove_if(state->ally.begin(), state->ally.end(),
            [state](Unit* u) {
                if (u->isDead() || u->rect.x > state->WORLD_W) { delete u; return true; }
                return false;
            }),
        state->ally.end()
    );

    state->enemy.erase(
        std::remove_if(state->enemy.begin(), state->enemy.end(),
            [](Unit* u) {
                if (u->isDead() || (u->rect.x + u->rect.w) < 0.0f) { delete u; return true; }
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

    // 【修正 6】呼叫 renderUnit 繪製雙方單位 (含血條、閃白與揮砍框)
    for (const auto& u : state->ally) {
        renderUnit(renderer, u, state->camera, now, u->color);
    }
    for (const auto& u : state->enemy) {
        renderUnit(renderer, u, state->camera, now, {60, 180, 220, 255});
    }

    // 【修正 6】繪製飛行中的投射物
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

    state->ui.render(renderer, state, now);

    SDL_RenderPresent(renderer);
    return SDL_APP_CONTINUE;
}

// Cleanup
void SDL_AppQuit(void* appstate, SDL_AppResult result) {
    auto* state = static_cast<AppState*>(appstate);
    if (state) {
        // 釋放場上剩下的單位與投射物
        for (auto* u : state->ally)             delete u;
        for (auto* u : state->enemy)            delete u;
        for (auto* p : state->allyProjectiles)  delete p;
        for (auto* p : state->enemyProjectiles) delete p;
        // 貼圖屬於 renderer，要在 renderer 之前釋放
        for (auto& slot : state->unitSlots) {
            if (slot.sprite) SDL_DestroyTexture(slot.sprite);
        }
        if (state->renderer) SDL_DestroyRenderer(state->renderer);
        if (state->window)   SDL_DestroyWindow(state->window);
        delete state;
    }
}
