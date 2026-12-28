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

// 全域唯一 ID 產生器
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
// 介面的 class 關係（來自 button 分支）
//
//   UIElement（抽象）─┬─ Button（抽象）─┬─ SummonButton   召喚角色、冷卻、扣錢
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
    static constexpr float HEIGHT = 220.0f;   // 下方 UI 的高度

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

// =====================================================================
// 單位、投射物、塔（主幹：SDL_TowerDef）
// =====================================================================
enum Height {
    sky, gnd, both
};

bool canHitHeight(Height targetHeight, bool canHitGnd, bool canHitSky) {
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
    Uint64 windupMs;           // 前搖時間 (ms)，時間到才真正出手
    Uint64 cooldownMs;         // 冷卻時間 (ms)，時間到才進行下一輪判定
    float speed;               // 移動速度 (統一填正數，方向由 isGood 決定)
    Height height = gnd;
};

struct Projectile {
    uint64_t id;
    SDL_FRect rect;
    bool isGood;
    int atk;
    float vx = 0.0f;
    float vy = 0.0f;
    float angle = 0.0f;          // 飛行方向角度（弧度），之後換貼圖可直接用來旋轉
    Uint64 spawnTime = 0;        // 生成時間 (ms)，預留給飛行特效／動畫使用
    float traveled = 0.0f;
    float splashRadius;
    float maxDistance;
    bool isAoE;
    bool isPiercing = false;     // true = 貫穿（如橫向衝擊波），打中後繼續前進
    bool canHitGnd;
    bool canHitSky;
    bool expired = false;
    vector<uint64_t> hitIds;     // 貫穿投射物記錄已命中的單位 ID，避免每幀重複扣血
    bool isDealAvgDmg=false;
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
    float centerY() const { return rect.y + rect.h * 0.5f; }
    virtual void onStartWindup(const vector<Unit*>& targets) {}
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
    virtual bool isTower() const {return false;}
    virtual bool canHitTower()const {return true;}
};

int applyDamageZone(float zoneLeft, float zoneRight, float refX, int atk, bool isAoE, bool canHitGnd, bool canHitSky, vector<Unit*>& targets, Uint64 now,bool DealAvgDmg,bool canHitTower);
SDL_FRect worldToScreen(const SDL_FRect& worldRect, const SDL_FRect& camera);

class Melee : public Unit {
public:
    float hitOffset;
    float hitLength;
    Melee(STATS st, bool isG, float offset = 0.0f, float length = 1000.0f)
        : Unit(st, isG), hitOffset(offset), hitLength(length) {}

    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override {
        const STATS& st = basic_stats;
        attackEffectUntil = now + 120;
        float zoneLeft  = isGood ? (frontX() + hitOffset) : (frontX() - hitOffset - hitLength);
        float zoneRight = zoneLeft + hitLength;
        applyDamageZone(zoneLeft, zoneRight, frontX(), st.atk, st.isAoE, st.canHitGnd, st.canHitSky, targets, now,false,true);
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
        p->isDealAvgDmg=false;
        projectiles.push_back(p);
    }
};
class Giant :public Unit{
public:
    float hitOffset;
    float hitLength;
    Giant(STATS st, bool isG, float offset = 0.0f, float length = 1000.0f)
        : Unit(st, isG), hitOffset(offset), hitLength(length) {}
    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override
    {
        const STATS& st = basic_stats;
        attackEffectUntil = now + 120;
        float L_Z = isGood? frontX()+hitOffset:frontX()-hitLength-hitOffset;
        float R_Z = isGood ? frontX()+hitOffset+hitLength: frontX()-hitLength;
        applyDamageZone(L_Z, R_Z, frontX(), st.atk, st.isAoE, st.canHitGnd, st.canHitSky, targets, now,true,true);
        
    }
    void renderAttackEffect(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const override {
        if (now >= attackEffectUntil) return;
        float zoneLeft = isGood?  (frontX() + hitOffset)  : (frontX() - hitOffset - hitLength);
        SDL_FRect slashWorld = { zoneLeft, rect.y + 10.0f, hitLength, 200 };
        SDL_FRect slashScreen = worldToScreen(slashWorld, camera);
        SDL_SetRenderDrawColor(renderer, 255, 230, 80, 200);
        SDL_RenderFillRect(renderer, &slashScreen);
        
    }
    
};

// 發射橫向貫穿衝擊波的角色（同時依 canHitGnd / canHitSky 傷害空中與地面）
class ShockwaveUnit : public Unit {
public:
    float waveSpeed;
    float waveMaxDist;
    float waveTopY;
    float waveHeight;

