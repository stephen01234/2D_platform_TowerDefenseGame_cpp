#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <vector>
#include <algorithm>
#include <random>
#include <cstdint>
#include <cmath>
#include <cstring>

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

// =====================================================================
// button：可點擊、有冷卻時間的召喚按鈕
//
//   外觀（一個按鈕由下往上疊 5 層，後畫的蓋住先畫的）：
//
//     ┌──────────────────────────┐
//     │1 ← 按鍵編號               │  第 4 層：文字
//     │███████████░░░░░░░░░░░░░░ │  第 1 層：暗色底（░）
//     │████ 角色圖 ███░░░░░░░░░░ │  第 2 層：進度條（█），由左往右長
//     │███████████░░░░░░░░  1.2  │  第 3 層：角色圖示；右下角剩餘秒數
//     └──────────────────────────┘  第 5 層：外框
//
//   冷卻的運作方式：
//     按下時記錄時間 last。之後每一幀計算「已經過多久 ÷ 冷卻總時間」= 進度 (0~1)，
//     進度條寬度 = 按鈕寬 × 進度。進度到 1 → 冷卻結束，可以再按。
// =====================================================================
class button {
public:
    Uint64 last;          // 上一次按下的時間 (ms，來自 SDL_GetTicks())
    SDL_FRect rect;       // 按鈕在「螢幕」上的位置與大小（UI 不受攝影機影響）
    Uint64 CDtime;        // 冷卻時間 (ms)
    bool used = false;    // 還沒按過 → 遊戲一開始就可以按（不然開局要先等一次冷卻）
    const char* text = nullptr;

    button(float x, float y, float w, float h, Uint64 cd = 500)
        : last(0), rect{x, y, w, h}, CDtime(cd) {}

    // 點 (mx, my) 是否在按鈕範圍內
    bool inside(float mx, float my) const {
        return mx >= rect.x && mx < rect.x + rect.w
            && my >= rect.y && my < rect.y + rect.h;
    }

    // 這個事件是不是「在按鈕上按下滑鼠左鍵」
    bool pressed(SDL_Event* event) {
        return event->type == SDL_EVENT_MOUSE_BUTTON_DOWN
            && event->button.button == SDL_BUTTON_LEFT
            && inside(event->button.x, event->button.y);
    }

    // 冷卻進度：0 = 剛按下，0.5 = 冷卻一半，1 = 冷卻完成
    //   例：CDtime = 3000ms，按下後過了 750ms → 750 / 3000 = 0.25
    float cooldownProgress(Uint64 now) const {
        if (!used || CDtime == 0) return 1.0f;         // 沒按過或沒有冷卻 → 直接算完成
        Uint64 passed = now - last;                    // 按下後經過幾毫秒
        if (passed >= CDtime) return 1.0f;             // 超過冷卻時間 → 完成（不會超過 1）
        // 兩個整數相除會無條件捨去成 0，所以要先轉成 float 再除
        return static_cast<float>(passed) / static_cast<float>(CDtime);
    }
    bool isReady(Uint64 now) const { return cooldownProgress(now) >= 1.0f; }
    void startCooldown(Uint64 now)  { last = now; used = true; }   // 按下時呼叫：開始冷卻

