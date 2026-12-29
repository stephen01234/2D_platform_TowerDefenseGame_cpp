#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <vector>
#include <algorithm>
#include <random>
#include <cstdint>
#include <cmath>
#include <string>
#include <memory>
#include "Animation.h"
#include "Audio.h"

using namespace std;

// 每個角色都有自己的 id
int generateId() {
    static int nextId = 1;
    return nextId++;
}

const SDL_Color WHITE = {255, 255, 255, 255};
const SDL_Color RED   = {255, 90, 90, 255};

const float GROUND_Y = 500.0f;   // 地板的 y

struct AppState;     // 先宣告，後面才寫內容
struct ButtonSlot;

// UI 的 class
// UIElement 是所有 UI 的父類別
// Button -> SummonButton：召喚按鈕
// MoneyPanel：錢
// InfoPanel：角色數值
// StageBanner：第幾關、GAME OVER 那些字
// GameUI 把上面這些全部放在一起管理
// Wallet 只負責算錢，不管怎麼畫
class UIElement {
protected:
    SDL_FRect rect = {0, 0, 0, 0};   // 螢幕上的位置，GameUI 排版時會設定

    void drawBox(SDL_Renderer* renderer, SDL_Color fill, SDL_Color border) const;

    // SDL 內建的字型，只能打英文數字，一個字 8x8
    // alignRight = true 的話 x 是右邊界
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
    int slot;   // 第幾個角色，從 0 開始
    bool contains(float x, float y) const;

public:
    Button(int slotIndex, SDL_Scancode key) : hotkey(key), slot(slotIndex) {}
    int getSlot() const { return slot; }
    bool isHovered() const;                         // 滑鼠有沒有在按鈕上
    bool isPressed(const SDL_Event* event) const;   // 滑鼠點到或按快速鍵都算
    virtual void onPress(AppState* state) = 0;
};

class SummonButton : public Button {
private:
    Uint64 cooldownMs;
    Uint64 lastPress = 0;
    bool used = false;   // 一開始還沒按過，所以不用等冷卻

    float cooldownProgress(Uint64 now) const;   // 0 = 剛按，1 = 冷卻好了

public:
    SummonButton(int slotIndex, SDL_Scancode key, Uint64 cd) : Button(slotIndex, key), cooldownMs(cd) {}
    void reset() { used = false; }
    void onPress(AppState* state) override;
    void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const override;
};

class MoneyPanel : public UIElement {
public:
    void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const override;
};

class InfoPanel : public UIElement {
private:
    static vector<string> wrapText(const string& text, size_t maxChars);   // 字太長就換行
    void drawStat(SDL_Renderer* renderer, float offsetX, const string& label, const string& value, SDL_Color color) const;

public:
    void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const override;
};

class StageBanner : public UIElement {
public:
    void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const override;
};

class Wallet {
private:
    const int   START_MONEY;           // 第 1 關的數值，後面的關卡再乘倍率
    const int   BASE_MAX;
    const float BASE_PER_SECOND;
    float money;                       // 每幀只加零點幾元，用 int 會一直是 0
    float multiplier = 1.0f;           // 這一關的倍率，上限和賺錢速度都會乘

public:
    Wallet(int start, int maxM, float perSec)
        : START_MONEY(start), BASE_MAX(maxM), BASE_PER_SECOND(perSec), money((float)start) {}
    void reset() { money = (float)START_MONEY; multiplier = 1.0f; }
    void setMultiplier(float m) { multiplier = m; money = min(money, (float)getMax()); }   // 上限變少的話，超過的錢會不見
    void update(float dt) { money = min(money + BASE_PER_SECOND * multiplier * dt, (float)getMax()); }
    int  getMoney() const { return (int)money; }
    int  getMax()   const { return (int)SDL_roundf(BASE_MAX * multiplier); }
    bool canAfford(int cost) const { return getMoney() >= cost; }
    bool spend(int cost);   // 錢夠才會扣，回傳有沒有成功
};

class GameUI {
private:
    vector<UIElement*> elements;   // 照順序畫，後面的會蓋住前面的
    vector<SummonButton*> summonBtns;
    MoneyPanel* moneyPanel;
    InfoPanel* infoPanel;
    StageBanner* banner;
    SDL_FRect background = {0, 0, 0, 0};

public:
    static constexpr float HEIGHT = 220.0f;   // 下面 UI 的高度

    GameUI(const ButtonSlot* slots, int count);
    ~GameUI();
    GameUI(const GameUI&) = delete;           // 裡面有 new 出來的東西，不能複製
    GameUI& operator=(const GameUI&) = delete;

    void layout(float screenW, float screenH);   // 依螢幕大小排版
    void reset();                                // 重新開始時把冷卻清掉
    void handleEvent(AppState* state, const SDL_Event* event);
    void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const;
    int  hoveredSlot() const;                    // 滑鼠在第幾個按鈕上，沒有就 -1
};

// 角色、投射物、塔
enum Height {
    sky, gnd, both
};

bool canHitHeight(Height targetHeight, bool canHitGnd, bool canHitSky) {
    return (targetHeight == both && (canHitGnd || canHitSky)) ||
           (targetHeight == gnd  && canHitGnd) ||
           (targetHeight == sky  && canHitSky);
}

enum class UnitState {
    Moving,   // 往前走
    Windup,   // 停下來準備攻擊
    Cooldown  // 打完等冷卻
};

struct STATS {
    int maxHp;
    int atk;
    bool canHitGnd = true;
    bool canHitSky = false;
    bool isAoE = false;        // true = 範圍傷害
    float triggerRange;        // 離敵人多近會停下來打
    Uint64 windupMs;           // 準備多久才打出去 (ms)
    Uint64 cooldownMs;         // 打完要等多久 (ms)
    float speed;               // 都填正的，方向看 isGood
    Height height = gnd;
};

struct Projectile {
    SDL_FRect rect;
    bool isGood;
    int atk;
    float vx = 0.0f;
    float vy = 0.0f;
    float angle = 0.0f;          // 飛的角度，畫圖時旋轉用
    Uint64 spawnTime = 0;        // 什麼時候丟出來的，算動畫播到第幾格
    float traveled = 0.0f;
    float splashRadius;
    float maxDistance;
    bool isAoE;
    bool isPiercing = false;     // true = 打到人還會繼續飛
    bool canHitGnd;
    bool canHitSky;
    bool expired = false;
    vector<uint64_t> hitIds;     // 打過的人，不然每一幀都會扣血

    // 下面這幾個只影響畫面，跟傷害無關
    ProjectileArt art = ART_NONE;
    int   artRow = 0;            // 行李箱丟的東西有 3 種，看是第幾列
    float arcHeight = 0.0f;      // 拋物線多高
    float aimDist = 1.0f;        // 離目標多遠

    // 毛公鼎的白菜會真的掉下來，路上碰到的都會受傷
    float gravity = 0.0f;
    bool  sweepGround = false;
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

    int slot = -1;                          // unitSlots 的第幾個，塔是 -1
    const CharacterArt* art = nullptr;      // 沒有圖的話是 nullptr，會畫色塊
    SDL_Color color = {255, 60, 60, 255};   // 沒有圖時用的顏色
    Animator anim;
    EffectManager* effects = nullptr;       // 播特效用
    bool aimAir = false;                    // 這次打的是不是空中的，長頸鹿會用到

    // 血第一次剩一半時會被打退，攻擊也會中斷
    static constexpr Uint64 KNOCKBACK_MS = 300;
    static constexpr float  KNOCKBACK_DIST = 40.0f;
    bool   knockedBack = false;
    Uint64 knockbackUntil = 0;

    bool   justHit = false;                 // 這一幀剛被打到，要播特效
    Uint64 retreatStart = 0;                // 換關時什麼時候開始撤退