    ShockwaveUnit(STATS st, bool isG, float spd, float maxDist, float topY, float height)
        : Unit(st, isG), waveSpeed(spd), waveMaxDist(maxDist), waveTopY(topY), waveHeight(height) {}

    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override {
        attackEffectUntil = now + 120;

        float waveW = 24.0f;
        float startX = isGood ? frontX() : (frontX() - waveW);

        Projectile* p = new Projectile();
        p->id = generateId();
        p->isGood = isGood;
        p->rect = { startX, waveTopY, waveW, waveHeight };
        p->atk = basic_stats.atk;
        p->vx = isGood ? waveSpeed : -waveSpeed;
        p->vy = 0.0f;
        p->angle = std::atan2(p->vy, p->vx);
        p->spawnTime = now;
        p->maxDistance = waveMaxDist;
        p->splashRadius = 0.0f;
        p->isAoE = true;
        p->isPiercing = true;
        p->canHitGnd = basic_stats.canHitGnd;
        p->canHitSky = basic_stats.canHitSky;
        p->isDealAvgDmg=true;
        projectiles.push_back(p);
    }
};
class Superlaser : public Unit{
public:
    const float strikeWidth = 2400.0f;
    Superlaser(STATS st, bool isG):Unit(st, isG){}
    bool canHitTower() const override {return false;}
    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override
    {
        const STATS& st = basic_stats;
        attackEffectUntil = now + 120;
        float L_Z = 0;
        float R_Z = frontX();
        applyDamageZone(L_Z, R_Z, frontX(), st.atk, true,true,false, targets, now,true,false);
    }
    void renderAttackEffect(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const override {
        if (now >= attackEffectUntil) return;
        
        SDL_FRect slashWorld = { 0, rect.y + 10.0f, rect.x, 20 };
        SDL_FRect slashScreen = worldToScreen(slashWorld, camera);
        SDL_SetRenderDrawColor(renderer, 255, 230, 80, 200);
        SDL_RenderFillRect(renderer, &slashScreen);
        
    }
    
};
// 從天上召喚閃電：蓄力時瞄準射程內最近的敵人，對空中（sky）與地面（gnd）造成範圍傷害
class LightningUnit : public Unit {
public:
    float strikeOffset;   // 備用偏移量（無鎖定目標時使用）
    float strikeWidth;    // 閃電區間的 X 寬度
    float strikeBottomY;  // 地面上緣 Y（地板位置）

    float lockedStrikeLeft = 0.0f;
    bool hasLockedTarget = false;
    float lastStrikeLeft = 0.0f;  // 記錄上次落雷位置，供特效繪製使用

    LightningUnit(STATS st, bool isG, float offset, float width, float bottomY)
        : Unit(st, isG), strikeOffset(offset), strikeWidth(width), strikeBottomY(bottomY) {}

    float getZoneLeft() const {
        if (hasLockedTarget) return lockedStrikeLeft;
        return isGood ? (frontX() + strikeOffset)
                      : (frontX() - strikeOffset - strikeWidth);
    }

    void onStartWindup(const vector<Unit*>& targets) override {
        const Unit* chosen = nullptr;
        float bestDist = 0.0f;
        for (const auto& t : targets) {
            if (t->isDead() || !canTargetHeight(t->basic_stats.height)) continue;
            float dist = isGood ? (t->frontX() - frontX()) : (frontX() - t->frontX());
            bool inFrontOfBack = isGood ? (t->rect.x + t->rect.w > rect.x)
                                        : (t->rect.x < rect.x + rect.w);
            if (!inFrontOfBack || dist > basic_stats.triggerRange) continue;
            if (!chosen || dist < bestDist) {
                chosen = t;
                bestDist = dist;
            }
        }
        if (chosen) {
            lockedStrikeLeft = chosen->centerX() - strikeWidth * 0.5f;
            hasLockedTarget = true;
        } else {
            hasLockedTarget = false;
        }
    }

    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override {
        const STATS& st = basic_stats;
        attackEffectUntil = now + 220;

        float zoneLeft  = getZoneLeft();
        float zoneRight = zoneLeft + strikeWidth;
        lastStrikeLeft  = zoneLeft;
        hasLockedTarget = false;

        float zoneCenter = zoneLeft + strikeWidth * 0.5f;
        applyDamageZone(zoneLeft, zoneRight, zoneCenter, st.atk, st.isAoE, st.canHitGnd, st.canHitSky, targets, now,true,true);
    }