    // -----------------------------------------------------------------
    // render：畫出整個按鈕，每一幀都在 SDL_AppIterate 裡被呼叫一次
    //   renderer  ：畫圖用的渲染器
    //   now       ：現在時間 (ms)，用來算冷卻進度
    //   icon      ：按鈕上要顯示的角色圖（nullptr = 沒有圖）
    //   iconColor ：沒有圖時，改畫一個這個顏色的小方塊
    //   keyNumber ：左上角要顯示的按鍵編號（1~4）
    // -----------------------------------------------------------------
    void render(SDL_Renderer* renderer, Uint64 now, SDL_Texture* icon, SDL_Color iconColor, int keyNumber) {
        // 取得滑鼠「現在」的位置，用來判斷要不要顯示 hover（滑鼠移到上面）的亮色
        float mx, my;
        SDL_GetMouseState(&mx, &my);
        float progress = cooldownProgress(now);   // 0 ~ 1
        bool ready = progress >= 1.0f;            // true = 可以按

        // ===== 第 1 層：暗色底 =====
        // 先把整個按鈕塗成暗藍色。冷卻中「還沒填滿」的部分，看到的就是這一層
        SDL_SetRenderDrawColor(renderer, 35, 45, 70, 255);
        SDL_RenderFillRect(renderer, &rect);

        // ===== 第 2 層：進度條（由左往右） =====
        // 進度條跟按鈕「左上角一樣、高度一樣」，只有寬度乘上進度：
        //   progress = 0    → 寬 0，看不到進度條（剛按下）
        //   progress = 0.5  → 寬度一半，左半邊亮、右半邊暗
        //   progress = 1    → 寬度 = 整個按鈕，完全蓋住暗色底（冷卻完成）
        // 因為 x 固定在 rect.x、只有 w 在變，所以看起來是從左邊往右長
        SDL_FRect bar = { rect.x, rect.y, rect.w * progress, rect.h };

        // 進度條的顏色有三種狀態（SDL_SetRenderDrawColor 的參數是 R, G, B, A，範圍 0~255）：
        //   可以按 + 滑鼠在上面 → 亮藍 (100, 180, 255)：提示「可以點」
        //   可以按             → 藍色 (50, 120, 220)
        //   冷卻中             → 灰藍 (60, 100, 160)：比可以按時暗，一看就知道還不能按
        if (ready && inside(mx, my)) SDL_SetRenderDrawColor(renderer, 100, 180, 255, 255);
        else if (ready)              SDL_SetRenderDrawColor(renderer, 50, 120, 220, 255);
        else                         SDL_SetRenderDrawColor(renderer, 60, 100, 160, 255);
        SDL_RenderFillRect(renderer, &bar);

        // ===== 第 3 層：角色圖示 =====
        // 圖示放在按鈕裡面、四周留一點空白（左邊多留，避開左上角的編號）
        SDL_FRect iconArea = { rect.x + 14.0f, rect.y + 6.0f, rect.w - 20.0f, rect.h - 12.0f };
        if (icon) {
            // SDL_SetTextureColorMod：畫貼圖時，每個像素的 RGB 都乘上 (c / 255)
            //   c = 255 → 原色；c = 130 → 亮度約剩一半 → 冷卻中的圖示看起來比較暗
            Uint8 c = ready ? 255 : 130;
            SDL_SetTextureColorMod(icon, c, c, c);
            drawTextureFit(renderer, icon, iconArea);      // 等比例縮放、置中畫進 iconArea
            // 一定要改回 255：同一張貼圖也拿來畫戰場上的角色，不改回去角色也會變暗
            SDL_SetTextureColorMod(icon, 255, 255, 255);
        } else {
            // 沒有圖片的角色（3、4 號）：畫一個代表色的小方塊
            // 冷卻中把 RGB 都乘 0.5 → 變暗，跟有圖片時的效果一致
            SDL_FRect box = { rect.x + rect.w * 0.5f - 10.0f, rect.y + 14.0f, 20.0f, 32.0f };
            float k = ready ? 1.0f : 0.5f;
            SDL_SetRenderDrawColor(renderer, (Uint8)(iconColor.r * k), (Uint8)(iconColor.g * k), (Uint8)(iconColor.b * k), 255);
            SDL_RenderFillRect(renderer, &box);
        }

        // ===== 第 4 層：文字（按鍵編號、剩餘秒數） =====
        // SDL_RenderDebugText(renderer, x, y, 字串)：
        //   SDL3 內建的簡易字型，每個字固定 8x8 像素，不需要字型檔、也不需要 SDL3_ttf。
        //   只支援英文、數字、符號（ASCII），不能顯示中文。
        //   顏色用的是目前的 SDL_SetRenderDrawColor。
        //   (x, y) 是第一個字的左上角。
        // 它只吃「字串」，所以數字要先用 SDL_snprintf 轉成字串（用法跟 printf 一樣，
        // 只是結果寫進 buf 而不是印出來；sizeof(buf) 是上限，防止寫爆陣列）。
        char buf[16];
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);     // 文字用白色