    Unit(STATS st, bool isG) : id(generateId()), basic_stats(st), currentHp(st.maxHp), isGood(isG) {}
    virtual ~Unit() = default; // 沒寫 virtual 的話，delete Unit* 時子類別的解構子不會跑
    float frontX()  const { return isGood ? (rect.x + rect.w) : rect.x; }
    bool isDead()   const { return currentHp <= 0; }
    float centerX() const { return rect.x + rect.w * 0.5f; }
    float centerY() const { return rect.y + rect.h * 0.5f; }
    virtual void onStartWindup(const vector<Unit*>& targets);
    virtual void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) = 0;
    virtual void renderAttackEffect(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const {}
    virtual bool removeWhenDead() const { return true; }
    virtual bool isCapturable() const { return false; }
    virtual void captureBy(bool newIsGood) {}
    void takeDamage(int dmg, Uint64 now) {
        currentHp = max(0, currentHp - dmg);
        hurtFlashUntil = now + 90;
        justHit = true;
        if (!isTower() && !isDead() && !knockedBack && currentHp * 2 <= basic_stats.maxHp) {
            knockedBack = true;
            knockbackUntil = now + KNOCKBACK_MS;
            state = UnitState::Moving;
            onInterrupted();
        }
    }
    virtual void onInterrupted() {}                          // 被打退時會呼叫
    virtual Uint64 attackHoldMs() const { return 0; }        // 攻擊動畫第 3 格要停多久
    virtual void renderBody(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const;

    float direction() const { return isGood ? 1.0f : -1.0f; }
    // 空中角色的圖腳下有留白，要加回來
    float footY() const {
        float pad = (art && basic_stats.height == sky) ? art->sheet.padBottom() : 0.0f;
        return rect.y + rect.h + pad;
    }
    // 東西從哪裡丟出去
    SDL_FPoint muzzle() const {
        if (!art) return { frontX(), rect.y + rect.h * 0.4f };
        return { centerX() + art->muzzle.x * direction(), footY() - art->muzzle.y };
    }
    bool canTargetHeight(Height targetHeight) const {
        return canHitHeight(targetHeight, basic_stats.canHitGnd, basic_stats.canHitSky);
    }
    virtual bool isTower() const {return false;}
};

void applyDamageZone(float zoneLeft, float zoneRight, float refX, int atk, bool isAoE, bool canHitGnd, bool canHitSky, vector<Unit*>& targets, Uint64 now,bool DealAvgDmg,bool canHitTower);
SDL_FRect worldToScreen(const SDL_FRect& worldRect, const SDL_FRect& camera);
size_t getRandomIndex(size_t count);

class Melee : public Unit {
public:
    float hitOffset;
    float hitLength;
    EffectArt zoneEffect = FX_NONE;   // 攻擊時的特效，大象用
    Melee(STATS st, bool isG, float offset = 0.0f, float length = 1000.0f)
        : Unit(st, isG), hitOffset(offset), hitLength(length) {}

    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override {
        const STATS& st = basic_stats;
        float zoneLeft  = isGood ? (frontX() + hitOffset) : (frontX() - hitOffset - hitLength);
        float zoneRight = zoneLeft + hitLength;
        applyDamageZone(zoneLeft, zoneRight, frontX(), st.atk, st.isAoE, st.canHitGnd, st.canHitSky, targets, now,false,true);
        if (effects) effects->play(zoneEffect, (zoneLeft + zoneRight) * 0.5f, rect.y + rect.h, now);
    }
};

class Archer : public Unit {
public:
    float projSpeed;
    float splashRadius;
    ProjectileArt projectileArt = ART_NONE;
    Archer(STATS st, bool isG, float projSpd = 400.0f, float splash = 0.0f)
        : Unit(st, isG), projSpeed(projSpd), splashRadius(splash) {}

    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override {

        const float projW = 28.0f, projH = 20.0f;
        float originX = muzzle().x;
        float originY = muzzle().y;

        // 找最近而且打得到的
        const Unit* chosen = nullptr;
        float bestDist = 0.0f;
        for (const auto& t : targets) {
            if (t->isDead() || !canTargetHeight(t->basic_stats.height)) continue;
            float distX = (t->centerX() - centerX()) * direction();
            if (distX < 0.0f) continue;                    // 在後面的不打
            if (!chosen || distX < bestDist) {
                chosen = t;
                bestDist = distX;
            }
        }

        float vx = isGood ? projSpeed : -projSpeed;
        float vy = 0.0f;
        float maxDist = basic_stats.triggerRange + 120.0f;
        float aimDist = maxDist;
        if (chosen) {
            float dx = max(20.0f, (chosen->centerX() - originX) * direction()) * direction();
            float targetY = chosen->centerY();
            if (chosen->isTower())                         // 塔很高，直直打過去就好
                targetY = SDL_clamp(originY, chosen->rect.y + 20.0f, chosen->rect.y + chosen->rect.h - 20.0f);
            float dy = targetY - originY;
            float len = std::sqrt(dx * dx + dy * dy);
            if (len > 0.001f) {
                vx = (dx / len) * projSpeed;
                vy = (dy / len) * projSpeed;
                maxDist = std::max(maxDist, len + 120.0f);
                aimDist = len;
            }
        }

        Projectile* p = new Projectile();
        p->isGood = isGood;
        p->rect = {originX - projW * 0.5f, originY - projH * 0.5f, projW, projH};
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
        p->art = projectileArt;
        p->aimDist = aimDist;
        if (projectileArt == ART_ITEMS)  p->artRow = (int)getRandomIndex(3);
        if (projectileArt == ART_LAPTOP || projectileArt == ART_ITEMS) p->arcHeight = 28.0f;
        projectiles.push_back(p);
    }
};

// 毛公鼎，丟翠玉白菜，掉到地上之前碰到的敵人都會受傷，打不到空中
class CabbageThrower : public Unit {
public:
    float flyDist;    // 白菜飛多遠才落地
    float flySpeed;
    CabbageThrower(STATS st, bool isG, float dist, float speed) : Unit(st, isG), flyDist(dist), flySpeed(speed) {}

    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override {
        const float size = 60.0f, upSpeed = 140.0f;
        SDL_FPoint from = muzzle();
        float landX = frontX() + flyDist * direction();
        float time  = max(0.2f, abs(landX - from.x) / flySpeed);
        float fall  = rect.y + rect.h - size * 0.5f - from.y;            // 從鼎口到地板多高

        Projectile* p = new Projectile();
        p->isGood = isGood;
        p->rect = { from.x - size * 0.5f, from.y - size * 0.5f, size, size };
        p->atk = basic_stats.atk;
        p->vx = (landX - from.x) / time;
        p->vy = -upSpeed;
        p->gravity = 2.0f * (fall + upSpeed * time) / (time * time);     // 用 h = vt + 1/2gt^2 算出 g
        p->spawnTime = now;
        p->maxDistance = 10000.0f;                                       // 落地才會消失，所以設很大
        p->splashRadius = 0.0f;
        p->isAoE = true;
        p->isPiercing = true;
        p->sweepGround = true;
        p->canHitGnd = basic_stats.canHitGnd;
        p->canHitSky = basic_stats.canHitSky;
        p->art = ART_CABBAGE;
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
        float L_Z = isGood? frontX()+hitOffset:frontX()-hitLength-hitOffset;
        float R_Z = isGood ? frontX()+hitOffset+hitLength: frontX()-hitLength;
        applyDamageZone(L_Z, R_Z, frontX(), st.atk, st.isAoE, st.canHitGnd, st.canHitSky, targets, now,true,true);
        
    }
    
};

// 圖畫用的，往前推的衝擊波，碰到的都會受傷
class ShockwaveUnit : public Unit {
public:
    float waveSpeed;
    float waveMaxDist;
    float waveTopY;
    float waveHeight;

    ShockwaveUnit(STATS st, bool isG, float spd, float maxDist, float topY, float height)
        : Unit(st, isG), waveSpeed(spd), waveMaxDist(maxDist), waveTopY(topY), waveHeight(height) {}

    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override {

        float waveW = 24.0f;
        float startX = isGood ? frontX() : (frontX() - waveW);

        Projectile* p = new Projectile();
        p->isGood = isGood;
        p->rect = { startX, waveTopY, waveW, waveHeight };
        p->atk = basic_stats.atk;
        p->vx = isGood ? waveSpeed : -waveSpeed;
        p->vy = 0.0f;
        p->spawnTime = now;
        p->maxDistance = waveMaxDist;
        p->splashRadius = 0.0f;
        p->isAoE = true;
        p->isPiercing = true;
        p->canHitGnd = basic_stats.canHitGnd;
        p->canHitSky = basic_stats.canHitSky;
        p->art = ART_SCROLL;       // 畫面是 ScrollEffect 在畫，這裡只管傷害
        projectiles.push_back(p);

        if (effects && effects->getAssets()) {
            const Assets* a = effects->getAssets();
            effects->add(make_unique<ScrollEffect>(a->projectiles[ART_SCROLL], a->projectiles[ART_ROLLER], centerX(), waveTopY + waveHeight,
                                                   rect.w * 0.5f, waveSpeed, waveMaxDist, isGood, now));
        }
    }
    // 卷軸還沒收回來之前，本體不動
    Uint64 attackHoldMs() const override { return ScrollEffect::totalMs(waveMaxDist, waveSpeed) - 240; }
};
// 小蜥蜴，雷射貼著地板，前面的地面敵人都會打到
class Superlaser : public Unit{
public:
    static constexpr Uint64 BEAM_MS = 400;   // 光束顯示多久，傷害只算一次
    float beamRange;                         // 雷射打多遠

    Superlaser(STATS st, bool isG, float range) : Unit(st, isG), beamRange(range) {}
    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override
    {
        const STATS& st = basic_stats;
        attackEffectUntil = now + BEAM_MS;
        float L_Z = isGood ? frontX() : frontX() - beamRange;
        float R_Z = isGood ? frontX() + beamRange : frontX();
        applyDamageZone(L_Z, R_Z, frontX(), st.atk, st.isAoE, st.canHitGnd, st.canHitSky, targets, now,true,false);
    }
    void onInterrupted() override { attackEffectUntil = 0; }              // 被打退的話雷射也要停
    Uint64 attackHoldMs() const override { return BEAM_MS - 240; }        // 光束還在的時候嘴巴要張著

    void renderAttackEffect(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const override {
        if (now >= attackEffectUntil || !effects || !effects->getAssets()) return;

        // 剛開始變粗，最後變細
        float t = 1.0f - (float)(attackEffectUntil - now) / (float)BEAM_MS;
        float size = min(1.0f, min(0.35f + t * 5.0f, (1.0f - t) * 4.0f));

        // 把光束的圖一小段一小段接起來
        const SpriteSheet& beam = effects->getAssets()->projectiles[ART_BEAM];
        const float STEP = 8.0f, TAPER = 120.0f;                          // 每段畫 8，最後 120 慢慢變尖
        float unit = beam.pixelToWorld(), h = beam.worldH();
        float startX = muzzle().x, y = muzzle().y - camera.y;
        float length = abs(frontX() + beamRange * direction() - startX);
        int frame = (int)(now / 40 % 4);

        for (float d = 0.0f; d < length; d += STEP) {
            float x = (isGood ? startX + d : startX - d - STEP) - camera.x;
            if (x > camera.w || x + STEP < 0.0f) continue;                // 只跳過看不到的那幾段，不然蜥蜴跑出畫面時整條雷射都會不見
            float thick = h * size * min(1.0f, (length - d) / TAPER);
            float srcX = frame * beam.worldW() + fmod(d, beam.worldW());
            SDL_FRect src = { srcX / unit, 0.0f, STEP / unit, h / unit };
            SDL_FRect dst = { x, y - thick * 0.5f, STEP, thick };
            beam.drawPart(renderer, src, dst, !isGood);
        }
    }
};
// 藍鵲，先鎖定最近的敵人，然後消失，再從目標上面衝下來
// 空中跟地面都打得到
class LightningUnit : public Unit {
public:
    float strikeOffset;   // 沒有鎖定到人時用的位置
    float strikeWidth;    // 傷害範圍多寬
    float strikeBottomY;  // 地板的 y

    float lockedStrikeLeft = 0.0f;
    bool hasLockedTarget = false;

    static constexpr float DIVE_SPEED = 1500.0f;
    static constexpr float DIVE_TOP_Y = -60.0f;   // 從畫面上面開始衝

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

        float zoneLeft  = getZoneLeft();
        float zoneRight = zoneLeft + strikeWidth;
        hasLockedTarget = false;

        // 傷害由打到的人平分
        int count = 0;
        for (const Unit* t : targets) {
            if (!t->isDead() && canTargetHeight(t->basic_stats.height) && zoneLeft <= t->rect.x + t->rect.w && zoneRight >= t->rect.x) count++;
        }

        // 衝下來的藍鵲其實是一個往下飛的投射物
        Projectile* p = new Projectile();
        p->isGood = isGood;
        p->rect = { zoneLeft, DIVE_TOP_Y, strikeWidth, 80.0f };
        p->atk = st.atk / max(1, count);
        p->vy = DIVE_SPEED;
        p->spawnTime = now;
        p->maxDistance = 10000.0f;
        p->splashRadius = 0.0f;
        p->isAoE = true;
        p->isPiercing = true;
        p->canHitGnd = st.canHitGnd;
        p->canHitSky = st.canHitSky;
        p->art = ART_DIVE;
        projectiles.push_back(p);
    }
    void onInterrupted() override { hasLockedTarget = false; }
    // 衝到地面之前本體不要畫出來
    Uint64 attackHoldMs() const override { return (Uint64)((strikeBottomY - DIVE_TOP_Y) / DIVE_SPEED * 1000.0f); }

    void renderAttackEffect(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const override {
        // 準備攻擊時先畫線提示會打哪裡
        if (state == UnitState::Windup) {
            float zoneLeft = getZoneLeft();
            SDL_FRect warnWorld = { zoneLeft, strikeBottomY - 6.0f, strikeWidth, 6.0f };
            SDL_FRect warnScreen = worldToScreen(warnWorld, camera);
            SDL_SetRenderDrawColor(renderer, 50, 110, 210, 130);
            SDL_RenderFillRect(renderer, &warnScreen);
        }
    }
};

class Tower : public Unit {
public:
    bool capturable;
    SDL_Color allyColor;
    SDL_Color enemyColor;
    int place;                                // 0 台大、1 北車、2 動物園、3 故宮、4 大屯火山
    const SpriteSheet* newArt = nullptr;      // 沒壞的圖，我方用
    const SpriteSheet* ruinArt = nullptr;     // 壞掉的圖，敵方用
    Uint64 swapAt = 0;                        // 等煙最濃的時候再換圖

    Tower(STATS st, bool isG, bool canCapture, SDL_Color aColor, SDL_Color eColor, int placeIndex)
        : Unit(st, isG), capturable(canCapture), allyColor(aColor), enemyColor(eColor), place(placeIndex) {
        color = isGood ? allyColor : enemyColor;
    }

    // 播煙塵，播到第 4 格時換圖
    void playChangeEffect(Uint64 now) {
        swapAt = now + 270;
        if (effects) effects->play(FX_TOWER, centerX(), rect.y + rect.h, now);
    }

    void renderBody(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const override {
        bool looksNew = isDead() ? !isGood : isGood;         // 主塔被打爆：台大變廢墟，火山變回平靜
        if (now < swapAt) looksNew = !looksNew;
        const SpriteSheet* s = looksNew ? newArt : ruinArt;
        if (!s || !s->ready()) { Unit::renderBody(renderer, camera, now); return; }
        SDL_FRect dst = { SDL_roundf((centerX() - s->worldW() * 0.5f - camera.x) * 2.0f) * 0.5f,
                          rect.y + rect.h - s->worldH() - camera.y, s->worldW(), s->worldH() };
        Uint8 c = now < hurtFlashUntil ? 200 : 255;
        s->draw(renderer, 0, 0, dst, false, 0.0, {c, c, c, 255});
    }

    // 塔不會攻擊
    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override {}

    // 塔死掉不刪掉，留在場上
    bool removeWhenDead() const override { return false; }

    // 可不可以被佔領
    bool isCapturable() const override { return capturable; }

    // 被佔領：換邊、補滿血、換顏色
    void captureBy(bool newIsGood) override {
        isGood = newIsGood;
        currentHp = basic_stats.maxHp;
        color = isGood ? allyColor : enemyColor;
        state = UnitState::Moving;
        hurtFlashUntil = 0;
        playChangeEffect(SDL_GetTicks());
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

void applyDamageZone(float zoneLeft, float zoneRight, float refX, int atk, bool isAoE, bool canHitGnd, bool canHitSky, vector<Unit*>& targets, Uint64 now,bool DealAvgDmg,bool isHardHitTower ) {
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

    if (candidates.empty()) return;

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
        return;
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
}

// 看最近的敵人在天上還是地上，長頸鹿的動作不一樣
void Unit::onStartWindup(const vector<Unit*>& targets) {
    const Unit* nearest = nullptr;
    float best = 0.0f;
    for (const Unit* t : targets) {
        if (t->isDead() || !canTargetHeight(t->basic_stats.height)) continue;
        float dist = abs(t->frontX() - frontX());
        if (!nearest || dist < best) { nearest = t; best = dist; }
    }
    aimAir = art && art->hasAirAttack && nearest && nearest->basic_stats.height == sky;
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

// 開始準備攻擊，動畫要剛好在打出去時播完
void startWindup(Unit* u, const vector<Unit*>& targets, Uint64 now) {
    u->state = UnitState::Windup;
    u->stateStartTime = now;
    u->onStartWindup(targets);
    u->anim.playFor(u->aimAir ? Clip::WindupAir : Clip::Windup, now, u->basic_stats.windupMs);
}

// 看現在的狀態要播哪個動畫
void updateAnimation(Unit* u, Uint64 now) {
    if (now < u->knockbackUntil) {
        if (u->anim.current() != Clip::Hurt) u->anim.playFor(Clip::Hurt, now, Unit::KNOCKBACK_MS);
    } else if (u->state == UnitState::Moving) {
        u->anim.loop(Clip::Walk, now, 90);
    } else if (u->state == UnitState::Cooldown && (!u->anim.isAttack() || u->anim.finished(now))) {
        u->anim.loop(Clip::Idle, now, 140);
    }
}

void updateUnits(vector<Unit*>& units, vector<Unit*>& targets, vector<Projectile*>& projectiles, float dt, Uint64 now) {
    for (auto& u : units) {
        if (u->isTower() || u->isDead()) continue;

        // 被打退時往後退，不能攻擊
        if (now < u->knockbackUntil) {
            u->rect.x -= u->direction() * Unit::KNOCKBACK_DIST / (Unit::KNOCKBACK_MS / 1000.0f) * dt;
            updateAnimation(u, now);
            continue;
        }

        switch (u->state) {
            case UnitState::Moving:
                if (hasEnemyInTriggerRange(u, targets)) startWindup(u, targets, now);
                else u->rect.x += u->basic_stats.speed * u->direction() * dt;
                break;

            case UnitState::Windup:
                if (now - u->stateStartTime >= u->basic_stats.windupMs) {
                    u->releaseAttack(targets, projectiles, now);
                    u->anim.attack(u->aimAir, now, u->attackHoldMs());
                    u->state = UnitState::Cooldown;
                    u->stateStartTime = now;
                }
                break;

            case UnitState::Cooldown:
                if (now - u->stateStartTime >= u->basic_stats.cooldownMs) {
                    if (hasEnemyInTriggerRange(u, targets)) startWindup(u, targets, now);
                    else u->state = UnitState::Moving;
                }
                break;
        }
        updateAnimation(u, now);
    }
}

void updateProjectiles(vector<Projectile*>& projectiles, vector<Unit*>& targets, EffectManager& effects, float dt, Uint64 now) {
    for (auto& p : projectiles) {
        if (p->expired) continue;

        p->vy += p->gravity * dt;
        float dx = p->vx * dt;
        float dy = p->vy * dt;
        p->rect.x += dx;
        p->rect.y += dy;
        p->traveled += sqrt(dx * dx + dy * dy);

        // 藍鵲和白菜落地，傷害算完再播特效
        bool landed = (p->art == ART_DIVE || p->sweepGround) && p->rect.y + p->rect.h >= GROUND_Y;
        if (landed) {
            p->expired = true;
            effects.play(p->art == ART_DIVE ? FX_DIVE : FX_CABBAGE, p->rect.x + p->rect.w * 0.5f, GROUND_Y, now);
        }

        if (p->traveled >= p->maxDistance || p->rect.y > GROUND_Y) {
            p->expired = true;
            continue;
        }

        if (p->isPiercing) {
            for (auto* t : targets) {
                if (t->isDead()) continue;
                if (!canHitHeight(t->basic_stats.height, p->canHitGnd, p->canHitSky)) continue;
                if (find(p->hitIds.begin(), p->hitIds.end(), t->id) != p->hitIds.end()) continue;

                // 白菜只看 x，飛過去的地面敵人都算打到
                bool overlap = p->sweepGround ? (p->rect.x < t->rect.x + t->rect.w && p->rect.x + p->rect.w > t->rect.x)
                                              : SDL_HasRectIntersectionFloat(&p->rect, &t->rect);
                if (overlap) {
                    t->takeDamage(p->atk, now);
                    p->hitIds.push_back(t->id);
                    if (p->art == ART_DIVE && t->basic_stats.height == sky)
                        effects.play(FX_DIVE_HIT, t->centerX(), t->centerY(), now);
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

// 世界座標轉螢幕座標
SDL_FRect worldToScreen(const SDL_FRect& worldRect, const SDL_FRect& camera) {
    return {
        worldRect.x - camera.x,
        worldRect.y - camera.y,
        worldRect.w,
        worldRect.h
    };
}

void Unit::renderBody(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const {
    if (art && art->sheet.ready()) {
        Uint8 c = now < hurtFlashUntil ? 180 : 255;      // 受傷時暗一下
        art->draw(renderer, anim, now, centerX() - camera.x, footY() - camera.y, isGood, {c, c, c, 255});
        return;
    }
    // 沒有圖就畫色塊
    SDL_FRect box = worldToScreen(rect, camera);
    SDL_Color c = now < hurtFlashUntil ? WHITE : color;
    if (isDead()) c = { (Uint8)(c.r / 3), (Uint8)(c.g / 3), (Uint8)(c.b / 3), 255 };
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
    SDL_RenderFillRect(renderer, &box);
}

// 我方綠色、敵方紅色，因為兩邊會用到一樣的角色
void renderHpBar(SDL_Renderer* renderer, const Unit* u, const SDL_FRect& camera) {
    if (u->isDead()) return;
    SDL_FRect box = worldToScreen(u->rect, camera);
    float w = u->isTower() ? 120.0f : SDL_clamp(box.w, 40.0f, 90.0f);
    float h = u->isTower() ? 8.0f : 5.0f;
    SDL_FRect back = { box.x + (box.w - w) * 0.5f, box.y - 14.0f, w, h };
    SDL_FRect edge = { back.x - 1.0f, back.y - 1.0f, w + 2.0f, h + 2.0f };
    SDL_FRect fill = { back.x, back.y, w * u->currentHp / u->basic_stats.maxHp, h };

    SDL_SetRenderDrawColor(renderer, 20, 18, 26, 255);
    SDL_RenderFillRect(renderer, &edge);
    if (u->isGood) SDL_SetRenderDrawColor(renderer, 70, 200, 90, 255);
    else           SDL_SetRenderDrawColor(renderer, 225, 75, 65, 255);
    SDL_RenderFillRect(renderer, &fill);
}

void renderProjectile(SDL_Renderer* renderer, const Projectile* p, const Assets& assets, const SDL_FRect& camera, Uint64 now) {
    if (p->art == ART_SCROLL) return;                     // 卷軸在 ScrollEffect 那邊畫
    float cx = p->rect.x + p->rect.w * 0.5f - camera.x;
    float cy = p->rect.y + p->rect.h * 0.5f - camera.y;
    if (p->art == ART_NONE || !assets.projectiles[p->art].ready()) {
        SDL_FRect box = worldToScreen(p->rect, camera);
        SDL_SetRenderDrawColor(renderer, 255, 220, 100, 255);
        SDL_RenderFillRect(renderer, &box);
        return;
    }
    const SpriteSheet& sheet = assets.projectiles[p->art];

    // 拋物線，t = 0 剛丟、t = 1 到目標
    float t = SDL_clamp(p->traveled / max(1.0f, p->aimDist), 0.0f, 1.0f);
    cy -= p->arcHeight * 4.0f * t * (1.0f - t);
    if (p->art == ART_DIVE) cy -= 40.0f;                  // 圖比較長，把嘴尖對到下面

    int frame = (int)((now - p->spawnTime) / 60 % 4);
    bool left = p->vx < 0.0f;
    double angle = 0.0;
    if (p->art == ART_FEATHER || p->art == ART_BULLET)    // 羽毛和子彈要轉方向，往左時圖已經翻過了所以減 180
        angle = p->angle * 180.0 / SDL_PI_D - (left ? 180.0 : 0.0);
    SDL_FRect dst = { cx - sheet.worldW() * 0.5f, cy - sheet.worldH() * 0.5f, sheet.worldW(), sheet.worldH() };
    sheet.draw(renderer, frame, p->artRow, dst, left, angle);
}

// 角色、按鈕、塔的資料
enum class UnitKind {
    Melee,
    Archer,
    Shockwave,
    Lightning,
    Giant,
    Superlaser,
    Cabbage
};

struct UnitSlot {
    UnitKind kind;
    STATS stats;
    SDL_Color allyColor;
    SDL_Color enemyColor;
    float w = 40.0f;
    float h = 60.0f;
    float hitOffset = 0.0f;     // Melee、Lightning 用
    float hitLength = 35.0f;    // Melee、Lightning 用
    float projSpeed = 450.0f;   // Archer、Shockwave 用
    float splashRadius = 0.0f;  // Archer 用
    ProjectileArt projArt = ART_NONE;    // Archer 丟什麼
    EffectArt zoneEffect = FX_NONE;      // Melee 攻擊時的特效
};

// 召喚按鈕
struct ButtonSlot {
    int cost;
    Uint64 cooldownMs;
};

// 滑鼠移到按鈕上時顯示的名字和介紹
struct UnitInfo {
    const char* name;
    const char* text;
};

struct TowerSlot {
    STATS stats;
    SDL_Color allyColor;
    SDL_Color enemyColor;
    float w = 80.0f;
    float h = 160.0f;
    bool capturable = true;
};

// 角色編號，順序要跟 unitSlots 一樣
enum UnitId {
    UNIT_UBIKE,      // 0: Ubike
    UNIT_STUDENT,    // 1: 學生
    UNIT_BIRD,       // 2: 大笨鳥
    UNIT_LUGGAGE,    // 3: 行李箱
    UNIT_TRAIN,      // 4: 火車頭
    UNIT_MAGPIE,     // 5: 藍鵲
    UNIT_ELEPHANT,   // 6: 大象
    UNIT_GIRAFFE,    // 7: 長頸鹿
    UNIT_CAULDRON,   // 8: 毛公鼎
    UNIT_PAINTING,   // 9: 圖畫
    UNIT_GIANT,      // 10: 熔岩巨人
    UNIT_LIZARD,     // 11: 小蜥蜴
    UNIT_UFO         // 12: 飛碟
};

// 派兵表的一列：第 firstSec 秒出第一隻，之後每 everySec 秒一隻
// 場上已經有 maxAlive 隻就先不出
struct EnemyWave {
    UnitId unit;
    float firstSec;
    float everySec;     // 0 = 只出一隻
    int   maxAlive;     // 場上最多幾隻，0 = 沒有限制
};

// 自動派敵人，看派兵表決定什麼時候出
class EnemySpawner {
public:
    void start(const vector<EnemyWave>& stageWaves);
    void update(AppState* state, float dt);
private:
    struct Timer {
        EnemyWave wave;
        float left;         // 再幾秒出下一隻
        bool done = false;  // 只出一隻的已經出過了
    };
    vector<Timer> timers;

    static bool isFull(const AppState* state, const EnemyWave& wave);   // 場上是不是已經滿了
};

enum class GameResult { Playing, Lost, Won };

struct AppState {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;

    // 座標都用高 1080 來算，SDL 會自己縮放
    float SCREEN_W = 1920.0f;         // 會依螢幕比例改，在 updateLayout
    const float SCREEN_H = 1080.0f;
    const float WORLD_W  = 5000.0f;
    const float sky_y    = 260.0f;

    // 塔的位置，背景也是照這個距離畫的
    static const int TOWER_COUNT = 5;
    const float FIRST_TOWER_X = 100.0f;
    const float TOWER_GAP     = 1200.0f;
    const float MAP_MARGIN    = 40.0f;    // 鏡頭可以超出地圖一點，不然兩邊的塔會被切到

    SDL_FRect camera = {0, 0, 800, 600};
    float cameraSpeed = 500.0f;

    // ===== 可以調的數值都在這裡 =====
    static const bool FULLSCREEN = true;   // false = 1200x675 的視窗，debug 比較方便
    float worldZoom = 2.0f;                // 戰場放大幾倍，UI 不會變
    float groundVisible = 40.0f;           // UI 上面露出多少地板
    static const int BTN_COUNT = 10;       // 召喚按鈕幾個（1~9, 0）
    static_assert(BTN_COUNT >= 2 && BTN_COUNT <= 10, "BTN_COUNT must be 2 ~ 10");

    // 測試用，按 z x c v b n m , . / l k j 叫敵人，正式玩要改 false
    static const bool ENEMY_KEYS = true;

    // 作弊用，W 上一關、S 下一關，正式玩要改 false
    static const bool STAGE_KEYS = true;

    static const Uint64 BANNER_MS = 5000;  // 關卡名稱顯示多久 (ms)

    // 音量，0 = 沒聲音，1 = 原本大小
    float musicVolume  = 0.80f;            // 音樂
    float buttonVolume = 0.40f;            // 按鈕
    float hitVolume    = 0.50f;            // 受傷
    float offscreenHit = 0.30f;            // 畫面外的受傷聲要小一點，0 = 沒聲音
    float musicLoopSec = 176.6f;           // 播到這裡就重播，因為這首最後兩秒沒聲音（0 = 整首播完）

    // 角色數值，我方跟敵方共用
    static const int SLOT_COUNT = 13;
    UnitSlot unitSlots[SLOT_COUNT] = {
        // kind, { maxHp, atk, canHitGnd, canHitSky, isAoE, triggerRange, windupMs, cooldownMs, speed, height }, 我方顏色, 敵方顏色, w, h, offset, length, projSpd, splash, 丟的東西, 特效
        // w h 是碰撞的大小，跟圖裡的身體差不多
        { UnitKind::Melee,      { 150, 33, true,  false, false,  30.0f, 250,  600, 150.0f, gnd  }, {255,  60,  60, 255}, { 60, 180, 220, 255}, 100.f,  80.f, 0.0f,  35.0f,   0.0f,  0.0f, ART_NONE,    FX_NONE }, // 按鈕 1 Ubike
        { UnitKind::Archer,     {  70, 25, true,  false, false, 220.0f, 300,  700, 120.0f, gnd  }, {255, 170,  60, 255}, { 90, 210, 230, 255},  44.f, 108.f, 0.0f,   0.0f, 650.0f,  0.0f, ART_LAPTOP,  FX_NONE }, // 按鈕 2 學生，丟筆電
        { UnitKind::Archer,     {  70, 25, true,  true,  false, 140.0f, 300,  700, 120.0f, sky  }, {160, 255, 140, 255}, {255, 190,  90, 255},  84.f,  72.f, 0.0f,   0.0f, 650.0f,  0.0f, ART_FEATHER, FX_NONE }, // 按鈕 3 大笨鳥，射羽毛
        { UnitKind::Archer,     {  75, 40, true,  true,  true,  380.0f, 600, 1500, 100.0f, gnd  }, {200,  90, 255, 255}, {140, 120, 255, 255},  70.f,  92.f, 0.0f,   0.0f, 650.0f, 65.0f, ART_ITEMS,   FX_NONE }, // 按鈕 4 行李箱
        { UnitKind::Melee,      { 180, 40, true,  false, false,  30.0f, 250,  600, 250.0f, gnd  }, {220,  90,  90, 255}, { 80, 160, 210, 255}, 150.f,  84.f, 0.0f,  35.0f,   0.0f,  0.0f, ART_NONE,    FX_NONE }, // 按鈕 5 火車頭
        { UnitKind::Lightning,  { 100, 45, true,  true,  true,  420.0f, 700, 2000, 100.0f, sky  }, {255, 230,  80, 255}, {220, 140, 255, 255},  90.f,  60.f, 300.0f, 120.0f, 0.0f,  0.0f, ART_NONE,    FX_NONE }, // 按鈕 6 藍鵲
        { UnitKind::Melee,      { 450, 55, true,  false, true,   40.0f, 500, 1200, 110.0f, gnd  }, {255,  60, 110, 255}, { 60, 150, 200, 255}, 180.f, 150.f, 0.0f,  55.0f,   0.0f,  0.0f, ART_NONE,    FX_SHOCKWAVE }, // 按鈕 7 大象
        { UnitKind::Melee,      { 350, 70, true,  true,  false,  35.0f, 250,  600, 150.0f, both }, {100, 220, 255, 255}, {255, 130, 180, 255}, 120.f, 230.f, 0.0f,  40.0f,   0.0f,  0.0f, ART_NONE,    FX_NONE }, // 按鈕 8 長頸鹿，打天空跟打地面動作不一樣
        { UnitKind::Cabbage,    { 280, 55, true,  false, true,   30.0f, 250,  600, 150.0f, gnd  }, {230, 120,  80, 255}, { 90, 190, 210, 255}, 100.f, 100.f, 0.0f, 130.0f, 320.0f,  0.0f, ART_NONE,    FX_NONE }, // 按鈕 9 毛公鼎，length 是白菜飛多遠
        { UnitKind::Shockwave,  {  120, 71, true,  true,  true,  360.0f, 500, 4000, 170.0f, sky  }, { 80, 220, 255, 255}, {255,  90, 150, 255}, 150.f, 130.f, 0.0f,   0.0f, 420.0f,  0.0f, ART_NONE,    FX_NONE }, // 按鈕 0 圖畫
        { UnitKind::Giant,      { 2500, 140, true, true, true,  20.0f, 350,  1200, 150.0f, both }, {255,  60,  60, 255}, { 60, 180, 220, 255}, 150.f, 290.f, 0.0f,  35.0f,   0.0f,  0.0f, ART_NONE,    FX_NONE }, // 熔岩巨人（只有敵方）
        { UnitKind::Superlaser, { 143, 120, true,  false, true, 700.0f, 350,  3000, 150.0f, gnd  }, {255,  60,  60, 255}, { 60, 180, 220, 255}, 120.f,  62.f, 0.0f,  35.0f,   0.0f,  0.0f, ART_NONE,    FX_NONE }, // 小蜥蜴（只有敵方）
        { UnitKind::Archer,     {  217, 60, true,  true,  false, 320.0f, 300,  800, 120.0f, sky  }, {160, 255, 140, 255}, {255, 190,  90, 255}, 180.f, 110.f, 0.0f,   0.0f, 650.0f,  0.0f, ART_BULLET,  FX_NONE }, // 飛碟（只有敵方）
    };

    // 召喚按鈕，順序跟 unitSlots 一樣
    ButtonSlot buttonSlots[BTN_COUNT] = {
        // 價錢, 冷卻(ms)
        { 35,  2500 }, // 1: Ubike
        { 40,  3500 }, // 2: 學生
        { 45,  3500 }, // 3: 大笨鳥
        { 60,  5500 }, // 4: 行李箱
        { 70,  2500 }, // 5: 火車頭
        { 100,  4500 }, // 6: 藍鵲
        { 90,  4000 }, // 7: 大象
        { 95,  3500 }, // 8: 長頸鹿
        { 130, 5500 }, // 9: 毛公鼎
        { 150, 6000 } // 0: 圖畫
    };

    // 角色介紹，順序跟上面一樣，只能打英文，不要超過 155 個字
    UnitInfo unitInfos[BTN_COUNT] = {
        { "Ubike",                                              // 1
          "NTU is full of students pedaling for their lives because class started five minutes ago. Look both ways, or become part of the commute!" },
        { "NTUEE Student",                                      // 2
          "On the way to class at the Hsueh-Hsin Building. When in a bad mood, may share a laptop with classmates. By air. At high speed." },
        { "Sweet Potato",                                       // 3
          "Real name: Gorsachius melanolophus. Nobody can pronounce that, so everyone says Sweet Potato. Spotted all over campus, never in class." },
        { "Lost Suitcase",                                      // 4
          "Forgotten at Taipei Station by nobody knows who. A little faded. Contains lots of expired food and a toothbrush having a bad hair day." },
        { "Chu-Kuang Express",                                  // 5
          "Once Taiwan's top luxury train, the first with air-con and big scenic windows. Rarely seen today, so wave before it runs you over." },
        { "Taiwan Blue Magpie",                                 // 6
          "Found only in Taiwan. Looks like royalty, acts like a gangster. Walk too close to the nest and the whole family dives at your head." },
        { "Elephant",                                           // 7
          "Loves playing in the zoo pool and spraying the visitors. No, you did not order a shower. Yes, you are getting one." },
        { "Giraffe",                                            // 8
          "Extremely proud of being tall, and looks down on everyone. Literally. Pokes short visitors with those long legs, always 'by accident'." },
        { "Mao Gong Ding",                                      // 9
          "A national treasure with 500 characters cast inside, the longest bronze inscription on Earth. Also makes a lovely Jadeite Cabbage stew?" },
        { "Dwelling in the Fuchun Mountains",                   // 0
          "Also a national treasure, but less famous than a cooking pot. Ouch. Spring to winter unrolls in one long scroll, like endless life." },
    };

    // 塔的數值，我方跟敵方共用
    static const int TOWER_SLOT_COUNT = 2;
    TowerSlot towerSlots[TOWER_SLOT_COUNT] = {
        // { maxHp, atk, canHitGnd, canHitSky, isAoE, triggerRange, windupMs, cooldownMs, speed, height }, 我方顏色, 敵方顏色, w, h, 可不可以佔領
        { {  600, 0, false, false, false, 0.0f, 0, 0, 0.0f, both }, { 80, 160, 255, 255}, {200,  70,  70, 255}, 160.f, 270.f, true  }, // 0: 小塔，可以佔領
        { { 1200, 0, false, false, false, 0.0f, 0, 0, 0.0f, both }, { 50, 120, 230, 255}, {170,  40,  40, 255}, 160.f, 270.f, false }, // 1: 主塔，不能佔領
    };

    // 每一關什麼時候出什麼敵人，秒數從那一關開始算
    static const int STAGE_COUNT = 4;       // 第 n 關要打下第 n 座塔
    vector<EnemyWave> enemyWaves[STAGE_COUNT] = {
        // { 角色, 第幾秒出第一隻, 之後幾秒一隻（0 = 只出一隻）, 場上最多幾隻（0 = 沒限制） }
        {   // 第 1 關 北車
            { UNIT_TRAIN,    5.0f,  4.5f, 4 },
            { UNIT_LUGGAGE, 12.0f, 6.0f, 3 },
        },
        {   // 第 2 關 動物園
            { UNIT_MAGPIE,    10.0f,  15.0f, 6  },
            { UNIT_ELEPHANT, 0.0f, 4.0f, 2 },
            { UNIT_GIRAFFE, 5.0f, 5.0f, 2 },
        },
        {   // 第 3 關 故宮
            { UNIT_CAULDRON,   5.0f,  4.0f, 2 },
            { UNIT_PAINTING,  8.0f, 5.0f, 1 },
        },
        {   // 第 4 關 大屯火山
            { UNIT_GIANT,    2.0f,  1.0f, 1 },
            { UNIT_LIZARD, 8.0f, 20.0f, 2 },
            { UNIT_UFO, 6.0f, 20.0f, 2 },
        },
    };
    Wallet wallet = Wallet(50, 1000, 20.0f);    // 開局的錢、上限、每秒多少
    // ==============================

    GameUI ui = GameUI(buttonSlots, BTN_COUNT);

    // 關卡
    int   unlockedByStage[STAGE_COUNT] = {3, 5, 8, 10};             // 每一關可以用幾個角色
    float moneyByStage[STAGE_COUNT]    = {1.0f, 1.2f, 1.5f, 2.0f};   // 每一關錢的倍率
    int stage = 1;
    int bestStage = 1;                                  // 最遠打到第幾關，解鎖過的角色塔被搶走也還能用
    EnemySpawner spawner;
    GameResult result = GameResult::Playing;
    Uint64 bannerUntil = 0;                             // 關卡名稱要顯示到什麼時候
    bool isUnlocked(int slot) const { return slot < unlockedByStage[bestStage - 1]; }

    SDL_FRect ground = {0, GROUND_Y, WORLD_W + SCREEN_W, 100};
    vector<Unit*> ally;
    vector<Unit*> enemy;
    vector<Projectile*> allyProjectiles;
    vector<Projectile*> enemyProjectiles;
    vector<Unit*> retreating;                           // 換關時正在撤退的敵人，只是畫出來而已，打不到

    unique_ptr<Assets> assets;                          // 圖片
    unique_ptr<AudioManager> audio;                     // 音樂和音效
    EffectManager effects;

    Uint64 last = 0;
};

// 找最前面還活著的塔，角色從那裡出來
float getSpawnX(const AppState* state, bool isGood, float unitW) {
    const vector<Unit*>& list = isGood ? state->ally : state->enemy;
    const Tower* frontTower = nullptr;

    for (const auto* u : list) {
        const auto* tower = dynamic_cast<const Tower*>(u);
        if (!tower || tower->isDead()) continue;

        if (!frontTower) {
            frontTower = tower;
        } else if (isGood && tower->centerX() > frontTower->centerX()) {
            frontTower = tower; // 我方越右邊越前面
        } else if (!isGood && tower->centerX() < frontTower->centerX()) {
            frontTower = tower; // 敵方越左邊越前面
        }
    }

    if (frontTower) {
        // 從塔前面走出來
        return isGood ? frontTower->centerX() : frontTower->centerX() - unitW;
    }
    return isGood ? state->FIRST_TOWER_X : (state->WORLD_W - state->FIRST_TOWER_X);
}

// 召喚角色，我方敵方都用這個
Unit* spawnUnit(AppState* state, int slotIdx, bool isGood) {
    if (slotIdx < 0 || slotIdx >= AppState::SLOT_COUNT) return nullptr;
    const UnitSlot& slot = state->unitSlots[slotIdx];
    const STATS& st = slot.stats;
        
    Unit* u = nullptr;
    if (slot.kind == UnitKind::Melee) {
        Melee* m = new Melee(st, isGood, slot.hitOffset, slot.hitLength);
        m->zoneEffect = slot.zoneEffect;
        u = m;
    } else if (slot.kind == UnitKind::Archer) {
        Archer* a = new Archer(st, isGood, slot.projSpeed, slot.splashRadius);
        a->projectileArt = slot.projArt;
        u = a;
    }
    else if (slot.kind == UnitKind::Cabbage) {
        u = new CabbageThrower(st, isGood, slot.hitLength, slot.projSpeed);
    }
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
        u = new Superlaser(st, isGood, state->TOWER_GAP);   // 雷射最多打一關的距離
    }

    float spawnX = getSpawnX(state, isGood, slot.w);
    float spawnY = (st.height == sky) ? state->sky_y : (state->ground.y - slot.h);
    u->rect   = {spawnX, spawnY, slot.w, slot.h};
    u->color  = isGood ? slot.allyColor : slot.enemyColor;
    u->slot    = slotIdx;
    u->art     = &state->assets->characters[slotIdx];
    u->effects = &state->effects;
    u->anim.loop(Clip::Walk, SDL_GetTicks(), 90);

    if (isGood) state->ally.push_back(u);
    else        state->enemy.push_back(u);
    return u;
}

void EnemySpawner::start(const vector<EnemyWave>& stageWaves) {
    timers.clear();
    for (const EnemyWave& wave : stageWaves) timers.push_back({wave, wave.firstSec});
}

bool EnemySpawner::isFull(const AppState* state, const EnemyWave& wave) {
    if (wave.maxAlive <= 0) return false;
    int alive = 0;
    for (const Unit* u : state->enemy) {
        if (u->slot == wave.unit && !u->isDead()) alive++;
    }
    return alive >= wave.maxAlive;
}

void EnemySpawner::update(AppState* state, float dt) {
    for (Timer& timer : timers) {
        if (timer.done || isFull(state, timer.wave)) continue;   // 滿了就先不倒數
        timer.left -= dt;
        if (timer.left > 0.0f) continue;
        spawnUnit(state, timer.wave.unit, false);
        if (timer.wave.everySec > 0.0f) timer.left += timer.wave.everySec;
        else                            timer.done = true;
    }
}

// 建塔，place 是第幾個地點
Tower* spawnTower(AppState* state, int slotIdx, int place, bool isGood) {
    if (slotIdx < 0 || slotIdx >= AppState::TOWER_SLOT_COUNT) return nullptr;
    const TowerSlot& slot = state->towerSlots[slotIdx];

    Tower* t = new Tower(slot.stats, isGood, slot.capturable, slot.allyColor, slot.enemyColor, place);
    float center = state->FIRST_TOWER_X + state->TOWER_GAP * place;
    t->rect    = { center - slot.w * 0.5f, state->ground.y - slot.h, slot.w, slot.h };
    t->newArt  = &state->assets->towers[place];
    t->ruinArt = &state->assets->ruins[place];
    t->effects = &state->effects;

    if (isGood) state->ally.push_back(t);
    else        state->enemy.push_back(t);
    return t;
}

// 把被打爆的小塔換成另一邊的，放到 out（不用 delete）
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

// 小塔被誰打爆就變成誰的
void handleTowerCaptures(AppState* state) {
    vector<Unit*> toAlly;
    vector<Unit*> toEnemy;

    extractCaptured(state->enemy, true,  toAlly);
    extractCaptured(state->ally,  false, toEnemy);

    for (Unit* u : toAlly)  state->ally.push_back(u);
    for (Unit* u : toEnemy) state->enemy.push_back(u);
}

// --- 關卡 ---

Tower* findTower(const AppState* state, int place) {
    for (const vector<Unit*>* list : {&state->ally, &state->enemy}) {
        for (Unit* u : *list) {
            Tower* t = dynamic_cast<Tower*>(u);
            if (t && t->place == place) return t;
        }
    }
    return nullptr;
}

// 過關時剩下的敵人往回跑
void retreatUnits(AppState* state, vector<Unit*>& units, Uint64 now) {
    vector<Unit*> stay;
    for (Unit* u : units) {
        if (u->isTower() || u->isDead()) { stay.push_back(u); continue; }
        u->retreatStart = now;
        u->anim.loop(Clip::Walk, now, 70);
        state->retreating.push_back(u);
    }
    units = stay;
}

const Uint64 RETREAT_MS = 1500;

void updateRetreating(AppState* state, float dt, Uint64 now) {
    for (Unit* u : state->retreating) u->rect.x -= u->direction() * 320.0f * dt;
    state->retreating.erase(remove_if(state->retreating.begin(), state->retreating.end(), [now](Unit* u) {
        if (now - u->retreatStart < RETREAT_MS) return false;
        delete u;
        return true;
    }), state->retreating.end());
}

// 看佔領幾座塔來決定第幾關，順便看有沒有贏或輸
void updateStage(AppState* state, Uint64 now) {
    int captured = 0;
    while (captured < AppState::STAGE_COUNT - 1 && findTower(state, captured + 1)->isGood) captured++;

    int newStage = captured + 1;
    if (newStage != state->stage) {
        bool forward = newStage > state->stage;
        bool reachedNewStage = newStage > state->bestStage;
        state->stage = newStage;
        state->bestStage = max(state->bestStage, newStage);
        state->bannerUntil = now + AppState::BANNER_MS;
        state->wallet.setMultiplier(state->moneyByStage[newStage - 1]);
        if (reachedNewStage)
            state->spawner.start(state->enemyWaves[newStage - 1]);   // 第一次到新的關卡才換派兵表，塔被搶回去也不會變回舊的
        if (forward) retreatUnits(state, state->enemy, now);   // 打下城堡後敵人全部撤退
    }

    // 主塔被打爆就結束了
    Tower* home = findTower(state, 0);
    Tower* last = findTower(state, AppState::TOWER_COUNT - 1);
    if (!home->isDead() && !last->isDead()) return;
    state->result = home->isDead() ? GameResult::Lost : GameResult::Won;
    Tower* fallen = home->isDead() ? home : last;
    fallen->playChangeEffect(now);
    state->camera.x = fallen->centerX() - state->camera.w * 0.5f;                                    // 鏡頭移到被打爆的塔
}

void clearBattle(AppState* state) {
    for (vector<Unit*>* list : {&state->ally, &state->enemy, &state->retreating}) {
        for (Unit* u : *list) delete u;
        list->clear();
    }
    for (vector<Projectile*>* list : {&state->allyProjectiles, &state->enemyProjectiles}) {
        for (Projectile* p : *list) delete p;
        list->clear();
    }
    state->effects.clear();
}

// 從第 1 關開始
void startGame(AppState* state) {
    clearBattle(state);
    state->stage  = 1;
    state->bestStage = 1;
    state->result = GameResult::Playing;
    state->wallet.reset();
    state->spawner.start(state->enemyWaves[0]);
    state->ui.reset();
    state->camera.x = -state->MAP_MARGIN;
    state->bannerUntil = SDL_GetTicks() + AppState::BANNER_MS;

    spawnTower(state, 1, 0, true);                                   // 台大，我方主塔
    for (int i = 1; i < AppState::TOWER_COUNT - 1; i++) spawnTower(state, 0, i, false);
    spawnTower(state, 1, AppState::TOWER_COUNT - 1, false);          // 大屯火山，敵方主塔
}

// 作弊用，直接跳到第 n 關，前面的塔都變我方的
void jumpToStage(AppState* state, int stage) {
    if (stage < 1 || stage > AppState::STAGE_COUNT) return;   // 沒有這一關
    startGame(state);
    for (int i = 1; i < stage; i++) findTower(state, i)->currentHp = 0;   // 前面的塔直接當作打爆了
    handleTowerCaptures(state);
    updateStage(state, SDL_GetTicks());
    state->camera.x = state->FIRST_TOWER_X + state->TOWER_GAP * (stage - 1) - 100.0f;
}

// 算鏡頭和 UI 的位置，一開始和視窗大小改變時會呼叫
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

// --- UIElement ---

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

// --- Button ---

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

// --- SummonButton ---

float SummonButton::cooldownProgress(Uint64 now) const {
    if (!used || cooldownMs == 0) return 1.0f;
    return min(1.0f, (float)(now - lastPress) / (float)cooldownMs);
}

void SummonButton::onPress(AppState* state) {
    Uint64 now = SDL_GetTicks();
    bool ready = state->isUnlocked(slot) && cooldownProgress(now) >= 1.0f;
    if (!ready || !state->wallet.spend(state->buttonSlots[slot].cost)) {   // 錢不夠的話不會進入冷卻
        state->audio->play(SOUND_DENY, state->buttonVolume);
        return;
    }
    state->audio->play(SOUND_BUTTON, state->buttonVolume);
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

    // 背景和冷卻的進度條
    drawBox(renderer, {35, 45, 70, 255}, {35, 45, 70, 255});
    SDL_FRect bar = { rect.x, rect.y, rect.w * progress, rect.h };
    if (usable && isHovered()) SDL_SetRenderDrawColor(renderer, 100, 180, 255, 255);
    else if (usable)           SDL_SetRenderDrawColor(renderer, 50, 120, 220, 255);
    else                       SDL_SetRenderDrawColor(renderer, 60, 100, 160, 255);
    SDL_RenderFillRect(renderer, &bar);

    // 還沒解鎖
    if (!state->isUnlocked(slot)) {
        drawBox(renderer, {22, 26, 38, 255}, {60, 66, 84, 255});
        drawText(renderer, rect.x + 6.0f, rect.y + 6.0f, 2.0f, {110, 116, 134, 255}, to_string((slot + 1) % 10));
        drawText(renderer, rect.x + rect.w * 0.5f - 32.0f, rect.y + rect.h * 0.5f - 8.0f, 2.0f, {110, 116, 134, 255}, "LOCK");
        return;
    }

    // 角色的圖，右邊留給價錢，不能按時變暗
    SDL_FRect iconArea = { rect.x + rect.w * 0.14f, rect.y + 8.0f, rect.w * 0.55f, rect.h - 16.0f };
    state->assets->characters[slot].sheet.drawIcon(renderer, iconArea, usable ? 255 : 130);

    // 左上按鍵、右下價錢、右上剩幾秒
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

// --- MoneyPanel / InfoPanel ---

void MoneyPanel::render(SDL_Renderer* renderer, const AppState* state, Uint64) const {
    drawBox(renderer, {0, 0, 0, 255}, {90, 200, 200, 255});
    float right = rect.x + rect.w - 12.0f;
    drawText(renderer, right, rect.y + 14.0f, 4.0f, WHITE, "$" + to_string(state->wallet.getMoney()), true);
    drawText(renderer, right, rect.y + 56.0f, 2.0f, {170, 170, 170, 255}, "/" + to_string(state->wallet.getMax()), true);
}

vector<string> InfoPanel::wrapText(const string& text, size_t maxChars) {
    vector<string> lines;
    size_t start = 0;
    while (text.size() - start > maxChars) {
        size_t space = text.rfind(' ', start + maxChars);
        if (space == string::npos || space <= start) space = start + maxChars;   // 沒有空格就直接切
        lines.push_back(text.substr(start, space - start));
        start = space;
        if (text[start] == ' ') start++;
    }
    lines.push_back(text.substr(start));
    return lines;
}

// 畫一個數值，上面標題下面數字
void InfoPanel::drawStat(SDL_Renderer* renderer, float offsetX, const string& label, const string& value, SDL_Color color) const {
    drawText(renderer, rect.x + offsetX, rect.y + 24.0f, 2.0f, {150, 156, 170, 255}, label);
    drawText(renderer, rect.x + offsetX, rect.y + 50.0f, 3.0f, color, value);
}

void InfoPanel::render(SDL_Renderer* renderer, const AppState* state, Uint64) const {
    int slot = state->ui.hoveredSlot();
    if (slot < 0) return;
    drawBox(renderer, {0, 0, 0, 255}, WHITE);

    const SDL_Color GOLD = {255, 232, 150, 255}, SKY_BLUE = {130, 205, 255, 255}, EARTH = {226, 176, 112, 255};
    const float TEXT_X = 740.0f, SCALE = 2.0f;

    // 左邊是數值，直接從 unitSlots 拿，所以改數值這裡也會變
    const STATS& st = state->unitSlots[slot].stats;
    bool flying = st.height == sky;
    drawStat(renderer,  20.0f, "TYPE", flying ? "AIR" : "GROUND", flying ? SKY_BLUE : EARTH);
    drawStat(renderer, 190.0f, "ATK", to_string(st.atk), WHITE);
    drawStat(renderer, 280.0f, "DAMAGE", st.isAoE ? "AREA" : "SINGLE", WHITE);
    if (st.canHitGnd && st.canHitSky) drawStat(renderer, 450.0f, "TARGET", "BOTH", GOLD);
    else if (st.canHitSky)            drawStat(renderer, 450.0f, "TARGET", "AIR", SKY_BLUE);
    else                              drawStat(renderer, 450.0f, "TARGET", "GROUND", EARTH);
    drawStat(renderer, 620.0f, "HP", to_string(st.maxHp), WHITE);

    SDL_SetRenderDrawColor(renderer, 90, 96, 112, 255);
    SDL_RenderLine(renderer, rect.x + TEXT_X - 18.0f, rect.y + 12.0f, rect.x + TEXT_X - 18.0f, rect.y + rect.h - 12.0f);

    // 右邊是名字和介紹，行數多的話行距會變小
    const UnitInfo& info = state->unitInfos[slot];
    size_t maxChars = (size_t)((rect.w - TEXT_X - 16.0f) / (SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE * SCALE));
    vector<string> lines = wrapText(info.text, maxChars);
    float lineH = min(21.0f, (rect.h - 16.0f) / (lines.size() + 1));
    float y = rect.y + (rect.h - lineH * (lines.size() + 1)) * 0.5f + 2.0f;
    drawText(renderer, rect.x + TEXT_X, y, SCALE, GOLD, info.name);
    for (const string& line : lines) {
        y += lineH;
        drawText(renderer, rect.x + TEXT_X, y, SCALE, WHITE, line);
    }
}

// --- StageBanner ---

void StageBanner::render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const {
    // 地點名稱，第 n 關是從第 n-1 個打到第 n 個
    static const char* PLACE_NAMES[AppState::TOWER_COUNT] = {
        "NTU Hsueh-Hsin Building", "Taipei Station", "Taipei Zoo", "Palace Museum", "Datun Volcano"
    };
    const string ARROW_GAP = "    ";   // 中間空 4 格畫箭頭
    string title, hint;
    int arrowAt = -1;                  // 箭頭在第幾個字，-1 = 不用畫
    if (state->result == GameResult::Lost)     { title = "GAME OVER"; hint = "PRESS ENTER TO RESTART"; }
    else if (state->result == GameResult::Won) { title = "YOU SAVED DATUN VOLCANO!"; hint = "PRESS ENTER TO RESTART"; }
    else if (now < state->bannerUntil) {
        title   = "STAGE " + to_string(state->stage);
        hint    = PLACE_NAMES[state->stage - 1];
        arrowAt = (int)hint.size();
        hint   += ARROW_GAP + PLACE_NAMES[state->stage];
    }
    else return;

    auto textW = [](const string& text, float scale) { return text.size() * SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE * scale; };
    float cx = rect.x + rect.w * 0.5f;
    SDL_FRect band = { rect.x, rect.y, rect.w, rect.h };
    SDL_SetRenderDrawColor(renderer, 16, 18, 30, 170);
    SDL_RenderFillRect(renderer, &band);
    drawText(renderer, cx - textW(title, 8.0f) * 0.5f, rect.y + 34.0f, 8.0f, {255, 232, 150, 255}, title);
    const float SCALE = 4.0f;
    float hintX = cx - textW(hint, SCALE) * 0.5f, hintY = rect.y + 122.0f;
    drawText(renderer, hintX, hintY, SCALE, WHITE, hint);

    // 字型沒有箭頭，所以用方塊拼一個
    if (arrowAt >= 0) {
        float gapX = hintX + (arrowAt + ARROW_GAP.size() * 0.5f) * SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE * SCALE;   // 空格的中間
        float midY = hintY + 3.5f * SCALE;
        SDL_FRect line = { gapX - 8.0f * SCALE, midY - SCALE, 13.0f * SCALE, 2.0f * SCALE };
        SDL_SetRenderDrawColor(renderer, 255, 232, 150, 255);
        SDL_RenderFillRect(renderer, &line);
        for (int i = 0; i < 4; i++) {
            SDL_FRect part = { gapX + (7.0f - i) * SCALE, midY - (1.0f + i) * SCALE, SCALE, (2.0f + 2.0f * i) * SCALE };
            SDL_RenderFillRect(renderer, &part);
        }
    }
}

// --- Wallet ---

bool Wallet::spend(int cost) {
    if (!canAfford(cost)) return false;
    money -= cost;
    return true;
}

// --- GameUI ---

GameUI::GameUI(const ButtonSlot* slots, int count) {
    const SDL_Scancode summonKeys[10] = {
        SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4, SDL_SCANCODE_5,
        SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9, SDL_SCANCODE_0
    };
    for (int i = 0; i < count; i++) {
        summonBtns.push_back(new SummonButton(i, summonKeys[i], slots[i].cooldownMs));
    }
    moneyPanel = new MoneyPanel();
    infoPanel  = new InfoPanel();
    banner     = new StageBanner();

    for (SummonButton* b : summonBtns) elements.push_back(b);
    elements.push_back(moneyPanel);
    elements.push_back(infoPanel);
    elements.push_back(banner);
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
    }
    moneyPanel->setRect({ startX + btnsW + MONEY_GAP, top, MONEY_W, BTN_H });

    float infoW = max(totalW, 810.0f);
    infoPanel->setRect({ (screenW - infoW) * 0.5f, top + 103.0f, infoW, 100.0f });
    banner->setRect({ 0, 18.0f, screenW, 180.0f });
}

void GameUI::reset() {
    for (SummonButton* b : summonBtns) b->reset();
}

void GameUI::handleEvent(AppState* state, const SDL_Event* event) {
    for (SummonButton* b : summonBtns) {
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

    // 載入圖片
    state->assets = make_unique<Assets>();
    state->assets->load(state->renderer);
    state->effects.setAssets(state->assets.get());

    // 載入音效，播音樂
    state->audio = make_unique<AudioManager>();
    state->audio->playMusic("The_Datun_Siege.mp3", state->musicVolume, state->musicLoopSec);

    updateLayout(state);
    startGame(state);
    state->last = SDL_GetTicks();

    return SDL_APP_CONTINUE;
}

// Event
SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event) {
    auto* state = static_cast<AppState*>(appstate);

    if (event->type == SDL_EVENT_QUIT)
        return SDL_APP_SUCCESS;

    // 全螢幕沒有叉叉，按 ESC 離開
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.scancode == SDL_SCANCODE_ESCAPE)
        return SDL_APP_SUCCESS;
    if (event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
        updateLayout(state);

    SDL_ConvertEventToRenderCoordinates(state->renderer, event);
    // 結束後按 Enter 重來
    if (state->result != GameResult::Playing) {
        if (event->type == SDL_EVENT_KEY_DOWN && event->key.scancode == SDL_SCANCODE_RETURN) startGame(state);
        return SDL_APP_CONTINUE;
    }

    state->ui.handleEvent(state, event);

    // 作弊用，W 上一關、S 下一關
    if (AppState::STAGE_KEYS && event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat) {
        if (event->key.scancode == SDL_SCANCODE_W)            jumpToStage(state, state->stage - 1);
        if (event->key.scancode == SDL_SCANCODE_S)            jumpToStage(state, state->stage + 1);
    }

    // 測試用，按鍵叫敵人，不用錢也沒有冷卻
    if (AppState::ENEMY_KEYS && event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat) {
        if (event->key.scancode == SDL_SCANCODE_Z)            spawnUnit(state, UNIT_UBIKE, false);
        if (event->key.scancode == SDL_SCANCODE_X)            spawnUnit(state, UNIT_STUDENT, false);
        if (event->key.scancode == SDL_SCANCODE_C)            spawnUnit(state, UNIT_BIRD, false);
        if (event->key.scancode == SDL_SCANCODE_V)            spawnUnit(state, UNIT_LUGGAGE, false);
        if (event->key.scancode == SDL_SCANCODE_B)            spawnUnit(state, UNIT_TRAIN, false);
        if (event->key.scancode == SDL_SCANCODE_N)            spawnUnit(state, UNIT_MAGPIE, false);
        if (event->key.scancode == SDL_SCANCODE_M)            spawnUnit(state, UNIT_ELEPHANT, false);
        if (event->key.scancode == SDL_SCANCODE_COMMA)        spawnUnit(state, UNIT_GIRAFFE, false);
        if (event->key.scancode == SDL_SCANCODE_PERIOD)       spawnUnit(state, UNIT_CAULDRON, false);
        if (event->key.scancode == SDL_SCANCODE_SLASH)        spawnUnit(state, UNIT_PAINTING, false);
        if (event->key.scancode == SDL_SCANCODE_L)            spawnUnit(state, UNIT_GIANT, false);
        if (event->key.scancode == SDL_SCANCODE_K)            spawnUnit(state, UNIT_LIZARD, false);
        if (event->key.scancode == SDL_SCANCODE_J)            spawnUnit(state, UNIT_UFO, false);
    }

    return SDL_APP_CONTINUE;
}

// 刪掉死掉或走出地圖的角色，塔不刪
void removeUnits(AppState* state, vector<Unit*>& units, Uint64 now) {
    units.erase(remove_if(units.begin(), units.end(), [state, now](Unit* u) {
        bool dead = u->isDead() && u->removeWhenDead();
        bool outside = u->isGood ? u->rect.x > state->WORLD_W : u->rect.x + u->rect.w < 0.0f;
        if (!dead && !outside) return false;
        if (dead && u->art) {
            state->effects.add(make_unique<FadeEffect>(*u->art, u->anim, u->centerX(), u->footY(), u->isGood, now));
            state->effects.play(FX_DEATH, u->centerX(), u->centerY(), now);
        }
        delete u;
        return true;
    }), units.end());
}

void removeExpired(vector<Projectile*>& projectiles) {
    projectiles.erase(remove_if(projectiles.begin(), projectiles.end(), [](Projectile* p) {
        if (!p->expired) return false;
        delete p;
        return true;
    }), projectiles.end());
}

// 剛被打到的角色播特效和音效
void playHitEffects(AppState* state, vector<Unit*>& units, Uint64 now) {
    for (Unit* u : units) {
        if (!u->justHit) continue;
        u->justHit = false;
        float x = u->frontX() - u->direction() * min(u->rect.w * 0.25f, 30.0f);
        float low = u->isTower() ? 110.0f : u->rect.h * 0.7f;               // 塔太高了，特效畫在靠近地面的地方
        float y = u->rect.y + u->rect.h - low * (0.5f + getRandomIndex(50) / 100.0f);
        state->effects.play(FX_HIT, x, y, now);

        bool visible = x >= state->camera.x && x <= state->camera.x + state->camera.w;
        float volume = state->hitVolume * (visible ? 1.0f : state->offscreenHit);
        state->audio->play(u->isTower() ? SOUND_HIT_TOWER : SOUND_HIT, volume, true);
    }
}

void updateBattle(AppState* state, float dt, Uint64 now) {
    state->wallet.update(dt);
    state->spawner.update(state, dt);

    updateUnits(state->ally, state->enemy, state->allyProjectiles, dt, now);
    updateUnits(state->enemy, state->ally, state->enemyProjectiles, dt, now);
    updateProjectiles(state->allyProjectiles, state->enemy, state->effects, dt, now);
    updateProjectiles(state->enemyProjectiles, state->ally, state->effects, dt, now);
    playHitEffects(state, state->ally, now);
    playHitEffects(state, state->enemy, now);

    // 小塔被打爆就換邊，再看有沒有過關
    handleTowerCaptures(state);
    updateStage(state, now);

    removeUnits(state, state->ally, now);
    removeUnits(state, state->enemy, now);
    removeExpired(state->allyProjectiles);
    removeExpired(state->enemyProjectiles);
}

// 先畫的在後面：背景、塔、卷軸、角色、投射物、特效
void renderBattle(SDL_Renderer* renderer, const AppState* state, Uint64 now) {
    const SDL_FRect& camera = state->camera;
    state->assets->background.render(renderer, camera, state->ground.y, state->FIRST_TOWER_X, state->TOWER_GAP);

    auto drawUnits = [&](bool towers) {
        for (const vector<Unit*>* list : {&state->ally, &state->enemy}) {
            for (const Unit* u : *list) {
                if (u->isTower() == towers) u->renderBody(renderer, camera, now);
            }
        }
    };
    drawUnits(true);
    state->effects.render(renderer, camera, now, true);

    for (const Unit* u : state->retreating) {                                    // 撤退的敵人，轉身跑走然後淡出
        float left = 1.0f - (float)(now - u->retreatStart) / (float)RETREAT_MS;
        Uint8 alpha = (Uint8)(255 * SDL_clamp(left * 2.5f, 0.0f, 1.0f));
        u->art->draw(renderer, u->anim, now, u->centerX() - camera.x, u->footY() - camera.y, !u->isGood, {255, 255, 255, alpha});
    }
    drawUnits(false);

    for (const vector<Unit*>* list : {&state->ally, &state->enemy}) {
        for (const Unit* u : *list) u->renderAttackEffect(renderer, camera, now);
    }
    for (const vector<Projectile*>* list : {&state->allyProjectiles, &state->enemyProjectiles}) {
        for (const Projectile* p : *list) renderProjectile(renderer, p, *state->assets, camera, now);
    }
    state->effects.render(renderer, camera, now, false);

    for (const vector<Unit*>* list : {&state->ally, &state->enemy}) {
        for (const Unit* u : *list) renderHpBar(renderer, u, camera);
    }
}

// Update & Render
SDL_AppResult SDL_AppIterate(void* appstate) {
    auto* state = static_cast<AppState*>(appstate);

    // 1. Delta Time
    Uint64 now = SDL_GetTicks();
    float dt = min((now - state->last) / 1000.0f, 0.05f);   // 視窗卡住時 dt 會很大，角色會瞬間跑很遠，所以限制一下
    state->last = now;

    // 2. 鏡頭移動
    const bool* keys = SDL_GetKeyboardState(nullptr);
    if (keys[SDL_SCANCODE_A]) state->camera.x -= state->cameraSpeed * dt;
    if (keys[SDL_SCANCODE_D]) state->camera.x += state->cameraSpeed * dt;
    state->camera.x = SDL_clamp(state->camera.x, -state->MAP_MARGIN, max(0.0f, state->WORLD_W + state->MAP_MARGIN - state->camera.w));

    // 3. 更新遊戲，結束後就不動了
    if (state->result == GameResult::Playing) updateBattle(state, dt, now);
    updateRetreating(state, dt, now);
    state->effects.update(now);

    // 4. 畫圖
    SDL_Renderer* renderer = state->renderer;
    SDL_SetRenderDrawColor(renderer, 30, 30, 40, 255);
    SDL_RenderClear(renderer);

    // 戰場要放大
    SDL_SetRenderScale(renderer, state->worldZoom, state->worldZoom);
    renderBattle(renderer, state, now);

    // UI 不用放大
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
        clearBattle(state);
        state->audio.reset();
        state->assets.reset();        // 圖片要比 renderer 先刪
        if (state->renderer) SDL_DestroyRenderer(state->renderer);
        if (state->window)   SDL_DestroyWindow(state->window);
        delete state;
    }
}