    void renderAttackEffect(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const override {
        // 蓄力前搖時在目標區域畫出地面預警線
        if (state == UnitState::Windup) {
            float zoneLeft = getZoneLeft();
            SDL_FRect warnWorld = { zoneLeft, strikeBottomY - 6.0f, strikeWidth, 6.0f };
            SDL_FRect warnScreen = worldToScreen(warnWorld, camera);
            SDL_SetRenderDrawColor(renderer, 255, 240, 100, 180);
            SDL_RenderFillRect(renderer, &warnScreen);
        }

        // 出手時從天頂 (y = 0) 劈到地板 (strikeBottomY)
        if (now < attackEffectUntil) {
            SDL_FRect pillarWorld = { lastStrikeLeft, 0.0f, strikeWidth, strikeBottomY };
            SDL_FRect pillarScreen = worldToScreen(pillarWorld, camera);
            SDL_SetRenderDrawColor(renderer, 255, 245, 130, 110);
            SDL_RenderFillRect(renderer, &pillarScreen);

            // 中央較亮的閃電光柱核心
            float coreW = strikeWidth * 0.28f;
            SDL_FRect coreWorld = { lastStrikeLeft + (strikeWidth - coreW) * 0.5f, 0.0f, coreW, strikeBottomY };
            SDL_FRect coreScreen = worldToScreen(coreWorld, camera);
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 230);
            SDL_RenderFillRect(renderer, &coreScreen);
        }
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
    bool isTower() const override {return true;}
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

int applyDamageZone(float zoneLeft, float zoneRight, float refX, int atk, bool isAoE, bool canHitGnd, bool canHitSky, vector<Unit*>& targets, Uint64 now,bool DealAvgDmg,bool isHardHitTower ) {
    vector<TargetCandidate> candidates;

    for (auto& t : targets) {
        if (t->isDead()) continue;
        if (!canHitHeight(t->basic_stats.height, canHitGnd, canHitSky)) continue;
        
        float tLeft = t->rect.x;
        float tRight = t->rect.x + t->rect.w;
        if (zoneLeft <= tRight && zoneRight >= tLeft) {
            float dist = abs(t->frontX() - refX);
            candidates.push_back({t, dist});
        }
    }

    if (candidates.empty()) return 0;

    if (isAoE) {
        double d=0;
        if(DealAvgDmg){
            d=atk/candidates.size();
        }else{
            d=atk;
        }
        for (auto& c : candidates) {
            if(c.unit->isTower()&&(!isHardHitTower))c.unit->takeDamage(d*0.1, now);
            else c.unit->takeDamage(d, now);
            
        }
        return static_cast<int>(candidates.size());
    }

    float minDist = candidates[0].dist;
    for (const auto& c : candidates) {
        if (c.dist < minDist) minDist = c.dist;
    }

    vector<Unit*> closestGroup;
    for (const auto& c : candidates) {
        if (abs(c.dist - minDist) <= 0.001f) {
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
//        if(t->isTower()&&(!u->canHitTower()))       continue;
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
                    u->onStartWindup(targets);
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
                        u->onStartWindup(targets);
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

        if (p->isPiercing) {
            for (auto* t : targets) {
                if (t->isDead()) continue;
                if (!canHitHeight(t->basic_stats.height, p->canHitGnd, p->canHitSky)) continue;
                if (find(p->hitIds.begin(), p->hitIds.end(), t->id) != p->hitIds.end()) continue;

                if (SDL_HasRectIntersectionFloat(&p->rect, &t->rect)) {
                    t->takeDamage(p->atk, now);
                    p->hitIds.push_back(t->id);
                }
            }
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

            applyDamageZone(zoneLeft, zoneRight, impactX, p->atk, p->isAoE, p->canHitGnd, p->canHitSky, targets, now,false,true);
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
    float topY = unitScreen.y;   // 角色畫面最上緣，血條畫在它上面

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

// =====================================================================
// 載入 PNG → 縮小 → 轉成貼圖 (SDL_Texture)
// =====================================================================
SDL_Texture* loadSprite(SDL_Renderer* renderer, const char* fileName, int targetH = 128) {
    const char* base = SDL_GetBasePath();
    if (!base) base = "";
    char candidates[3][512];
    char* cwd = SDL_GetCurrentDirectory();
    const char* sourceFile = __FILE__;
    const char* lastSlash     = strrchr(sourceFile, '/');
    const char* lastBackslash = strrchr(sourceFile, '\\');
    const char* sourceSlash   = lastSlash;
    if (lastBackslash && (!sourceSlash || lastBackslash > sourceSlash)) sourceSlash = lastBackslash;
    SDL_snprintf(candidates[0], 512, "%sallies/%s", base, fileName);
    SDL_snprintf(candidates[1], 512, "allies/%s", fileName);
    if (sourceSlash) {
        SDL_snprintf(candidates[2], 512, "%.*s/allies/%s",
                     (int)(sourceSlash - sourceFile), sourceFile, fileName);
    } else {
        candidates[2][0] = '\0';
    }
    SDL_Log("Sprite search: base=%s cwd=%s source=%s", base, cwd ? cwd : "(unknown)", sourceFile);

    SDL_Surface* surf = nullptr;
    for (auto& path : candidates) {
        surf = SDL_LoadPNG(path);
        if (surf) { SDL_Log("Loaded sprite: %s", path); break; }
    }
    if (!surf) {
        SDL_Log("Cannot load %s. Tried: %s, %s, %s. SDL error: %s",
                fileName, candidates[0], candidates[1], candidates[2], SDL_GetError());
        if (cwd) SDL_free(cwd);
        return nullptr;
    }
    if (cwd) SDL_free(cwd);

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
// 資料定義表：UnitSlot（統一我方與敵方）、ButtonSlot、TowerSlot
// =====================================================================
enum class UnitKind {
    Melee,
    Archer,
    Shockwave,
    Lightning,
    Giant,
    Superlaser
};

struct UnitSlot {
    UnitKind kind;
    STATS stats;
    SDL_Color allyColor;
    SDL_Color enemyColor;
    float w = 40.0f;
    float h = 60.0f;
    float hitOffset = 0.0f;     // Melee / Lightning 用
    float hitLength = 35.0f;    // Melee / Lightning 用
    float projSpeed = 450.0f;   // Archer / Shockwave 用
    float splashRadius = 0.0f;  // Archer 用
    SDL_Texture* sprite = nullptr;
};

// 召喚按鈕的設定
struct ButtonSlot {
    int cost;
    Uint64 cooldownMs;
    const char* image;   // allies/ 裡的檔名，nullptr = 用色塊顯示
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

    // 所有座標都以「高 1080」的畫面來設計，SDL 會自動縮放到實際的螢幕大小
    float SCREEN_W = 1920.0f;         // 依照螢幕的長寬比，由 updateLayout 更新
    const float SCREEN_H = 1080.0f;
    const float WORLD_W  = 4300.0f;
    const float WORLD_H  = 600.0f;
    const float gnd_y    = 440.0f;
    const float sky_y    = 260.0f;

    SDL_FRect camera = {0, 0, 800, 600};
    float cameraSpeed = 500.0f;

    // ================= 可調整的數值 =================
    static const bool FULLSCREEN = true;   // false = 1200x675 視窗，用中斷點除錯時比較方便
    float worldZoom = 2.0f;                // 戰場的放大倍數（不影響下方 UI）
    float groundVisible = 40.0f;           // UI 上方露出多少地板（放大前的高度）
    static const int BTN_COUNT = 10;       // 召喚按鈕的數量（1~9, 0）
    static_assert(BTN_COUNT >= 2 && BTN_COUNT <= 10, "BTN_COUNT must be 2 ~ 10");

    // ---- 統一的單位定義表：我方（1~9, 0）與敵方（z x c v b n m , . /）共用 ----
    static const int SLOT_COUNT = 14;
    UnitSlot unitSlots[SLOT_COUNT] = {
        // kind, { maxHp, atk, canHitGnd, canHitSky, isAoE, triggerRange, windupMs, cooldownMs, speed, height },        allyColor,          enemyColor,         w,    h,    offset, length, projSpd, splash
        { UnitKind::Melee,     {  150, 35, true,  false, false,  30.0f, 250,  600, 150.0f, gnd  }, {255,  60,  60, 255}, { 60, 180, 220, 255}, 40.f, 60.f,   0.0f,  35.0f,   0.0f,  0.0f }, // 0 (1 / z): Melee gnd notAOE canHITgnd
        { UnitKind::Archer,    {   80, 25, true,  false, false, 320.0f, 300,  800, 120.0f, gnd  }, {255, 170,  60, 255}, { 90, 210, 230, 255}, 40.f, 60.f,   0.0f,   0.0f, 650.0f,  0.0f }, // 1 (2 / x): Archer gnd notAOE canHITgnd
        { UnitKind::Archer,    {   80, 25, true,  true,  false, 320.0f, 300,  800, 120.0f, sky  }, {160, 255, 140, 255}, {255, 190,  90, 255}, 40.f, 60.f,   0.0f,   0.0f, 650.0f,  0.0f }, // 2 (3 / c): Archer sky notAOE canHITgnd canHITsky
        { UnitKind::Archer,    {   70, 50, true,  true, true,  380.0f, 600, 1500, 100.0f, gnd  }, {200,  90, 255, 255}, {140, 120, 255, 255}, 40.f, 60.f,   0.0f,   0.0f, 650.0f, 65.0f }, // 3 (4 / v): Archer gnd isAOE canHITgnd
        { UnitKind::Melee,     {  150, 35, true,  false, false,  30.0f, 250,  600, 150.0f, gnd  }, {220,  90,  90, 255}, { 80, 160, 210, 255}, 40.f, 60.f,   0.0f,  35.0f,   0.0f,  0.0f }, // 4 (5 / b): Melee gnd notAOE canHITgnd
        { UnitKind::Lightning, { 1000, 65, true,  true,  true,  420.0f, 700, 2000, 100.0f, sky  }, {255, 230,  80, 255}, {220, 140, 255, 255}, 40.f, 60.f, 300.0f, 120.0f,   0.0f,  0.0f }, // 5 (6 / n): Lightning sky AOE canHITgnd canHITsky
        { UnitKind::Melee,     {  220, 45, true,  false, true,   40.0f, 500, 1200, 110.0f, gnd  }, {255,  60, 110, 255}, { 60, 150, 200, 255}, 40.f, 60.f,   0.0f,  55.0f,   0.0f,  0.0f }, // 6 (7 / m): Melee gnd isAOE canHITgnd
        { UnitKind::Melee,     {  150, 35, true,  true,  false,  35.0f, 250,  600, 150.0f, both }, {100, 220, 255, 255}, {255, 130, 180, 255}, 40.f, 150.f,   0.0f,  40.0f,   0.0f,  0.0f }, // 7 (8 / ,): Melee both notAOE canHITgnd canHITsky
        { UnitKind::Melee,     {  150, 35, true,  false, false,  30.0f, 250,  600, 150.0f, gnd  }, {230, 120,  80, 255}, { 90, 190, 210, 255}, 40.f, 60.f,   0.0f,  35.0f,   0.0f,  0.0f }, // 8 (9 / .): Melee gnd notAOE canHITgnd
        { UnitKind::Shockwave, {   90, 55, true,  true,  true,  360.0f, 550, 1800, 100.0f, sky  }, { 80, 220, 255, 255}, {255,  90, 150, 255}, 40.f, 60.f,   0.0f,   0.0f, 420.0f,  0.0f }, // 9 (0 / /): Shockwave sky AOE canHITgnd canHITsky
        { UnitKind::Giant,  {  1500, 100, true,  true, true,  20.0f, 350,  600, 150.0f, both  }, {255,  60,  60, 255}, { 60, 180, 220, 255}, 40.f, 250.f,   0.0f,  35.0f,   0.0f,  0.0f },
        { UnitKind::Superlaser,  {  100, 100, true,  false, true,  700, 350,  600, 150.0f, both  }, {255,  60,  60, 255}, { 60, 180, 220, 255}, 40.f, 60.f,   0.0f,  35.0f,   0.0f,  0.0f },
        { UnitKind::Melee,     {  150, 35, true,  false, false,  30.0f, 250,  600, 150.0f, gnd  }, {255,  60,  60, 255}, { 60, 180, 220, 255}, 40.f, 60.f,   0.0f,  35.0f,   0.0f,  0.0f },
        { UnitKind::Archer,    {   80, 25, true,  true,  false, 320.0f, 300,  800, 120.0f, sky  }, {160, 255, 140, 255}, {255, 190,  90, 255}, 40.f, 60.f,   0.0f,   0.0f, 650.0f,  0.0f }
        // kind, { maxHp, atk, canHitGnd, canHitSky, isAoE, triggerRange, windupMs, cooldownMs, speed, height },        allyColor,          enemyColor,         w,    h,    offset, length, projSpd, splash
    };

    // ---- 召喚按鈕：第 i 列對應 unitSlots 的第 i 個角色（錢統一 20 塊，僅 1、2 使用圖片） ----
    ButtonSlot buttonSlots[SLOT_COUNT] = {
        // 價錢, 冷卻(ms), 圖片
        { 20, 1500, "ally1.png" }, // 1: Melee gnd notAOE canHITgnd
        { 20, 2500, "ally2.png" }, // 2: Archer gnd notAOE canHITgnd
        { 20, 2500, nullptr     }, // 3: Archer sky notAOE canHITgnd canHITsky
        { 20, 4500, nullptr     }, // 4: Archer gnd isAOE canHITgnd
        { 20, 1500, nullptr     }, // 5: Melee gnd notAOE canHITgnd
        { 20, 4500, nullptr     }, // 6: Lightning sky AOE canHITgnd canHITsky
        { 20, 3000, nullptr     }, // 7: Melee gnd isAOE canHITgnd
        { 20, 2000, nullptr     }, // 8: Melee both notAOE canHITgnd canHITsky
        { 20, 1500, nullptr     }, // 9: Melee gnd notAOE canHITgnd
        { 20, 4000, nullptr     }, // 0: Shockwave sky AOE canHITgnd canHITsky
    };

    // ---- 塔的定義表：我方與敵方共用同一個 class Tower（靠 isGood 區分） ----
    static const int TOWER_SLOT_COUNT = 2;
    TowerSlot towerSlots[TOWER_SLOT_COUNT] = {
        // { maxHp, atk, canHitGnd, canHitSky, isAoE, triggerRange, windupMs, cooldownMs, speed, height }, allyColor,          enemyColor,         w,    h,     capturable
        { {  600, 0, false, false, false, 0.0f, 0, 0, 0.0f, both }, { 80, 160, 255, 255}, {200,  70,  70, 255}, 70.f, 150.f, true  }, // 0: 小塔（前哨塔，可佔領）
        { { 1200, 0, false, false, false, 0.0f, 0, 0, 0.0f, both }, { 50, 120, 230, 255}, {170,  40,  40, 255}, 90.f, 190.f, false }, // 1: 主塔（基地塔，不可佔領）
    };

    int upgradeAtk = 10;                        // 每升 1 級增加的攻擊力
    int upgradeHp  = 15;                        // 每升 1 級增加的血量
    Wallet wallet = Wallet(50, 1000, 25.0f);    // 開局金額、上限、每秒增加
    // ================================================

    GameUI ui = GameUI(buttonSlots, BTN_COUNT);

    // 第 i 個角色加上升級之後的數值（unitSlots 保持原始數值）
    STATS getUpgradedStats(int i) const {
        STATS st = unitSlots[i].stats;
        if (i >= BTN_COUNT) return st;   // 沒有對應的升級按鈕
        int bonus = ui.getLevel(i) - 1;
        st.atk   += upgradeAtk * bonus;
        st.maxHp += upgradeHp * bonus;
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
            frontTower = tower; // 我方越往右越靠近敵方
        } else if (!isGood && tower->centerX() < frontTower->centerX()) {
            frontTower = tower; // 敵方越往左越靠近我方
        }
    }

    if (frontTower) {
        return isGood ?  (frontTower->centerX() + unitW):  (frontTower->centerX() - unitW ) ;
        
    }
    return isGood ? 40.0f : 4190.0f;
}

// 統一的召喚函式：我方角色自動套用升級加成，並從最前線存活的塔出生
Unit* spawnUnit(AppState* state, int slotIdx, bool isGood) {
    if (slotIdx < 0 || slotIdx >= AppState::SLOT_COUNT) return nullptr;
    const UnitSlot& slot = state->unitSlots[slotIdx];
    STATS st = isGood ? state->getUpgradedStats(slotIdx) : slot.stats;
        
    Unit* u = nullptr;
    if (slot.kind == UnitKind::Melee) {
        u = new Melee(st, isGood, slot.hitOffset, slot.hitLength);
    } else if (slot.kind == UnitKind::Archer) {u = new Archer(st, isGood, slot.projSpeed, slot.splashRadius);}
    else if (slot.kind == UnitKind::Shockwave) {
        float waveTop = state->sky_y - 40.0f;
        float waveH   = state->ground.y - waveTop;
        u = new ShockwaveUnit(st, isGood, slot.projSpeed, st.triggerRange + 160.0f, waveTop, waveH);
    }
    else if(slot.kind == UnitKind::Lightning)
    {u = new LightningUnit(st, isGood, slot.hitOffset, slot.hitLength, state->ground.y);}
    else if(slot.kind == UnitKind::Giant){
        u = new Giant(st, isGood, slot.hitOffset, slot.hitLength);
    }
    else if(slot.kind == UnitKind::Superlaser){
        u = new Superlaser(st, isGood);
    }

    float spawnX = getSpawnX(state, isGood, slot.w);
    float spawnY = (st.height == sky) ? state->sky_y : (state->ground.y - slot.h);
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

// 依照目前的螢幕大小，重新計算攝影機和 UI 的位置（啟動時、畫面大小改變時呼叫）
void updateLayout(AppState* state) {
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(state->renderer, &w, &h);
    if (w <= 0 || h <= 0) return;

    state->SCREEN_W = SDL_roundf(state->SCREEN_H * w / h);
    SDL_SetRenderLogicalPresentation(state->renderer, (int)state->SCREEN_W, (int)state->SCREEN_H,
                                     SDL_LOGICAL_PRESENTATION_STRETCH);

    state->camera.w = state->SCREEN_W / state->worldZoom;
    state->camera.h = (state->SCREEN_H - GameUI::HEIGHT) / state->worldZoom;
    state->camera.y = state->ground.y + state->groundVisible - state->camera.h;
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
    SDL_SetRenderScale(renderer, scale, scale);
    SDL_RenderDebugText(renderer, x / scale, y / scale, text.c_str());
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
}

// ---------------------------- Button ----------------------------

bool Button::contains(float x, float y) const {
    SDL_FPoint p = {x, y};
    return SDL_PointInRectFloat(&p, &rect);
}

bool Button::isHovered() const {
    SDL_Window* window = SDL_GetMouseFocus();
    if (!window) return false;
    float mx, my;
    SDL_GetMouseState(&mx, &my);
    SDL_RenderCoordinatesFromWindow(SDL_GetRenderer(window), mx, my, &mx, &my);
    return contains(mx, my);
}

bool Button::isPressed(const SDL_Event* event) const {
    if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN)
        return event->button.button == SDL_BUTTON_LEFT && contains(event->button.x, event->button.y);
    if (event->type == SDL_EVENT_KEY_DOWN)
        return event->key.scancode == hotkey && !event->key.repeat;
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
    spawnUnit(state, slot, true);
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
        SDL_SetTextureColorMod(unit.sprite, 255, 255, 255);
    } else {
        float k = usable ? 1.0f : 0.5f;
        SDL_FRect box = { iconArea.x + iconArea.w * 0.5f - 16.0f, rect.y + 22.0f, 32.0f, 50.0f };
        SDL_SetRenderDrawColor(renderer, (Uint8)(unit.allyColor.r * k), (Uint8)(unit.allyColor.g * k), (Uint8)(unit.allyColor.b * k), 255);
        SDL_RenderFillRect(renderer, &box);
    }

    // 左上：按鍵編號（1~9, 0），右下：價錢，右上：剩餘秒數
    float right = rect.x + rect.w - 6.0f;
    drawText(renderer, rect.x + 6.0f, rect.y + 6.0f, 2.0f, WHITE, to_string((slot + 1) % 10));
    drawText(renderer, right, rect.y + rect.h - 22.0f, 2.0f, affordable ? WHITE : RED, "$" + to_string(cost), true);
    if (!ready) {
        char buf[16];
        SDL_snprintf(buf, sizeof(buf), "%.1f", (1.0f - progress) * cooldownMs / 1000.0f);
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
    float scale = rect.w >= 140.0f ? 2.0f : 1.0f;
    float y = rect.y + (rect.h - 8.0f * scale) * 0.5f;
    drawText(renderer, rect.x + 6.0f, y, scale, WHITE, string(1, "QWERTYUIOP"[slot]) + " UP");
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
    if (slot < 0) return;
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
    const SDL_Scancode summonKeys[10] = {
        SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4, SDL_SCANCODE_5,
        SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9, SDL_SCANCODE_0
    };
    const SDL_Scancode upgradeKeys[10] = {
        SDL_SCANCODE_Q, SDL_SCANCODE_W, SDL_SCANCODE_E, SDL_SCANCODE_R, SDL_SCANCODE_T,
        SDL_SCANCODE_Y, SDL_SCANCODE_U, SDL_SCANCODE_I, SDL_SCANCODE_O, SDL_SCANCODE_P
    };
    for (int i = 0; i < count; i++) {
        summonBtns.push_back(new SummonButton(i, summonKeys[i], slots[i].cooldownMs));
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
    for (UIElement* e : elements) delete e;
}

void GameUI::layout(float screenW, float screenH) {
    const float GAP = 15.0f, MONEY_GAP = 20.0f, MONEY_W = 215.0f;
    const float BTN_MAX_W = 170.0f, BTN_H = 95.0f;
    int count = (int)summonBtns.size();
    background = { 0, screenH - HEIGHT, screenW, HEIGHT };
    float top = background.y + 10.0f;

    float available = screenW - GAP * 2.0f - MONEY_GAP - MONEY_W;
    float btnW   = min(BTN_MAX_W, (available - GAP * (count - 1)) / count);
    float btnsW  = btnW * count + GAP * (count - 1);
    float totalW = btnsW + MONEY_GAP + MONEY_W;
    float startX = (screenW - totalW) * 0.5f;

    for (int i = 0; i < count; i++) {
        float x = startX + i * (btnW + GAP);
        summonBtns[i]->setRect({ x, top, btnW, BTN_H });
        upgradeBtns[i]->setRect({ x, top + 107.0f, btnW, 40.0f });
    }
    moneyPanel->setRect({ startX + btnsW + MONEY_GAP, top, MONEY_W, BTN_H });

    float infoW = max(totalW, 810.0f);
    infoPanel->setRect({ (screenW - infoW) * 0.5f, top + 103.0f, infoW, 100.0f });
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

    if (!SDL_CreateWindowAndRenderer("Summon & Scroll Camera", 1200, 675, AppState::FULLSCREEN ? SDL_WINDOW_FULLSCREEN : 0, &state->window, &state->renderer)) {
        return SDL_APP_FAILURE;
    }
    SDL_SetRenderDrawBlendMode(state->renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderVSync(state->renderer, 1);
    state->last = SDL_GetTicks();

    // 載入角色圖片：僅 1、2 號按鈕使用圖片，其餘以色塊顯示
    for (int i = 0; i < AppState::BTN_COUNT; i++) {
        if (state->buttonSlots[i].image)
            state->unitSlots[i].sprite = loadSprite(state->renderer, state->buttonSlots[i].image);
    }
    updateLayout(state);

    // 放置測試用的我方／敵方塔（共用同一個 class Tower，靠 isGood 區分）
    spawnTower(state, 1,   20.0f, true);   // 中心 65
    spawnTower(state, 0,  1000.0f, false);  // 中心 765
    spawnTower(state, 0, 2070.0f, false);  // 中心 1465
    spawnTower(state, 0, 3140.0f, false);  // 中心 2165
    spawnTower(state, 1, 4210.0f, false);  // 中心 2865（右邊距 20）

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

    SDL_ConvertEventToRenderCoordinates(state->renderer, event);
    state->ui.handleEvent(state, event);

    // 敵方單位召喚鍵：z x c v b n m , . /（無冷卻，不扣錢）
    if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat) {
        if (event->key.scancode == SDL_SCANCODE_Z)      spawnUnit(state, 0, false); // 敵方 1: Melee gnd notAOE canHITgnd
        if (event->key.scancode == SDL_SCANCODE_X)      spawnUnit(state, 1, false); // 敵方 2: Archer gnd notAOE canHITgnd
        if (event->key.scancode == SDL_SCANCODE_C)      spawnUnit(state, 2, false); // 敵方 3: Archer sky notAOE canHITgnd canHITsky
        if (event->key.scancode == SDL_SCANCODE_V)      spawnUnit(state, 3, false); // 敵方 4: Archer gnd isAOE canHITgnd
        if (event->key.scancode == SDL_SCANCODE_B)      spawnUnit(state, 4, false); // 敵方 5: Melee gnd notAOE canHITgnd
        if (event->key.scancode == SDL_SCANCODE_N)      spawnUnit(state, 5, false); // 敵方 6: Lightning sky AOE canHITgnd canHITsky
        if (event->key.scancode == SDL_SCANCODE_M)      spawnUnit(state, 6, false); // 敵方 7: Melee gnd isAOE canHITgnd
        if (event->key.scancode == SDL_SCANCODE_COMMA)  spawnUnit(state, 7, false); // 敵方 8: Melee both notAOE canHITgnd canHITsky
        if (event->key.scancode == SDL_SCANCODE_PERIOD) spawnUnit(state, 8, false); // 敵方 9: Melee gnd notAOE canHITgnd
        if (event->key.scancode == SDL_SCANCODE_SLASH)  spawnUnit(state, 9, false); // 敵方 0: Shockwave sky AOE canHITgnd canHITsky
        if (event->key.scancode == SDL_SCANCODE_L)  spawnUnit(state, 10, false); // 敵方 : Shockwave sky AOE canHITgnd canHITsky
        if (event->key.scancode == SDL_SCANCODE_K)  spawnUnit(state, 11, false);
        
        if (event->key.scancode == SDL_SCANCODE_H)  spawnUnit(state, 12, false);
        if (event->key.scancode == SDL_SCANCODE_J)  spawnUnit(state, 13, false);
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

    // ---- 戰場：SDL_SetRenderScale 之後畫的東西，位置和大小都會放大 ----
    SDL_SetRenderScale(renderer, state->worldZoom, state->worldZoom);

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

    // 繪製雙方單位與塔（含血條、閃白與揮砍／閃電特效）
    for (const auto& u : state->ally) {
        renderUnit(renderer, u, state->camera, now, u->color);
    }
    for (const auto& u : state->enemy) {
        renderUnit(renderer, u, state->camera, now, u->color);
    }

    // 繪製飛行中的投射物（含橫向衝擊波）
    auto drawProjectiles = [renderer, state](const vector<Projectile*>& list, SDL_Color normalColor, SDL_Color waveColor) {
        for (const auto& p : list) {
            SDL_FRect pScreen = worldToScreen(p->rect, state->camera);
            if (p->isPiercing) {
                SDL_SetRenderDrawColor(renderer, waveColor.r, waveColor.g, waveColor.b, 140);
                SDL_RenderFillRect(renderer, &pScreen);
                float edgeW = 6.0f;
                SDL_FRect edge = {
                    p->isGood ? (pScreen.x + pScreen.w - edgeW) : pScreen.x,
                    pScreen.y, edgeW, pScreen.h
                };
                SDL_SetRenderDrawColor(renderer, 255, 255, 255, 230);
                SDL_RenderFillRect(renderer, &edge);
            } else {
                SDL_SetRenderDrawColor(renderer, normalColor.r, normalColor.g, normalColor.b, normalColor.a);
                SDL_RenderFillRect(renderer, &pScreen);
            }
        }
    };
    drawProjectiles(state->allyProjectiles,  {255, 220, 100, 255}, { 80, 220, 255, 255});
    drawProjectiles(state->enemyProjectiles, {255, 100, 220, 255}, {255,  90, 150, 255});

    // ---- UI 不放大 ----
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    state->ui.render(renderer, state, now);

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
        if (state->renderer) SDL_DestroyRenderer(state->renderer);
        if (state->window)   SDL_DestroyWindow(state->window);
        delete state;
    }
}