        // 左上角：按鍵編號。%d = 整數，例如 keyNumber = 2 → buf = "2"
        // 位置往內縮 4 像素，不要貼著邊框
        SDL_snprintf(buf, sizeof(buf), "%d", keyNumber);
        SDL_RenderDebugText(renderer, rect.x + 4.0f, rect.y + 4.0f, buf);

        // 右下角：冷卻中才顯示剩幾秒
        if (!ready) {
            // 剩餘毫秒 = 冷卻總時間 - 已經過的時間，再 ÷ 1000 換成秒
            float remain = (CDtime - (now - last)) / 1000.0f;
            // %.1f = 小數點後 1 位，例如 1.234 → "1.2"
            SDL_snprintf(buf, sizeof(buf), "%.1f", remain);
            // "1.2" 是 3 個字 × 8 像素 = 24 像素寬，所以 x 從右邊往左退 28（多留 4 像素邊距）
            // 字高 8 像素，所以 y 從底部往上退 12
            SDL_RenderDebugText(renderer, rect.x + rect.w - 28.0f, rect.y + rect.h - 12.0f, buf);
        }

        // ===== 第 5 層：外框 =====
        // SDL_RenderRect 只畫邊線（空心），SDL_RenderFillRect 才是實心
        // 可以按：白框，很明顯；冷卻中：深色框，幾乎看不出來
        if (ready) SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        else       SDL_SetRenderDrawColor(renderer, 20, 25, 40, 255);
        SDL_RenderRect(renderer, &rect);
    }
};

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

    SDL_Texture* sprite = nullptr;          // 角色圖片（nullptr = 沒有圖，畫色塊）
    SDL_Color color = {255, 60, 60, 255};   // 沒有圖時的顏色

    Unit(STATS st, bool isG) : id(generateId()), basic_stats(st), currentHp(st.maxHp), isGood(isG) {}
    virtual ~Unit() = default; // 必加！確保透過父類別指標刪除時，子類別能正確解構
    float frontX()  const { return isGood ? (rect.x + rect.w) : rect.x; }
    bool isDead()   const { return currentHp <= 0; }
    float centerX() const { return rect.x + rect.w * 0.5f; }
    float centerY() const { return rect.y + rect.h * 0.5f; }
    virtual void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now)=0;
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

int applyDamageZone(float zoneLeft, float zoneRight, float refX,int atk, bool isAoE, bool canHitGnd, bool canHitSky,vector<Unit*>& targets, Uint64 now)
{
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
//   SDL_Surface：放在「記憶體」的圖片，可以用 CPU 修改（例如縮放）
//   SDL_Texture：放在「顯示卡」的圖片，畫起來快，畫圖都用這個
// =====================================================================
SDL_Texture* loadSprite(SDL_Renderer* renderer, const char* fileName, int targetH = 128) {
    // 圖片一律用「相對位置」：allies 資料夾裡的檔案。
    // 不寫死 D:\... 這種絕對路徑，因為別人電腦上的資料夾位置一定不一樣。
    //
    // 依序找幾個常見位置：
    //   1. exe 所在資料夾裡的 allies/
    //      → 給別人玩的時候，把 exe、SDL3.dll、allies 資料夾放在同一個資料夾就好，
    //        不管對方從哪裡、用什麼方式開啟 exe 都找得到
    //   2. 執行時目前工作資料夾裡的 allies/
    //   3. Xcode 從專案根目錄啟動時的 SDLDemo/allies/
    const char* base = SDL_GetBasePath();   // exe 所在的資料夾（SDL 會自動加上結尾的斜線）
    if (!base) base = "";
    char candidates[4][512];
    char* cwd = SDL_GetCurrentDirectory();
    const char* sourceFile = __FILE__;
    const char* sourceSlash = strrchr(sourceFile, '/');
    SDL_snprintf(candidates[0], 512, "%sallies/%s", base, fileName);   // 1. exe 旁邊的 allies/
    SDL_snprintf(candidates[1], 512, "allies/%s", fileName);           // 2. 目前工作資料夾的 allies/
    SDL_snprintf(candidates[2], 512, "%s/SDLDemo/allies/%s", cwd ? cwd : "", fileName); // 3. 專案根目錄下的 SDLDemo/allies/
    if (sourceSlash) {
        SDL_snprintf(candidates[3], 512, "%.*s/allies/%s",
                     (int)(sourceSlash - sourceFile), sourceFile, fileName); // 4. main.cpp 所在資料夾的 allies/
    } else {
        candidates[3][0] = '\0';
    }
    SDL_Log("Sprite search: base=%s cwd=%s source=%s", base, cwd ? cwd : "(unknown)", sourceFile);

    SDL_Surface* surf = nullptr;
    for (auto& path : candidates) {
        surf = SDL_LoadPNG(path);           // SDL 3.4 內建讀 PNG，不需要 SDL3_image
        if (surf) { SDL_Log("Loaded sprite: %s", path); break; }
    }
    if (!surf) {
        SDL_Log("Cannot load %s. Tried: %s, %s, %s, %s. SDL error: %s",
                fileName, candidates[0], candidates[1], candidates[2], candidates[3], SDL_GetError());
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

    // ---- 4 個召喚按鈕（只對應前 4 隻地面角色） ----
    static const int BTN_COUNT = 4;
    //                                       x     y    w     h   冷卻(ms)
    button summonBtns[BTN_COUNT] = { button( 20, 20, 90, 60, 1500),    // 1. 地面近戰單點
                                     button(120, 20, 90, 60, 3000),    // 2. 地面近戰範圍
                                     button(220, 20, 90, 60, 2500),    // 3. 地面遠戰單點
                                     button(320, 20, 90, 60, 4500) };  // 4. 地面遠戰範圍

    // ---- 統一的單位定義表：我方與敵方共用 ----
    static const int SLOT_COUNT = 7;
    UnitSlot unitSlots[SLOT_COUNT] = {
        // kind, { maxHp, atk, canHitGnd, canHitSky, isAoE, triggerRange, windupMs, cooldownMs, speed, height },   allyColor,          enemyColor,         w,    h,    offset, length, projSpd, splash
        { UnitKind::Melee,  { 150, 35, true,  false, false,  30.0f, 250,  600, 150.0f, gnd }, {255,  60,  60, 255}, { 60, 180, 220, 255}, 40.f, 60.f, 0.0f,  35.0f,   0.0f,  0.0f }, // 0: 地面近戰單點
        { UnitKind::Melee,  { 220, 45, true,  false, true,   40.0f, 500, 1200, 110.0f, gnd }, {255,  60,  60, 255}, { 60, 150, 200, 255}, 40.f, 60.f, 0.0f,  55.0f,   0.0f,  0.0f }, // 1: 地面近戰範圍
        { UnitKind::Archer, {  80, 25, true,  true, false, 320.0f, 300,  800, 120.0f, gnd }, {255, 170,  60, 255}, { 90, 210, 230, 255}, 40.f, 60.f, 0.0f,   0.0f, 650.0f,  0.0f }, // 2: 地面遠戰單點
        { UnitKind::Archer, {  70, 50, true,  false, true,  380.0f, 600, 1500, 100.0f, gnd }, {200,  90, 255, 255}, {140, 120, 255, 255}, 40.f, 60.f, 0.0f,   0.0f, 650.0f, 65.0f }, // 3: 地面遠戰範圍
        { UnitKind::Melee,  { 130, 30, false, true,  false,  30.0f, 250,  600, 150.0f, sky }, {100, 220, 255, 255}, {255, 130, 180, 255}, 40.f, 60.f, 0.0f,  35.0f,   0.0f,  0.0f }, // 4: 空中近戰單點 (5 / B)
        { UnitKind::Archer, {  80, 25, true,  true,  false, 320.0f, 300,  800, 120.0f, sky }, {160, 255, 140, 255}, {255, 190,  90, 255}, 40.f, 60.f, 0.0f,   0.0f, 650.0f,  0.0f }, // 5: 空中遠戰單點 (6 / N，可對空對地)
        { UnitKind::Archer, {  75, 45, false,  true, true,  360.0f, 600, 1500, 105.0f, sky }, {255, 120, 200, 255}, {255, 140,  70, 255}, 40.f, 60.f, 0.0f,   0.0f, 650.0f, 70.0f }, // 6: 空中遠戰範圍 (7 / V，僅對地)
    };

    // ---- 塔的定義表：我方與敵方共用同一個 class Tower（靠 isGood 區分） ----
    static const int TOWER_SLOT_COUNT = 2;
    TowerSlot towerSlots[TOWER_SLOT_COUNT] = {
        // { maxHp, atk, canHitGnd, canHitSky, isAoE, triggerRange, windupMs, cooldownMs, speed, height }, allyColor,          enemyColor,         w,    h,     capturable
        { {  600, 0, false, false, false, 0.0f, 0, 0, 0.0f, both }, { 80, 160, 255, 255}, {200,  70,  70, 255}, 70.f, 150.f, true  }, // 0: 小塔（前哨塔，可佔領）
        { { 1200, 0, false, false, false, 0.0f, 0, 0, 0.0f, both }, { 50, 120, 230, 255}, {170,  40,  40, 255}, 90.f, 190.f, false }, // 1: 主塔（基地塔，不可佔領）
    };

    SDL_FRect ground = {0, 500, WORLD_W+SCREEN_W, 100};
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
        return frontTower->centerX() - unitW * 0.5f;
    }
    return isGood ? 50.0f : 2600.0f;
}

// 統一的召喚函式：指定 slot 編號與陣營 (isGood = true 為我方, false 為敵方)
Unit* spawnUnit(AppState* state, int slotIdx, bool isGood) {
    if (slotIdx < 0 || slotIdx >= AppState::SLOT_COUNT) return nullptr;
    const UnitSlot& slot = state->unitSlots[slotIdx];

    Unit* u = nullptr;
    if (slot.kind == UnitKind::Melee) {
        u = new Melee(slot.stats, isGood, slot.hitOffset, slot.hitLength);
    } else {
        u = new Archer(slot.stats, isGood, slot.projSpeed, slot.splashRadius);
    }

    float spawnX = getSpawnX(state, isGood, slot.w);
    float spawnY = (slot.stats.height == sky) ? state->sky_y : state->gnd_y;
    u->rect   = {spawnX, spawnY, slot.w, slot.h};
    u->sprite = isGood ? slot.sprite : nullptr;   // 先不考慮敵方照片角色
    u->color  = isGood ? slot.allyColor : slot.enemyColor;

    if (isGood) state->ally.push_back(u);
    else        state->enemy.push_back(u);
    return u;
}

// 統一的建塔函式：指定 TowerSlot 編號、世界 x 座標與陣營 (isGood = true 為我方, false 為敵方)
Tower* spawnTower(AppState* state, int slotIdx, float x, bool isGood) {
    if (slotIdx < 0 || slotIdx >= AppState::TOWER_SLOT_COUNT) return nullptr;
    const TowerSlot& slot = state->towerSlots[slotIdx];

    Tower* t = new Tower(slot.stats, isGood, slot.capturable, slot.allyColor, slot.enemyColor);
    // 地板上緣是 ground.y (500.0f)，讓塔底貼齊地板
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
            out.push_back(u); // 移到暫存清單，等一下加進新陣營
        } else {
            remaining.push_back(u); // 繼續留在原本的陣營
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

// 按下第 i 個召喚按鈕（滑鼠點或按數字鍵 1~4 都會呼叫這裡，有冷卻）
void trySummon(AppState* state, int i) {
    if (i < 0 || i >= AppState::BTN_COUNT) return;
    Uint64 now = SDL_GetTicks();
    button& btn = state->summonBtns[i];
    if (!btn.isReady(now)) return;          // 還在冷卻 → 不能召喚
    btn.startCooldown(now);

    spawnUnit(state, i, true);
}

// Initialization
SDL_AppResult SDL_AppInit(void** appstate, int argc, char** argv) {
    if (!SDL_Init(SDL_INIT_VIDEO))
        return SDL_APP_FAILURE;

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

    // 放置測試用的我方／敵方塔（共用同一個 class Tower，靠 isGood 區分）
    spawnTower(state, 1,   20.0f, true);   // 我方主塔
    spawnTower(state, 0, 1100.0f, false);  // 敵方前哨塔（打爆後保留不刪除）
    spawnTower(state, 1, 2200.0f, false);  // 敵方主塔

    return SDL_APP_CONTINUE;
}

// Event
SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event) {
    auto* state = static_cast<AppState*>(appstate);

    if (event->type == SDL_EVENT_QUIT)
        return SDL_APP_SUCCESS;

    // 數字鍵 1~4 → 跟點按鈕一樣（也有冷卻）；5~7 → 我方空中單位
    if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat) {
        if (event->key.scancode == SDL_SCANCODE_1) trySummon(state, 0);
        if (event->key.scancode == SDL_SCANCODE_2) trySummon(state, 1);
        if (event->key.scancode == SDL_SCANCODE_3) trySummon(state, 2);
        if (event->key.scancode == SDL_SCANCODE_4) trySummon(state, 3);
        if (event->key.scancode == SDL_SCANCODE_5) spawnUnit(state, 4, true);  // 我方空中近戰
        if (event->key.scancode == SDL_SCANCODE_6) spawnUnit(state, 5, true);  // 我方空中遠戰單點
        if (event->key.scancode == SDL_SCANCODE_7) spawnUnit(state, 6, true);  // 我方空中遠戰範圍（僅對地）

        // 敵方單位（共用同一個 unitSlots）
        if (event->key.scancode == SDL_SCANCODE_SPACE) spawnUnit(state, 2, false); // 敵方地面遠戰單點
        if (event->key.scancode == SDL_SCANCODE_M)     spawnUnit(state, 3, false); // 敵方地面遠戰範圍
        if (event->key.scancode == SDL_SCANCODE_B)     spawnUnit(state, 4, false); // 敵方空中近戰
        if (event->key.scancode == SDL_SCANCODE_N)     spawnUnit(state, 5, false); // 敵方空中遠戰單點
        if (event->key.scancode == SDL_SCANCODE_V)     spawnUnit(state, 6, false); // 敵方空中遠戰範圍（僅對地）
    }

    // 滑鼠點按鈕
    for (int i = 0; i < AppState::BTN_COUNT; ++i) {
        if (state->summonBtns[i].pressed(event)) trySummon(state, i);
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

    // 【修正 4】改為呼叫新版的單位狀態機與投射物更新
    updateUnits(state->ally, state->enemy, state->allyProjectiles, dt, now);
    updateUnits(state->enemy, state->ally, state->enemyProjectiles, dt, now);

    updateProjectiles(state->allyProjectiles, state->enemy, dt, now);
    updateProjectiles(state->enemyProjectiles, state->ally, dt, now);

    // 可佔領小塔被打爆時轉換陣營（主塔不可佔領，維持死亡保留）
    handleTowerCaptures(state);

    // 【修正 5】統一清除死亡單位、超出地圖邊界單位與過期子彈（記得 delete 避免記憶體洩漏）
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

    // 【修正 6】呼叫 renderUnit 繪製雙方單位 (含血條、閃白與揮砍框)
    for (const auto& u : state->ally) {
        renderUnit(renderer, u, state->camera, now, u->color);
    }
    for (const auto& u : state->enemy) {
        renderUnit(renderer, u, state->camera, now, u->color);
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

    // UI 按鈕
    for (int i = 0; i < AppState::BTN_COUNT; ++i) {
        const UnitSlot& slot = state->unitSlots[i];
        state->summonBtns[i].render(renderer, now, slot.sprite, slot.allyColor, i + 1);
    }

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
        for (auto& slot : state->towerSlots) {
            if (slot.sprite) SDL_DestroyTexture(slot.sprite);
        }
        if (state->renderer) SDL_DestroyRenderer(state->renderer);
        if (state->window)   SDL_DestroyWindow(state->window);
        delete state;
    }
}
