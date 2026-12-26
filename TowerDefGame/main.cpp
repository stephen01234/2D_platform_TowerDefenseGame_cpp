// 讓 SDL 使用「callback 寫法」：不用自己寫 main 和遊戲迴圈，SDL 會自動呼叫 SDL_AppInit / AppEvent / AppIterate / AppQuit
#define SDL_MAIN_USE_CALLBACKS 1

// SDL3 主要功能：視窗、畫圖、鍵盤滑鼠
#include <SDL3/SDL.h>
// 搭配上面的 define，由 SDL 提供程式進入點 main
#include <SDL3/SDL_main.h>
// 官方擴充函式庫：用字型檔顯示文字（中文）
#include <SDL3_ttf/SDL_ttf.h>
// vector：可以自動變長的陣列
#include <vector>
// min、max、remove_if 等演算法
#include <algorithm>
// 產生隨機數（mt19937）
#include <random>
// 固定大小的整數型別，例如 uint64_t
#include <cstdint>
// 數學函式，例如 abs
#include <cmath>
// C 字串函式，例如 strrchr
#include <cstring>
// va_list：讓函式可以接收不固定個數的參數（TextRenderer::print）
#include <cstdarg>
// string：C++ 字串，可以用 + 相接
#include <string>

// 使用標準函式庫時可以省略 std::
using namespace std;

// 【修正 1】補上全域唯一 ID 產生器
// 每呼叫一次就回傳一個新的編號（1, 2, 3, ...）
int generateId() {
    // static 區域變數：只初始化一次，函式結束後值還會保留
    static int nextId = 1;
    // 後置 ++：先回傳目前的值，再加 1
    return nextId++;
}

// 把貼圖等比例縮放，置中畫進 area 這個框裡（不會變形）
void drawTextureFit(SDL_Renderer* renderer, SDL_Texture* tex, const SDL_FRect& area) {
    // 用來接收貼圖的寬和高
    float tw, th;
    SDL_GetTextureSize(tex, &tw, &th);                       // 取得貼圖原始寬高
    float scale = std::min(area.w / tw, area.h / th);        // 取「比較小」的縮放比例，才塞得進框
    SDL_FRect dst = { area.x + (area.w - tw * scale) * 0.5f,
                      area.y + (area.h - th * scale) * 0.5f,
                      tw * scale, th * scale };
    SDL_RenderTexture(renderer, tex, nullptr, &dst);         // nullptr = 使用整張圖
}

// 在「exe 旁邊 → 工作資料夾 → main.cpp 旁邊」依序找檔案，回傳第一個找得到的路徑（規則和 loadSprite 相同）
//   folder：資料夾名稱，例如 "fonts"；fileName：檔名
string findAssetPath(const char* folder, const char* fileName) {
    string tail = string(folder) + "/" + fileName;           // 例："fonts/NotoSansTC-Regular.otf"（一律用 '/'）
    const char* base = SDL_GetBasePath();                    // exe 所在的資料夾，結尾已經有斜線
    string source = __FILE__;                                // main.cpp 的路徑，由編譯器自動填入
    size_t slash = source.find_last_of("/\\");               // 找最後一個 '/' 或 '\'（Mac 和 Windows 都要能用）
    vector<string> candidates;                               // 要依序嘗試的路徑
    candidates.push_back((base ? base : "") + tail);         // 1. exe 旁邊
    candidates.push_back(tail);                              // 2. 目前的工作資料夾
    if (slash != string::npos)                               // npos = 找不到斜線
        candidates.push_back(source.substr(0, slash + 1) + tail);   // 3. main.cpp 旁邊
    for (const string& path : candidates) {                  // 一個一個試
        // SDL_GetPathInfo：檔案存在就回傳 true；第 2 個參數不需要詳細資訊，所以傳 nullptr
        if (SDL_GetPathInfo(path.c_str(), nullptr)) return path;
    }
    return "";                                               // 都找不到 → 空字串
}

// =====================================================================
// TextRenderer：顯示文字（中文、英文、數字都可以）
//
//   SDL 顯示文字有兩種方式：
//     1. SDL_RenderDebugText  ：SDL3 內建，不需要字型檔，但只有英數符號、固定 8x8 像素
//     2. SDL3_ttf（這裡用的） ：SDL 官方的擴充函式庫，讀字型檔 (.ttf/.otf)，可以顯示中文、可以選大小
//
//   SDL3_ttf 的流程：
//     TTF_Init()                    啟動函式庫（整個程式一次）
//     TTF_OpenFont(檔案, 大小)       開啟字型。大小在開啟時決定，所以大字、小字各用一個 TextRenderer
//     TTF_CreateRendererTextEngine  建立「文字引擎」，會把用過的字存成貼圖，下次直接拿來畫
//     TTF_CreateText → TTF_SetTextColor → TTF_DrawRendererText → TTF_DestroyText   畫一段文字
//
//   數字怎麼顯示？畫字的函式只收「字串」，所以要先把數字轉成字串。
//   print() 已經包好了，用法和 printf 一樣：
//     text.print(100, 200, white, "血量：%d", hp);         // %d   = 整數
//     text.print(100, 230, white, "速度：%.1f", speed);    // %.1f = 小數點後 1 位
//     text.print(100, 260, white, "名稱：%s", "劍士");     // %s   = 字串
//     要顯示百分比符號本身，寫 %%
// =====================================================================
class TextRenderer {
private:
    SDL_Renderer* renderer = nullptr;      // 畫圖用的渲染器（不是自己建立的，所以不負責釋放）
    TTF_Font* font = nullptr;              // 字型（nullptr = 沒載入成功）
    TTF_TextEngine* engine = nullptr;      // 文字引擎
    float fontSize = 0.0f;                 // 字的大小

    // 把一個已經組好的字串畫在 (x, y)，(x, y) 是左上角
    void drawString(float x, float y, SDL_Color c, const char* str) const {
        if (font && engine) {                                              // 有字型 → 用 SDL3_ttf
            TTF_Text* t = TTF_CreateText(engine, font, str, 0);            // 建立文字物件；0 = 整個字串
            if (!t) return;                                                // 建立失敗就不畫
            TTF_SetTextColor(t, c.r, c.g, c.b, c.a);                       // 設定顏色
            TTF_DrawRendererText(t, x, y);                                 // 畫到畫面上
            TTF_DestroyText(t);                                            // 用完要釋放，否則 memory leak
        } else {                                                           // 沒有字型 → 用內建字型代替（中文會變成方塊）
            float s = fontSize / 10.0f;                                    // 內建字型只有 8 像素，算出要放大幾倍
            SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);          // 內建文字用目前的畫筆顏色
            SDL_SetRenderScale(renderer, s, s);                            // 之後畫的東西都放大 s 倍
            SDL_RenderDebugText(renderer, x / s, y / s, str);              // 座標也會被放大，所以先除回來
            SDL_SetRenderScale(renderer, 1.0f, 1.0f);                      // 一定要改回 1 倍，否則整個畫面都會變大
        }
    }

    // 計算字串畫出來有多寬（像素），靠右對齊時需要
    float widthOf(const char* str) const {
        if (!font) return SDL_utf8strlen(str) * 8.0f * fontSize / 10.0f;   // 內建字型：字數 × 8 像素 × 倍率
        int w = 0, h = 0;                                                  // 用來接收寬、高
        TTF_GetStringSize(font, str, 0, &w, &h);                           // 傳位址進去，函式會把結果填進 w、h
        return static_cast<float>(w);                                      // 只需要寬度
    }

public:
    // 載入 fonts 資料夾裡的字型；失敗也不會當掉，只是改用內建字型
    void load(SDL_Renderer* r, const char* fileName, float size) {
        renderer = r;                                              // 記住渲染器
        fontSize = size;                                           // 記住大小
        string path = findAssetPath("fonts", fileName);            // 找出字型檔的位置
        font = TTF_OpenFont(path.c_str(), size);                   // 開啟字型
        engine = TTF_CreateRendererTextEngine(renderer);           // 建立文字引擎
        if (!font) SDL_Log("Cannot load font %s: %s", fileName, SDL_GetError());   // 失敗時印出原因
    }

    // 釋放資源：要在 TTF_Quit 和 SDL_DestroyRenderer 之前呼叫
    void close() {
        if (engine) TTF_DestroyRendererTextEngine(engine);         // 釋放文字引擎
        if (font)   TTF_CloseFont(font);                           // 關閉字型
        engine = nullptr;                                          // 設回 nullptr，避免重複釋放 (double free)
        font   = nullptr;                                          // 同上
    }

    // 靠左顯示：(x, y) 是文字的左上角。「...」= 不固定個數的參數，和 printf 一樣
    void print(float x, float y, SDL_Color color, const char* format, ...) const {
        char buf[256];                                             // 存放組合好的字串
        va_list args;                                              // 用來讀取「...」裡的參數
        va_start(args, format);                                    // 從 format 後面的參數開始讀
        SDL_vsnprintf(buf, sizeof(buf), format, args);             // 把數字填進 format，結果寫到 buf
        va_end(args);                                              // 讀完要收尾
        drawString(x, y, color, buf);                              // 畫出來
    }

    // 靠右顯示：right 是文字「右邊界」的 x，數字變長時會往左長
    void printRight(float right, float y, SDL_Color color, const char* format, ...) const {
        char buf[256];                                             // 以下 5 行和 print 相同
        va_list args;                                              // 用來讀取「...」裡的參數
        va_start(args, format);                                    // 從 format 後面的參數開始讀
        SDL_vsnprintf(buf, sizeof(buf), format, args);             // 組合字串
        va_end(args);                                              // 收尾
        drawString(right - widthOf(buf), y, color, buf);           // 右邊界減掉文字寬度 = 左上角的 x
    }
};

// =====================================================================
// Wallet：金錢系統
//   money 是 private，外面不能直接改，只能透過 update（加錢）和 spend（扣錢），
//   所以金額一定會在 0 ~ maxMoney 之間（封裝）
// =====================================================================
class Wallet {
private:
    float money;          // 目前的錢。用 float，因為每一幀只增加零點幾元，用 int 會被捨去成 0
    int maxMoney;         // 上限
    float perSecond;      // 每秒增加多少

public:
    // 建構子：開局金額、上限、每秒增加多少
    Wallet(int start, int maxM, float perSec) : money((float)start), maxMoney(maxM), perSecond(perSec) {}

    // 每一幀呼叫一次。dt = 距離上一幀幾秒，所以「每秒的量 × dt」= 這一幀要加的量
    void update(float dt) { money = min(money + perSecond * dt, (float)maxMoney); }   // min：不超過上限

    int  getMoney() const { return (int)money; }                       // 讀取目前金額（捨去小數）
    int  getMax()   const { return maxMoney; }                         // 讀取上限
    bool canAfford(int cost) const { return getMoney() >= cost; }      // 錢夠不夠

    // 花錢：夠就扣掉並回傳 true；不夠就不扣，回傳 false
    bool spend(int cost) {
        if (!canAfford(cost)) return false;    // 錢不夠 → 失敗
        money -= cost;                         // 扣錢
        return true;                           // 成功
    }

    // 在 area 這個框裡顯示「$ 350/1000」
    void render(SDL_Renderer* renderer, const TextRenderer& text, const SDL_FRect& area) const {
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);                // 黑底
        SDL_RenderFillRect(renderer, &area);                           // 填滿
        SDL_SetRenderDrawColor(renderer, 90, 200, 200, 255);           // 青色外框
        SDL_RenderRect(renderer, &area);                               // 只畫邊線
        text.print(area.x + 14.0f, area.y + 22.0f, {255, 255, 255, 255}, "$ %d/%d", getMoney(), maxMoney);   // 白字
    }
};

// =====================================================================
// 按鈕的繼承關係：
//
//                 Button（抽象類別：位置、快速鍵、判斷有沒有被按）
//                ↗      ↖
//     SummonButton      UpgradeButton
//     召喚角色、有冷卻    升級角色、記錄等級
//
//   onPress() 和 render() 在 Button 裡是純虛擬函式 (= 0)，由衍生類別各自實作。
//   主程式把所有按鈕放進 vector<Button*>，用同一行 b->onPress(state) 就能依照
//   「實際是哪一種按鈕」做不同的事（多型）。以後要新增按鈕種類，主程式不用改。
// =====================================================================
struct AppState;   // 前向宣告：先告訴編譯器有這個型別，內容寫在後面（按鈕的函式參數需要用到）

// 所有按鈕的基礎類別。有純虛擬函式，所以是抽象類別，不能直接建立 Button 物件
class Button {
private:
    SDL_Scancode hotkey;      // 快速鍵。只有 isPressed 會用到，所以是 private

protected:                    // protected：衍生類別可以用，外面不行
    int slot;                 // 對應第幾個角色（0 ~ 3）
    SDL_FRect rect;           // 在「螢幕」上的位置與大小 {x, y, 寬, 高}（UI 不受攝影機影響）

public:
    // 建構子：第幾個角色、位置大小、快速鍵
    Button(int slotIndex, SDL_FRect area, SDL_Scancode key) : hotkey(key), slot(slotIndex), rect(area) {}
    virtual ~Button() = default;   // 有繼承時，基礎類別的解構子要加 virtual

    // 點 (mx, my) 是否在按鈕範圍內
    bool inside(float mx, float my) const {
        return mx >= rect.x && mx < rect.x + rect.w      // 左右在範圍內
            && my >= rect.y && my < rect.y + rect.h;     // 而且上下在範圍內
    }

    // 滑鼠現在是不是停在按鈕上（不用點擊）
    bool isHovered() const {
        float mx, my;                       // 接收滑鼠座標
        SDL_GetMouseState(&mx, &my);        // 取得滑鼠「現在」的位置（相對於視窗左上角）
        return inside(mx, my);              // 判斷有沒有在按鈕裡
    }

    // 這個事件是不是「按下這個按鈕」：滑鼠左鍵點擊，或按下快速鍵
    bool isPressed(const SDL_Event* event) const {
        if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN)              // 滑鼠按鍵按下
            return event->button.button == SDL_BUTTON_LEFT           // 是左鍵
                && inside(event->button.x, event->button.y);         // 而且點在按鈕上
        if (event->type == SDL_EVENT_KEY_DOWN)                       // 鍵盤按下
            return event->key.scancode == hotkey                     // 是這個按鈕的快速鍵
                && !event->key.repeat;                               // 排除長按時系統自動重複送出的事件
        return false;                                                // 其他事件都不算
    }

    virtual void onPress(AppState* state) = 0;                                                // 按下後要做什麼
    virtual void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const = 0; // 怎麼畫
};

// ---------------------------------------------------------------------
// SummonButton：角色按鈕。按下 → 扣錢、召喚角色、開始冷卻
//   冷卻的運作方式：
//     按下時記錄時間 last。之後每一幀計算「已經過多久 ÷ 冷卻總時間」= 進度 (0~1)，
//     進度條寬度 = 按鈕寬 × 進度。進度到 1 → 冷卻結束，可以再按。
// ---------------------------------------------------------------------
class SummonButton : public Button {
private:
    Uint64 CDtime;            // 冷卻時間 (ms)
    Uint64 last = 0;          // 上一次按下的時間 (ms，來自 SDL_GetTicks())
    bool used = false;        // 還沒按過 → 遊戲一開始就可以按（不然開局要先等一次冷卻）

public:
    // 建構子：前三個參數交給基礎類別 Button 處理，自己只初始化冷卻時間
    SummonButton(int slotIndex, SDL_FRect area, SDL_Scancode key, Uint64 cd)
        : Button(slotIndex, area, key), CDtime(cd) {}

    // 冷卻進度：0 = 剛按下，0.5 = 冷卻一半，1 = 冷卻完成
    //   例：CDtime = 3000ms，按下後過了 750ms → 750 / 3000 = 0.25
    float cooldownProgress(Uint64 now) const {
        if (!used || CDtime == 0) return 1.0f;         // 沒按過或沒有冷卻 → 直接算完成
        Uint64 passed = now - last;                    // 按下後經過幾毫秒
        if (passed >= CDtime) return 1.0f;             // 超過冷卻時間 → 完成（不會超過 1）
        // 兩個整數相除會無條件捨去成 0，所以要先轉成 float 再除
        return static_cast<float>(passed) / static_cast<float>(CDtime);
    }
    bool isReady(Uint64 now) const { return cooldownProgress(now) >= 1.0f; }   // 冷卻好了沒
    void startCooldown(Uint64 now) { last = now; used = true; }                // 召喚成功時呼叫：開始冷卻

    // 這兩個函式要用到 AppState 的內容，所以這裡只宣告，實作寫在 AppState 後面
    void onPress(AppState* state) override;                                                // override：改寫基礎類別的虛擬函式
    void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const override; // 畫角色圖、價錢、冷卻進度
};

// ---------------------------------------------------------------------
// UpgradeButton：升級按鈕。按下 → 對應的角色等級 +1（只影響之後召喚的角色）
// ---------------------------------------------------------------------
class UpgradeButton : public Button {
private:
    int level = 1;            // 目前等級，從 1 開始

public:
    using Button::Button;                      // 沒有新的東西要初始化，直接沿用 Button 的建構子
    int getLevel() const { return level; }     // 讀取等級（外面只能讀，不能改）
    void onPress(AppState* state) override;                                                // 升級
    void render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const override; // 畫綠色矩形和等級
};

// =====================================================================
// InfoPanel：角色數值欄位（黑底白字）。滑鼠停在角色按鈕上才會畫，會蓋住升級按鈕
// =====================================================================
class InfoPanel {
private:
    SDL_FRect rect;           // 欄位的位置與大小

public:
    InfoPanel(SDL_FRect area) : rect(area) {}                                        // 建構子：設定位置大小
    void render(SDL_Renderer* renderer, const AppState* state, int slot) const;      // 畫第 slot 個角色的數值
};

// 高度：天上或地面，用來判斷攻擊打不打得到
enum Height {
    // sky = 0（空中）、gnd = 1（地面）
    sky, gnd
};

// 單位的狀態。enum class 使用時要寫 UnitState::Moving，名稱不會和別人衝突
enum class UnitState {
    Moving,   // 前進索敵中
    Windup,   // 停步蓄力前搖中
    Cooldown  // 出手完畢冷卻中
};

// 一種角色的所有數值
struct STATS {
    // 最大血量
    int maxHp;
    // 攻擊力
    int atk;
    // 能不能打到地面單位（= true 是預設值）
    bool canHitGnd = true;
    // 能不能打到空中單位
    bool canHitSky = false;
    bool isAoE = false;        // false = 單點傷害, true = 範圍傷害
    float triggerRange;   // 距離敵人多少像素時停下腳步
    Uint64 windupMs;      // 前搖時間 (ms)，時間到才真正出手
    Uint64 cooldownMs;    // 冷卻時間 (ms)，時間到才進行下一輪判定
    float speed;// 移動速度 (統一填正數，方向由 isGood 決定)
    // 自己在地面還是空中
    Height height = gnd;
};

// 投射物（弓箭、法術）的資料
struct Projectile {
    // 唯一編號
    uint64_t id;
    // 在世界裡的位置與大小
    SDL_FRect rect;
    // true = 我方發射的
    bool isGood;
    // 攻擊力
    int atk;
    // 飛行速度，正 = 往右，負 = 往左
    float speed;
    // 已經飛了多遠
    float traveled = 0.0f;
    // 範圍傷害的半徑
    float splashRadius;
    // 最多能飛多遠
    float maxDistance;
    // 是不是範圍傷害
    bool isAoE;
    // 能不能打到地面單位
    bool canHitGnd;
    // 能不能打到空中單位
    bool canHitSky;
    // true = 該消失了（打中或飛太遠），之後統一刪除
    bool expired = false;
};

// 所有角色（敵我雙方）的基礎類別
class Unit {
public:
    // 唯一編號
    uint64_t id;
    // 碰撞框：在世界裡的位置與大小
    SDL_FRect rect;
    // 基本數值
    STATS basic_stats;
    // 目前血量
    int currentHp;
    // true = 我方（往右走），false = 敵方（往左走）
    bool isGood;
    
    // 目前狀態，一開始是前進
    UnitState state = UnitState::Moving;
    // 進入目前狀態的時間 (ms)，用來算經過多久
    Uint64 stateStartTime = 0;
    // 攻擊特效顯示到什麼時候
    Uint64 attackEffectUntil = 0;
    // 受傷閃爍顯示到什麼時候
    Uint64 hurtFlashUntil = 0;

    SDL_Texture* sprite = nullptr;          // 角色圖片（nullptr = 沒有圖，畫色塊）
    SDL_Color color = {255, 60, 60, 255};   // 沒有圖時的顏色

    // 建構子：給編號、記住數值、血量補滿、記住陣營
    Unit(STATS st, bool isG) : id(generateId()), basic_stats(st), currentHp(st.maxHp), isGood(isG) {}
    virtual ~Unit() = default; // 必加！確保透過父類別指標刪除時，子類別能正確解構
    // 角色「前端」的 x：我方朝右所以是右邊界，敵方朝左所以是左邊界
    float frontX()  const { return isGood ? (rect.x + rect.w) : rect.x; }
    // 血量歸零就是死亡
    bool isDead()   const { return currentHp <= 0; }
    // 中心點的 x
    float centerX() const { return rect.x + rect.w * 0.5f; }
    // 純虛擬函式 (= 0)：出手攻擊。近戰和遠程的做法不同，由衍生類別實作
    virtual void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now)=0;
    // 虛擬函式：畫攻擊特效。預設什麼都不畫，有需要的衍生類別再改寫
    virtual void renderAttackEffect(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const {}
    // 受到傷害
    void takeDamage(int dmg, Uint64 now) {
        // 扣血，max 讓血量最低是 0
        currentHp = max(0, currentHp - dmg);
        // 接下來 90 毫秒顯示受傷效果
        hurtFlashUntil = now + 90;
    }
    // 能不能攻擊在 targetHeight 這個高度的目標
    bool canTargetHeight(Height targetHeight) const {
        // 目標在地面而且我能打地面，或是
        return (targetHeight == gnd && basic_stats.canHitGnd) ||
               // 目標在空中而且我能打空中
               (targetHeight == sky && basic_stats.canHitSky);
    }
};
// 前置宣告：對一段範圍內的目標造成傷害（實作在後面）
int applyDamageZone(float zoneLeft, float zoneRight, float refX,int atk, bool isAoE, bool canHitGnd, bool canHitSky,vector<Unit*>& targets, Uint64 now);
// 前置宣告：世界座標轉成螢幕座標（實作在後面）
SDL_FRect worldToScreen(const SDL_FRect& worldRect, const SDL_FRect& camera);

// 近戰角色，繼承 Unit
class Melee :public Unit{
public:
    // 攻擊範圍從身體前端往前多遠開始
    float hitOffset;
    // 攻擊範圍的長度
    float hitLength;
    // 建構子：數值和陣營交給 Unit，自己記住攻擊範圍
    Melee(STATS st, bool isG, float offset = 0.0f, float length = 35.0f): Unit(st, isG), hitOffset(offset), hitLength(length) {}
    
    // 出手：直接對前方一段範圍造成傷害（override = 改寫基礎類別的虛擬函式）
    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override
    {
        // 取個短名字，用參考就不會複製
        const STATS& st = basic_stats;
        // 揮砍特效顯示 120 毫秒
        attackEffectUntil = now + 120;
        // 攻擊範圍左邊界：我方從前端往右算，敵方從前端往左算
        float zoneLeft  = isGood ? (frontX() + hitOffset): (frontX() - hitOffset - hitLength);
        // 攻擊範圍右邊界
        float zoneRight = zoneLeft + hitLength;
        // 對範圍內的敵人造成傷害
        applyDamageZone(zoneLeft, zoneRight, frontX(), st.atk, st.isAoE, st.canHitGnd, st.canHitSky, targets, now);
    }

    // 畫揮砍特效
    void renderAttackEffect(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const override {
        // 特效時間過了就不畫
        if (now >= attackEffectUntil) return;
        // 特效的左邊界，算法和攻擊範圍相同
        float zoneLeft = isGood ? (frontX() + hitOffset)
                                : (frontX() - hitOffset - hitLength);
        // 特效在世界裡的矩形，上下各縮 10 像素
        SDL_FRect slashWorld = { zoneLeft, rect.y + 10.0f, hitLength, rect.h - 20.0f };
        // 換算成螢幕座標
        SDL_FRect slashScreen = worldToScreen(slashWorld, camera);
        // 黃色，200 = 有一點透明
        SDL_SetRenderDrawColor(renderer, 255, 230, 80, 200);
        // 畫實心矩形
        SDL_RenderFillRect(renderer, &slashScreen);
    }
};

// 遠程角色，繼承 Unit
class Archer :public Unit{
public:
    // 投射物的飛行速度
    float projSpeed;
    // 範圍傷害的半徑
    float splashRadius;
    // 建構子：數值和陣營交給 Unit，自己記住投射物的設定
    Archer(STATS st, bool isG, float projSpd = 400.0f, float splash = 0.0f): Unit(st, isG), projSpeed(projSpd), splashRadius(splash) {}
    
    // 出手：產生一個投射物
    void releaseAttack(vector<Unit*>& targets, vector<Projectile*>& projectiles, Uint64 now) override {
            // 攻擊特效時間（目前遠程沒有畫特效）
            attackEffectUntil = now + 120;
            // 用 new 建立投射物，消失時要 delete
            Projectile* p = new Projectile();
            // 給一個唯一編號
            p->id = generateId();
            // 投射物和發射者同陣營
            p->isGood = isGood;
            // 從身體前端、高度 40% 的地方射出，大小 14x8
            p->rect = {isGood ? frontX() : (frontX() - 14.0f),rect.y + rect.h * 0.4f,14.0f,8.0f};
            // 攻擊力和角色相同
            p->atk = basic_stats.atk;
            // 我方往右飛（正），敵方往左飛（負）
            p->speed = isGood ? projSpeed : -projSpeed;
            // 最遠飛到射程再多 80 像素
            p->maxDistance = basic_stats.triggerRange + 80.0f;
            // 範圍傷害的半徑
            p->splashRadius = splashRadius;
            // 是不是範圍傷害
            p->isAoE = basic_stats.isAoE;
            // 能不能打地面
            p->canHitGnd = basic_stats.canHitGnd;
            // 能不能打空中
            p->canHitSky = basic_stats.canHitSky;
            // 加進投射物清單
            projectiles.push_back(p);
        }
};
// 可能被打到的目標
struct TargetCandidate {
    // 目標單位
    Unit* unit;
    // 和攻擊者的距離
    float dist;
};

// 隨機選一個 0 ~ count-1 的數字
size_t getRandomIndex(size_t count) {
    // 隨機數產生器，static 所以只建立一次
    static mt19937 rng(random_device{}());
    // 設定範圍，每個數字機率相同
    uniform_int_distribution<size_t> dist(0, count - 1);
    // 產生並回傳一個隨機數
    return dist(rng);
}

// 對 zoneLeft ~ zoneRight 之間的目標造成傷害，回傳打到幾個
int applyDamageZone(float zoneLeft, float zoneRight, float refX,int atk, bool isAoE, bool canHitGnd, bool canHitSky,vector<Unit*>& targets, Uint64 now)
{
    // 範圍內所有可能的目標
    vector<TargetCandidate> candidates;

    // 檢查每一個目標
    for (auto& t : targets) {
        // 已經死了就跳過
        if (t->isDead()) continue;

        // 目標的高度打不打得到
        bool heightOk = (t->basic_stats.height == gnd && canHitGnd) ||
                        (t->basic_stats.height == sky && canHitSky);
        // 打不到就跳過
        if (!heightOk) continue;

        // 目標的左邊界
        float tLeft = t->rect.x;
        // 目標的右邊界
        float tRight = t->rect.x + t->rect.w;
        // 兩段範圍有重疊 = 打得到
        if (zoneLeft <= tRight && zoneRight >= tLeft) {
            // 算出目標前端和攻擊點的距離
            float dist = std::abs(t->frontX() - refX);
            // 加進候選名單
            candidates.push_back({t, dist});
        }
    }

    // 一個都沒有 → 沒打到
    if (candidates.empty()) return 0;

    // 範圍傷害：全部都打
    if (isAoE) {
        // 候選名單裡的每一個
        for (auto& c : candidates) {
            // 扣血
            c.unit->takeDamage(atk, now);
        }
        // 回傳打到幾個
        return static_cast<int>(candidates.size());
    }

    // 單體傷害：先找出最近的距離，先假設是第一個
    float minDist = candidates[0].dist;
    // 和每一個比較
    for (const auto& c : candidates) {
        // 更近就更新
        if (c.dist < minDist) minDist = c.dist;
    }

    // 距離一樣近的可能不只一個，全部收集起來
    vector<Unit*> closestGroup;
    // 再檢查一次每個候選
    for (const auto& c : candidates) {
        // 小數不適合直接用 == 比較，所以改成「差距很小就當作相等」
        if (std::abs(c.dist - minDist) <= 0.001f) {
            // 加進最近的名單
            closestGroup.push_back(c.unit);
        }
    }

    // 從最近的裡面隨機選一個
    Unit* chosenTarget = closestGroup[getRandomIndex(closestGroup.size())];
    // 扣血
    chosenTarget->takeDamage(atk, now);
    // 單體攻擊只打到 1 個
    return 1;
}

// 單位 u 的觸發距離內有沒有敵人
bool hasEnemyInTriggerRange(const Unit* u, const vector<Unit*>& targets)
{
    // 檢查每一個敵人
    for (const auto& t : targets) {
        // 死掉的、高度打不到的都跳過
        if (t->isDead() || !u->canTargetHeight(t->basic_stats.height)) continue;

        // 雙方前端的距離
        float dist = u->isGood ? (t->frontX() - u->frontX()) : (u->frontX() - t->frontX());
        // 敵人有沒有已經整個跑到我的背後（在背後就不打）
        bool inFrontOfBack = u->isGood ? (t->rect.x + t->rect.w > u->rect.x)
                                      : (t->rect.x < u->rect.x + u->rect.w);

        // 沒有跑到背後，而且距離夠近
        if (inFrontOfBack && dist <= u->basic_stats.triggerRange) {
            // 找到一個就可以回傳
            return true;
        }
    }
    // 全部檢查完都沒有
    return false;
}


// 更新某一方所有單位的狀態。units = 自己人，targets = 對手，dt = 距離上一幀幾秒
void updateUnits(vector<Unit*>& units, vector<Unit*>& targets, vector<Projectile*>& projectiles, float dt, Uint64 now) {
    // 每一個單位
    for (auto& u : units) {
        // 依照目前狀態做不同的事
        switch (u->state) {
            // 狀態 1：前進中
            case UnitState::Moving:
                // 前面有敵人
                if (hasEnemyInTriggerRange(u, targets)) {
                    // 進入前搖（準備攻擊）
                    u->state = UnitState::Windup;
                    // 記錄開始時間
                    u->stateStartTime = now;
                } else {
                    // 沒有敵人就繼續走：位移 = 速度 × 方向 × 時間
                    u->rect.x += u->basic_stats.speed * (u->isGood ? 1.0f : -1.0f) * dt;
                }
                // 離開 switch，不要繼續執行下一個 case
                break;

            // 狀態 2：前搖中
            case UnitState::Windup:
                // 前搖時間到了
                if (now - u->stateStartTime >= u->basic_stats.windupMs) {
                    // 出手（多型：近戰揮砍、遠程射箭）
                    u->releaseAttack(targets, projectiles, now);
                    // 進入冷卻
                    u->state = UnitState::Cooldown;
                    // 記錄開始時間
                    u->stateStartTime = now;
                }
                // 離開 switch
                break;

            // 狀態 3：攻擊後的冷卻
            case UnitState::Cooldown:
                // 冷卻時間到了
                if (now - u->stateStartTime >= u->basic_stats.cooldownMs) {
                    // 前面還有敵人
                    if (hasEnemyInTriggerRange(u, targets)) {
                        // 再攻擊一次
                        u->state = UnitState::Windup;
                        // 記錄開始時間
                        u->stateStartTime = now;
                    } else {
                        // 沒有敵人就繼續前進
                        u->state = UnitState::Moving;
                    }
                }
                // 離開 switch
                break;
        }
    }
}

// 更新所有投射物：移動、檢查有沒有打中
void updateProjectiles(vector<Projectile*>& projectiles, vector<Unit*>& targets, float dt, Uint64 now) {
    // 每一個投射物
    for (auto& p : projectiles) {
        // 已經消失的跳過
        if (p->expired) continue;

        // 這一幀要移動多少
        float step = p->speed * dt;
        // 移動
        p->rect.x += step;
        // 累加飛行距離（abs：往左飛時 step 是負的）
        p->traveled += std::abs(step);

        // 飛太遠了
        if (p->traveled >= p->maxDistance) {
            // 標記為消失
            p->expired = true;
            // 處理下一個
            continue;
        }

        // 有沒有撞到目標
        bool hasCollided = false;
        // 檢查每一個目標
        for (const auto& t : targets) {
            // 死掉的跳過
            if (t->isDead()) continue;

            // 目標的高度打不打得到
            bool heightOk = (t->basic_stats.height == gnd && p->canHitGnd) ||
                            (t->basic_stats.height == sky && p->canHitSky);
            // 打不到就跳過
            if (!heightOk) continue;

            // 左右範圍有重疊 = 撞到了
            if (p->rect.x <= t->rect.x + t->rect.w && p->rect.x + p->rect.w >= t->rect.x) {
                // 記錄撞到
                hasCollided = true;
                // 不用再檢查其他目標
                break;
            }
        }

        // 撞到之後
        if (hasCollided) {
            // 撞擊點：投射物的前端
            float impactX = p->isGood ? (p->rect.x + p->rect.w) : p->rect.x;
            // 範圍傷害從撞擊點往兩邊擴散，單體傷害只算投射物本身的範圍
            float zoneLeft  = p->isAoE ? (impactX - p->splashRadius) : p->rect.x;
            // 傷害範圍的右邊界
            float zoneRight = p->isAoE ? (impactX + p->splashRadius) : (p->rect.x + p->rect.w);

            // 造成傷害
            applyDamageZone(zoneLeft, zoneRight, impactX, p->atk, p->isAoE, p->canHitGnd, p->canHitSky, targets, now);
            // 標記為消失
            p->expired = true;
        }
    }
}

// 世界座標 -> 螢幕座標
// 攝影機往右移，畫面上的東西就往左移，所以要減掉攝影機座標
SDL_FRect worldToScreen(const SDL_FRect& worldRect, const SDL_FRect& camera) {
    // 四個值依序是 x、y、寬、高
    return {
        // x 減掉攝影機的 x
        worldRect.x - camera.x,
        // y 減掉攝影機的 y
        worldRect.y - camera.y,
        // 寬度不變
        worldRect.w,
        // 高度不變
        worldRect.h
    };
}

// 【修正 6】補上單位渲染函式 (本體、受擊閃白、近戰揮砍框、血條)
// 畫一個單位：本體、攻擊特效、血條
void renderUnit(SDL_Renderer* renderer, const Unit* u, const SDL_FRect& camera, Uint64 now, SDL_Color bodyColor) {
    // 單位在螢幕上的位置
    SDL_FRect unitScreen = worldToScreen(u->rect, camera);
    float topY = unitScreen.y;   // 角色畫面最上緣，血條畫在它上面

    // 這個角色有圖片（不是 nullptr）
    if (u->sprite) {
        // ---- 有圖片：畫圖 ----
        // 碰撞框 (rect) 不變，只是畫的時候換成圖片。
        // 圖片的身體在左邊、劍往右伸出去，所以圖片比碰撞框寬，往左多留 10px 讓身體對齊碰撞框。
        // 圖片原始的寬高
        float tw, th;
        // 取得貼圖原始寬高
        SDL_GetTextureSize(u->sprite, &tw, &th);
        float drawH = u->rect.h + 10.0f;     // 高度：比碰撞框高一點
        float drawW = drawH * tw / th;      // 寬度：照原圖比例，才不會變形
        // 圖片在世界裡的位置與大小
        SDL_FRect spriteWorld = {
            // x：我方往左多留 10 像素；敵方翻轉，所以往右多留
            u->isGood ? (u->rect.x - 10.0f) : (u->rect.x + u->rect.w + 10.0f - drawW),
            u->rect.y + u->rect.h - drawH,    // 底部貼齊碰撞框底部（站在地上）
            // 寬、高
            drawW, drawH
        };
        // 換算成螢幕座標
        SDL_FRect spriteScreen = worldToScreen(spriteWorld, camera);
        // 記住圖片最上緣，血條要畫在上面
        topY = spriteScreen.y;

        // 受傷：用 ColorMod 把圖片染紅（只能變暗/變色，不能變白）
        if (now < u->hurtFlashUntil) SDL_SetTextureColorMod(u->sprite, 255, 110, 110);
        // 沒有受傷就用原色
        else                        SDL_SetTextureColorMod(u->sprite, 255, 255, 255);
        // 圖片面向右邊；敵方要面向左邊時就水平翻轉
        // 畫貼圖，可以旋轉和翻轉（0.0 = 不旋轉，nullptr = 用整張圖、以中心旋轉）
        SDL_RenderTextureRotated(renderer, u->sprite, nullptr, &spriteScreen, 0.0, nullptr,
                                 u->isGood ? SDL_FLIP_NONE : SDL_FLIP_HORIZONTAL);
        // 改回原色，避免影響其他用同一張貼圖的角色
        SDL_SetTextureColorMod(u->sprite, 255, 255, 255);
    } else {
        // ---- 沒有圖片：畫色塊（原本的做法） ----
        // 受傷中
        if (now < u->hurtFlashUntil) {
            // 畫成白色
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        } else {
            // 平常畫成指定的顏色
            SDL_SetRenderDrawColor(renderer, bodyColor.r, bodyColor.g, bodyColor.b, bodyColor.a);
        }
        // 畫實心矩形
        SDL_RenderFillRect(renderer, &unitScreen);
    }

    // 畫攻擊特效（多型：由衍生類別決定畫什麼）
    u->renderAttackEffect(renderer, camera, now);

    // 血量比例 0 ~ 1，先轉成 float 才不會變成 0
    float hpRatio = static_cast<float>(u->currentHp) / static_cast<float>(u->basic_stats.maxHp);
    // 血條的底（全長）
    SDL_FRect hpBg = { unitScreen.x, topY - 10.0f, unitScreen.w, 5.0f };
    // 血條目前的長度 = 全長 × 比例
    SDL_FRect hpFg = { unitScreen.x, topY - 10.0f, unitScreen.w * hpRatio, 5.0f };

    // 暗紅色
    SDL_SetRenderDrawColor(renderer, 60, 20, 20, 255);
    // 畫血條的底
    SDL_RenderFillRect(renderer, &hpBg);
    // 綠色
    SDL_SetRenderDrawColor(renderer, 50, 220, 80, 255);
    // 畫目前血量
    SDL_RenderFillRect(renderer, &hpFg);
}

// =====================================================================
// 載入 PNG → 縮小 → 轉成貼圖 (SDL_Texture)
//   SDL_Surface：放在「記憶體」的圖片，可以用 CPU 修改（例如縮放）
//   SDL_Texture：放在「顯示卡」的圖片，畫起來快，畫圖都用這個
// =====================================================================
// fileName = 檔名，targetH = 希望縮到多高
SDL_Texture* loadSprite(SDL_Renderer* renderer, const char* fileName, int targetH = 128) {
    // 圖片一律用「相對位置」：allies 資料夾裡的檔案。
    // 不寫死 D:\... 這種絕對路徑，因為別人電腦上的資料夾位置一定不一樣。
    //
    // 依序找幾個常見位置：
    //   1. exe 所在資料夾裡的 allies/
    //      → 給別人玩的時候，把 exe、SDL3.dll、allies 資料夾放在同一個資料夾就好，
    //        不管對方從哪裡、用什麼方式開啟 exe 都找得到
    //   2. 執行時目前工作資料夾裡的 allies/
    //   3. main.cpp 所在資料夾裡的 allies/（開發用：__FILE__ 是編譯時 main.cpp 的完整路徑）
    //      → 不是手寫的路徑，是每台電腦「自己編譯時」由編譯器自動填入，
    //        所以只在自己編譯的那台電腦有效；Mac 路徑用 '/'、Windows 路徑用 '\'，兩種都要找
    //
    // 程式裡的路徑一律用 '/'：Mac 只認 '/'，Windows 則 '/' 和 '\' 都認得，所以 '/' 兩邊都通用。
    const char* base = SDL_GetBasePath();   // exe 所在的資料夾（SDL 會自動加上結尾的斜線）
    // 取得失敗就用空字串，避免 nullptr 出錯
    if (!base) base = "";
    // 3 個要嘗試的路徑，每個最長 511 個字
    char candidates[3][512];
    char* cwd = SDL_GetCurrentDirectory();  // 目前工作資料夾（只用來印出除錯訊息）
    // main.cpp 的路徑，由編譯器自動填入
    const char* sourceFile = __FILE__;
    // 找 __FILE__ 裡「最後一個」路徑分隔符號：
    //   Mac / Linux：/Users/xxx/TowerDefGame/main.cpp          → 用 '/'
    //   Windows    ：D:\coding\...\TowerDefGame\main.cpp      → 用 '\'
    // 只找 '/' 的話，Windows 上會找不到，第 3 個位置就變成空的
    // 最後一個 '/' 的位置，找不到是 nullptr
    const char* lastSlash     = strrchr(sourceFile, '/');
    // 最後一個反斜線的位置，寫 '\\' 是因為反斜線要跳脫
    const char* lastBackslash = strrchr(sourceFile, '\\');
    // 先假設用 '/'
    const char* sourceSlash   = lastSlash;
    // 如果反斜線更後面，就改用反斜線
    if (lastBackslash && (!sourceSlash || lastBackslash > sourceSlash)) sourceSlash = lastBackslash;
    SDL_snprintf(candidates[0], 512, "%sallies/%s", base, fileName);   // 1. exe 旁邊的 allies/
    SDL_snprintf(candidates[1], 512, "allies/%s", fileName);           // 2. 目前工作資料夾的 allies/
    // 有找到分隔符號
    if (sourceSlash) {
        // %.*s = 只印前面 N 個字，也就是資料夾的部分
        SDL_snprintf(candidates[2], 512, "%.*s/allies/%s",
                     (int)(sourceSlash - sourceFile), sourceFile, fileName); // 3. main.cpp 所在資料夾的 allies/
    } else {
        // 沒找到就設成空字串
        candidates[2][0] = '\0';
    }
    // 印出除錯訊息，方便找不到圖時檢查
    SDL_Log("Sprite search: base=%s cwd=%s source=%s", base, cwd ? cwd : "(unknown)", sourceFile);

    // 讀進來的圖片，nullptr = 還沒讀到
    SDL_Surface* surf = nullptr;
    // 依序嘗試每個路徑
    for (auto& path : candidates) {
        surf = SDL_LoadPNG(path);           // SDL 3.4 內建讀 PNG，不需要 SDL3_image
        // 成功就印出路徑並停止
        if (surf) { SDL_Log("Loaded sprite: %s", path); break; }
    }
    // 三個位置都找不到
    if (!surf) {
        // 印出嘗試過的路徑和錯誤原因
        SDL_Log("Cannot load %s. Tried: %s, %s, %s. SDL error: %s",
                fileName, candidates[0], candidates[1], candidates[2], SDL_GetError());
        // cwd 是 SDL 配置的記憶體，用完要用 SDL_free 釋放
        if (cwd) SDL_free(cwd);
        return nullptr;                     // 找不到圖：回傳 nullptr，角色會改畫色塊
    }
    // 成功時也要釋放
    if (cwd) SDL_free(cwd);

    // 原圖約 3000x2000，遠比畫面上需要的大。
    // 每次縮一半、直到接近目標高度：比一次縮 20 倍的畫質好很多（一次縮太多會有鋸齒雜點）
    // 還比目標的兩倍高就繼續縮
    while (surf->h > targetH * 2) {
        // 產生一張寬高都是一半的新圖
        SDL_Surface* half = SDL_ScaleSurface(surf, surf->w / 2, surf->h / 2, SDL_SCALEMODE_LINEAR);
        // 舊的那張不需要了
        SDL_DestroySurface(surf);
        // 縮小失敗
        if (!half) return nullptr;
        // 改用縮小後的圖，繼續迴圈
        surf = half;
    }

    // 把圖片從記憶體傳到顯示卡，變成貼圖
    SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer, surf);
    SDL_DestroySurface(surf);               // 轉成貼圖後，記憶體裡那份就不需要了
    // 回傳貼圖
    return tex;
}

// 整個遊戲的所有資料，SDL 會把它的指標傳給每個 callback
struct AppState {
    // 視窗
    SDL_Window* window = nullptr;
    // 渲染器，所有畫圖都要用它
    SDL_Renderer* renderer = nullptr;

    // 視窗寬度
    const float SCREEN_W = 1200.0f;
    // 視窗高度
    const float SCREEN_H = 800.0f;
    // 世界寬度
    const float WORLD_W  = 2400.0f;
    // 世界高度
    const float WORLD_H  = 600.0f;

    // 攝影機目前看到的範圍 {x, y, 寬, 高}
    SDL_FRect camera = {0, 0, 800, 600};
    // 攝影機每秒移動幾像素
    float cameraSpeed = 500.0f;

    // ---- 4 個角色按鈕，每個按鈕對應一種角色（畫面下方，由左到右） ----
    static const int SLOT_COUNT = 4;
    //                                          第幾個  {  x,   y,   w,  h}   快速鍵           冷卻(ms)
    SummonButton summonBtns[SLOT_COUNT] = { SummonButton(0, {100, 610, 150, 84}, SDL_SCANCODE_1, 1500),    // 1. 近戰單點
                                            SummonButton(1, {265, 610, 150, 84}, SDL_SCANCODE_2, 3000),    // 2. 近戰範圍
                                            SummonButton(2, {430, 610, 150, 84}, SDL_SCANCODE_3, 2500),    // 3. 遠戰單點
                                            SummonButton(3, {595, 610, 150, 84}, SDL_SCANCODE_4, 4500) };  // 4. 遠戰範圍
    // ---- 4 個升級按鈕，在角色按鈕的正下方 ----
    UpgradeButton upgradeBtns[SLOT_COUNT] = { UpgradeButton(0, {100, 706, 150, 36}, SDL_SCANCODE_Q),       // 升級 1 號
                                              UpgradeButton(1, {265, 706, 150, 36}, SDL_SCANCODE_W),       // 升級 2 號
                                              UpgradeButton(2, {430, 706, 150, 36}, SDL_SCANCODE_E),       // 升級 3 號
                                              UpgradeButton(3, {595, 706, 150, 36}, SDL_SCANCODE_R) };     // 升級 4 號
    vector<Button*> buttons;                              // 指向上面全部 8 個按鈕，用基礎類別指標統一處理（多型）
    SDL_FRect uiArea    = {0, 600, SCREEN_W, 200};        // 下方 UI 的黑色背景
    SDL_FRect moneyArea = {940, 610, 240, 84};            // 金錢顯示的位置
    InfoPanel infoPanel = InfoPanel({100, 702, 810, 90}); // 數值欄位的位置（蓋住升級按鈕）
    TextRenderer smallText;                               // 小字：按鈕、數值欄位
    TextRenderer bigText;                                 // 大字：金錢
    // 4 個角色的原始數值
    STATS slotStats[SLOT_COUNT] = {
        // maxHp, atk, canHitGnd, canHitSky, isAoE, triggerRange, windupMs, cooldownMs, speed, height
        {150, 35, true, false, false,  30.0f, 250,  600, 150.0f, gnd}, // 1. 近戰單點
        {220, 45, true, false, true,   40.0f, 500, 1200, 110.0f, gnd}, // 2. 近戰範圍
        { 80, 25, true, true,  false, 320.0f, 300,  800, 120.0f, gnd}, // 3. 遠戰單點
        { 70, 50, true, true,  true,  380.0f, 600, 1500, 100.0f, gnd}, // 4. 遠戰範圍
    };
    // 4 個角色的代表色（沒有圖片時使用）
    SDL_Color slotColor[SLOT_COUNT] = { {255, 60, 60, 255}, {255, 60, 60, 255},
                                        {255, 170, 60, 255}, {200, 90, 255, 255} };
    SDL_Texture* slotSprite[SLOT_COUNT] = { nullptr, nullptr, nullptr, nullptr };   // 1、2 號在 AppInit 載入圖片

    // ---- 價錢、升級、金錢：要調整平衡時改這裡 ----
    int slotCost[SLOT_COUNT] = { 10, 15, 40, 30 };        // 召喚 1~4 號各要多少錢
    int upgradeAtk = 10;                                  // 每升 1 級，攻擊力增加多少
    int upgradeHp  = 15;                                  // 每升 1 級，血量增加多少
    Wallet wallet = Wallet(50, 1000, 10.0f);              // 開局金額、上限、每秒增加多少

    // 第 i 個角色「加上升級之後」的數值。slotStats 保持原始數值，需要時才計算
    STATS getSlotStats(int i) const {
        STATS st = slotStats[i];                          // 複製一份原始數值
        int bonus = upgradeBtns[i].getLevel() - 1;        // 升過幾次（1 級 = 還沒升級 → 0 次）
        st.atk   += upgradeAtk * bonus;                   // 加上攻擊力
        st.maxHp += upgradeHp * bonus;                    // 加上血量
        return st;                                        // 回傳加總後的數值
    }

    // 地板的位置與大小
    SDL_FRect ground = {0, 500, WORLD_W+SCREEN_W, 100};
    // 場上的我方單位
    vector<Unit*> ally;
    // 場上的敵方單位
    vector<Unit*> enemy;
    // 我方的投射物
    vector<Projectile*> allyProjectiles;
    // 敵方的投射物
    vector<Projectile*> enemyProjectiles;

    // 上一幀的時間 (ms)，用來算 dt
    Uint64 last = 0;
};

// 按下第 i 個召喚按鈕（滑鼠點或按數字鍵都會呼叫這裡）
void trySummon(AppState* state, int i) {
    // 現在的時間：程式開始後經過幾毫秒
    Uint64 now = SDL_GetTicks();
    // 取得第 i 個按鈕，用參考才會改到本體
    SummonButton& btn = state->summonBtns[i];
    if (!btn.isReady(now)) return;          // 還在冷卻 → 不能召喚
    if (!state->wallet.spend(state->slotCost[i])) return;   // 扣錢；錢不夠 → 不能召喚（冷卻也不會開始）
    // 扣錢成功 → 按鈕開始冷卻
    btn.startCooldown(now);

    // 加上升級加成後的數值
    STATS st = state->getSlotStats(i);
    // 基礎類別指標，可以指向 Melee 或 Archer
    Unit* u = nullptr;
    // 依照第幾個按鈕建立不同的角色
    switch (i) {
        // 近戰單點：攻擊長度 35
        case 0: u = new Melee(st, true, 0.0f, 35.0f);    break;
        // 近戰範圍：攻擊長度 55
        case 1: u = new Melee(st, true, 0.0f, 55.0f);    break;
        // 遠戰單點：投射物速度 450
        case 2: u = new Archer(st, true, 450.0f, 0.0f);  break;
        // 遠戰範圍：投射物速度 320、爆炸半徑 65
        case 3: u = new Archer(st, true, 320.0f, 65.0f); break;
    }
    // 出生位置與大小（世界最左邊）
    u->rect   = {50.0f, 440.0f, 40.0f, 60.0f};
    u->sprite = state->slotSprite[i];        // 1、2 號有圖片，3、4 號是 nullptr
    // 角色的代表色
    u->color  = state->slotColor[i];
    // 加進我方清單
    state->ally.push_back(u);
}

// ---------------- 按鈕、數值欄位的實作（需要用到 AppState，所以寫在它後面） ----------------

// 按下角色按鈕 → 召喚
void SummonButton::onPress(AppState* state) {
    trySummon(state, slot);   // slot 是從 Button 繼承來的 protected 成員
}

// 畫角色按鈕。由下往上疊，後畫的蓋住先畫的：
//
//     ┌──────────────────────────┐
//     │1 ← 按鍵編號          1.2 │  第 4 層：文字（編號、剩餘秒數、價錢）
//     │███████████░░░░░░░░░░░░░░ │  第 1 層：暗色底（░）
//     │████ 角色圖 ███░░░░░░░░░░ │  第 2 層：進度條（█），由左往右長
//     │███████████░░░░░░░░   $10 │  第 3 層：角色圖示
//     └──────────────────────────┘  第 5 層：外框
void SummonButton::render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const {
    float progress  = cooldownProgress(now);                        // 冷卻進度 0 ~ 1
    bool ready      = progress >= 1.0f;                             // 冷卻好了
    int cost        = state->slotCost[slot];                        // 這個角色的價錢
    bool affordable = state->wallet.canAfford(cost);                // 錢夠不夠
    bool canPress   = ready && affordable;                          // 兩個條件都成立才能召喚
    const TextRenderer& text = state->smallText;                    // 取個短名字；用參考就不會複製
    SDL_Color white = {255, 255, 255, 255};                         // 白色 {紅, 綠, 藍, 不透明度}
    SDL_Color red   = {255, 90, 90, 255};                           // 紅色：錢不夠時的價錢

    // ===== 第 1 層：暗色底（冷卻中「還沒填滿」的部分，看到的就是這一層） =====
    SDL_SetRenderDrawColor(renderer, 35, 45, 70, 255);              // 設定畫筆顏色 R, G, B, A（0~255）
    SDL_RenderFillRect(renderer, &rect);                            // 畫實心矩形

    // ===== 第 2 層：進度條。x 固定、只有寬度乘上進度，所以看起來從左往右長 =====
    SDL_FRect bar = { rect.x, rect.y, rect.w * progress, rect.h };  // 冷卻完成時寬度 = 整個按鈕
    if (canPress && isHovered()) SDL_SetRenderDrawColor(renderer, 100, 180, 255, 255);   // 可以按 + 滑鼠在上面 → 亮藍
    else if (canPress)           SDL_SetRenderDrawColor(renderer, 50, 120, 220, 255);    // 可以按 → 藍色
    else                         SDL_SetRenderDrawColor(renderer, 60, 100, 160, 255);    // 冷卻中或錢不夠 → 灰藍
    SDL_RenderFillRect(renderer, &bar);                             // 畫進度條

    // ===== 第 3 層：角色圖示 =====
    SDL_Texture* icon = state->slotSprite[slot];                    // 角色圖（3、4 號沒有圖，是 nullptr）
    if (icon) {                                                     // 有圖片
        SDL_FRect iconArea = { rect.x + 24.0f, rect.y + 8.0f, rect.w - 70.0f, rect.h - 16.0f };   // 右邊留空間給價錢
        Uint8 c = canPress ? 255 : 130;                             // 不能按時亮度約剩一半
        SDL_SetTextureColorMod(icon, c, c, c);                      // 畫貼圖時，每個像素的 RGB 都乘上 (c / 255)
        drawTextureFit(renderer, icon, iconArea);                   // 等比例縮放、置中畫進 iconArea
        SDL_SetTextureColorMod(icon, 255, 255, 255);                // 一定要改回 255：戰場上的角色也用同一張貼圖
    } else {                                                        // 沒有圖片 → 畫代表色的方塊
        SDL_FRect box = { rect.x + 50.0f, rect.y + 20.0f, 28.0f, 44.0f };   // 方塊的位置大小
        SDL_Color c = state->slotColor[slot];                       // 這個角色的代表色
        float k = canPress ? 1.0f : 0.5f;                           // 不能按時 RGB 都乘 0.5 → 變暗
        SDL_SetRenderDrawColor(renderer, (Uint8)(c.r * k), (Uint8)(c.g * k), (Uint8)(c.b * k), 255);   // 設定顏色
        SDL_RenderFillRect(renderer, &box);                         // 畫方塊
    }

    // ===== 第 4 層：文字 =====
    text.print(rect.x + 6.0f, rect.y + 2.0f, white, "%d", slot + 1);                                   // 左上角：編號 1~4
    text.printRight(rect.x + rect.w - 6.0f, rect.y + rect.h - 28.0f, affordable ? white : red, "$%d", cost);   // 右下角：價錢
    if (!ready) {                                                   // 冷卻中才顯示剩幾秒
        float remain = (CDtime - (now - last)) / 1000.0f;           // 剩餘毫秒 ÷ 1000 = 秒
        text.printRight(rect.x + rect.w - 6.0f, rect.y + 2.0f, white, "%.1f", remain);                 // 右上角：剩餘秒數
    }

    // ===== 第 5 層：外框 =====
    if (canPress) SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);   // 可以按 → 白框
    else          SDL_SetRenderDrawColor(renderer, 80, 90, 110, 255);     // 不能按 → 灰框
    SDL_RenderRect(renderer, &rect);                                // 只畫邊線（空心）
}

// 按下升級按鈕 → 等級 +1。攻擊力、血量由 AppState::getSlotStats 依等級計算
void UpgradeButton::onPress(AppState* state) {
    level++;                                                        // 等級加 1
    STATS st = state->getSlotStats(slot);                           // 取得升級後的數值
    SDL_Log("Slot %d -> Lv.%d (HP %d, ATK %d)", slot + 1, level, st.maxHp, st.atk);   // 印在終端機，方便確認
}

// 畫升級按鈕：綠色矩形，左邊顯示按鍵，右邊顯示等級
void UpgradeButton::render(SDL_Renderer* renderer, const AppState* state, Uint64 now) const {
    (void)now;                                                      // 這裡用不到 now；這樣寫可以避免編譯器警告
    const char* keyNames[] = { "Q", "W", "E", "R" };                // 每個按鈕的快速鍵名稱
    SDL_Color white = {255, 255, 255, 255};                         // 白色
    if (isHovered()) SDL_SetRenderDrawColor(renderer, 60, 190, 90, 255);    // 滑鼠在上面 → 亮綠
    else             SDL_SetRenderDrawColor(renderer, 30, 140, 60, 255);    // 平常 → 綠色
    SDL_RenderFillRect(renderer, &rect);                            // 畫實心矩形
    state->smallText.print(rect.x + 8.0f, rect.y + 5.0f, white, "%s 升級", keyNames[slot]);        // 左邊：Q 升級
    state->smallText.printRight(rect.x + rect.w - 8.0f, rect.y + 5.0f, white, "Lv.%d", level);     // 右邊：Lv.1
}

// 畫數值欄位：黑底、白框，內容自己填
void InfoPanel::render(SDL_Renderer* renderer, const AppState* state, int slot) const {
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);                 // 黑色
    SDL_RenderFillRect(renderer, &rect);                            // 蓋住底下的升級按鈕
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);           // 白色
    SDL_RenderRect(renderer, &rect);                                // 白色外框

    // ★★★ 數值欄位的內容寫在這裡 ★★★
    //   slot = 滑鼠停在第幾個角色上（0~3）；座標從 rect.x、rect.y 往右下加，才會在欄位裡面。
    //   下面是範例，把 /* 和 */ 刪掉就能看到效果：
    /*
    const TextRenderer& text = state->smallText;                    // 用小字
    SDL_Color white = {255, 255, 255, 255};                         // 白字
    STATS st = state->getSlotStats(slot);                           // 這個角色升級後的數值
    const char* names[] = { "劍士", "重劍士", "弓箭手", "法師" };     // 角色名稱，用 slot 選
    text.print(rect.x + 20.0f,  rect.y + 14.0f, white, "%s", names[slot]);                  // 文字用 %s
    text.print(rect.x + 20.0f,  rect.y + 48.0f, white, "血量：%d", st.maxHp);                // 整數用 %d
    text.print(rect.x + 200.0f, rect.y + 48.0f, white, "攻擊力：%d", st.atk);
    text.print(rect.x + 400.0f, rect.y + 48.0f, white, "射程：%.0f", st.triggerRange);       // 小數用 %f，.0 = 不顯示小數
    */
    (void)state;                                                    // 內容還是空的，先避免「參數沒用到」的警告；填內容後可以刪掉
    (void)slot;                                                     // 同上
}

// Initialization
// 程式開始時執行一次。appstate 用來把資料交給之後的 callback
SDL_AppResult SDL_AppInit(void** appstate, int argc, char** argv) {
    // 啟動 SDL 的視訊功能（也包含鍵盤滑鼠事件）
    if (!SDL_Init(SDL_INIT_VIDEO))
        // 失敗就結束程式
        return SDL_APP_FAILURE;
    // 啟動 SDL3_ttf。失敗時不結束程式，只是文字會改用內建字型
    if (!TTF_Init()) SDL_Log("TTF_Init failed: %s", SDL_GetError());

    // 建立遊戲資料，在 SDL_AppQuit 裡 delete
    auto* state = new AppState();
    // 交給 SDL 保管，之後每個 callback 都拿得到
    *appstate = state;

    // 同時建立視窗和渲染器
    if (!SDL_CreateWindowAndRenderer("Summon & Scroll Camera", (int)state->SCREEN_W, (int)state->SCREEN_H, 0, &state->window, &state->renderer)) {
        // 失敗就結束程式
        return SDL_APP_FAILURE;
    }
    // 開啟透明混色，alpha 才會有效果
    SDL_SetRenderDrawBlendMode(state->renderer, SDL_BLENDMODE_BLEND);
    // 垂直同步：跟著螢幕更新率畫，不會跑太快
    SDL_SetRenderVSync(state->renderer, 1);
    // 記錄開始時間
    state->last = SDL_GetTicks();

    // 載入角色圖片：按鈕 1、2 的角色
    state->slotSprite[0] = loadSprite(state->renderer, "ally1.png");
    // 載入 2 號的圖片
    state->slotSprite[1] = loadSprite(state->renderer, "ally2.png");

    // 載入字型：同一個字型檔，開兩種大小
    state->smallText.load(state->renderer, "NotoSansTC-Regular.otf", 18.0f);   // 小字：按鈕、數值欄位
    state->bigText.load(state->renderer, "NotoSansTC-Regular.otf", 28.0f);     // 大字：金錢

    // 把全部按鈕的位址放進同一個 vector<Button*>（向上轉型：衍生類別指標 → 基礎類別指標）
    for (int i = 0; i < AppState::SLOT_COUNT; i++) {        // 4 個角色
        state->buttons.push_back(&state->summonBtns[i]);    // 角色按鈕
        state->buttons.push_back(&state->upgradeBtns[i]);   // 升級按鈕
    }

    // 初始化成功，繼續執行
    return SDL_APP_CONTINUE;
}

// Event
// 每發生一個事件（按鍵、滑鼠、關閉視窗）就執行一次
SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event) {
    // 把 void* 轉回 AppState*
    auto* state = static_cast<AppState*>(appstate);

    // 按下視窗的關閉按鈕
    if (event->type == SDL_EVENT_QUIT)
        // 正常結束程式
        return SDL_APP_SUCCESS;

    // 8 個按鈕（滑鼠點擊、數字鍵 1~4、Q/W/E/R）用同一個迴圈處理：
    // b 的型別是 Button*，但會依照實際的物件執行召喚或升級（多型）
    for (Button* b : state->buttons) {                  // 每一個按鈕
        if (b->isPressed(event)) b->onPress(state);     // 被按下 → 執行它自己的動作
    }

    // 【修正 3】空白鍵召喚敵方單位，速度填正數 140.0f (方向由 isGood=false 控制)
    // 按下空白鍵（!repeat：排除長按時重複送出的事件）
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.scancode == SDL_SCANCODE_SPACE && !event->key.repeat) {
        // 敵人的數值，順序和 STATS 相同
        STATS st = {140, 20, true, false, false, 30.0f, 250, 700, 140.0f, gnd};
        // 建立近戰敵人（false = 敵方）
        Unit* newUnit1 = new Melee(st, false, 0.0f, 35.0f);
        // 出生在世界右邊
        newUnit1->rect = {2600.0f, 440.0f, 40.0f, 60.0f};
        // 加進敵方清單
        state->enemy.push_back(newUnit1);
    }
    // 按下 M：召喚高血量敵人
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.scancode == SDL_SCANCODE_M && !event->key.repeat) {
        // 血量 1400，其他和一般敵人相同
        STATS st = {1400, 20, true, false, false, 30.0f, 250, 700, 140.0f, gnd};
        // 建立近戰敵人
        Unit* newUnit1 = new Melee(st, false, 0.0f, 35.0f);
        // 出生在世界右邊
        newUnit1->rect = {2600.0f, 440.0f, 40.0f, 60.0f};
        // 加進敵方清單
        state->enemy.push_back(newUnit1);
    }

    // 繼續執行
    return SDL_APP_CONTINUE;
}

// Update & Render
// 每一幀執行一次：更新遊戲，再畫出畫面
SDL_AppResult SDL_AppIterate(void* appstate) {
    // 把 void* 轉回 AppState*
    auto* state = static_cast<AppState*>(appstate);

    // 1. Delta Time
    // 現在的時間 (ms)
    Uint64 now = SDL_GetTicks();
    // 距離上一幀幾秒。移動量都乘上 dt，速度就不受 FPS 影響
    float dt = (now - state->last) / 1000.0f;
    // 記住這一幀的時間
    state->last = now;

    // 2. 攝影機控制
    // 取得整個鍵盤「現在」的狀態，適合按住不放的動作
    const bool* keys = SDL_GetKeyboardState(nullptr);
    // 按住 A：往左
    if (keys[SDL_SCANCODE_A]) state->camera.x -= state->cameraSpeed * dt;
    // 按住 D：往右
    if (keys[SDL_SCANCODE_D]) state->camera.x += state->cameraSpeed * dt;
    // 限制攝影機不要超出世界
    state->camera.x = SDL_clamp(state->camera.x, 0.0f, state->WORLD_W - state->camera.w);

    // 金錢隨時間增加
    state->wallet.update(dt);

    // 【修正 4】改為呼叫新版的單位狀態機與投射物更新
    // 更新我方單位
    updateUnits(state->ally, state->enemy, state->allyProjectiles, dt, now);
    // 更新敵方單位
    updateUnits(state->enemy, state->ally, state->enemyProjectiles, dt, now);

    // 更新我方投射物，目標是敵人
    updateProjectiles(state->allyProjectiles, state->enemy, dt, now);
    // 更新敵方投射物，目標是我方
    updateProjectiles(state->enemyProjectiles, state->ally, dt, now);

    // 【修正 5】統一清除死亡單位、超出地圖邊界單位與過期子彈（記得 delete 避免記憶體洩漏）
    // remove_if 把要留下的往前移，erase 再把尾端刪掉
    state->ally.erase(
        // 從頭到尾檢查每個單位
        std::remove_if(state->ally.begin(), state->ally.end(),
            // lambda（沒有名字的函式）：回傳 true 表示要移除；[state] = 讓裡面可以用 state
            [state](Unit* u) {
                // 死亡或走出世界右邊：釋放記憶體並移除
                if (u->isDead() || u->rect.x > state->WORLD_W) { delete u; return true; }
                // 其他的留下
                return false;
            }),
        // 刪到清單尾端
        state->ally.end()
    );

    // 清除敵方單位，做法相同
    state->enemy.erase(
        // 從頭到尾檢查每個單位
        std::remove_if(state->enemy.begin(), state->enemy.end(),
            // 這裡不需要外面的變數，所以是 []
            [](Unit* u) {
                // 死亡或走出世界左邊：釋放記憶體並移除
                if (u->isDead() || (u->rect.x + u->rect.w) < 0.0f) { delete u; return true; }
                // 其他的留下
                return false;
            }),
        // 刪到清單尾端
        state->enemy.end()
    );

    // 清除我方過期的投射物
    state->allyProjectiles.erase(
        // 從頭到尾檢查每個投射物
        std::remove_if(state->allyProjectiles.begin(), state->allyProjectiles.end(),
            // 回傳 true 表示要移除
            [](Projectile* p) {
                // 已經消失的：釋放記憶體並移除
                if (p->expired) { delete p; return true; }
                // 其他的留下
                return false;
            }),
        // 刪到清單尾端
        state->allyProjectiles.end()
    );

    // 清除敵方過期的投射物
    state->enemyProjectiles.erase(
        // 從頭到尾檢查每個投射物
        std::remove_if(state->enemyProjectiles.begin(), state->enemyProjectiles.end(),
            // 回傳 true 表示要移除
            [](Projectile* p) {
                // 已經消失的：釋放記憶體並移除
                if (p->expired) { delete p; return true; }
                // 其他的留下
                return false;
            }),
        // 刪到清單尾端
        state->enemyProjectiles.end()
    );

    // 4. Render
    // 取個短名字
    SDL_Renderer* renderer = state->renderer;
    // 深藍灰色
    SDL_SetRenderDrawColor(renderer, 30, 30, 40, 255);
    // 用目前的顏色清空整個畫面，每一幀都要重畫
    SDL_RenderClear(renderer);

    // 背景參考柱子
    // 柱子的顏色
    SDL_SetRenderDrawColor(renderer, 70, 70, 90, 255);
    // 從 x = 100 開始，每 200 像素一根
    for (float x = 100.0f; x < state->WORLD_W; x += 200.0f) {
        // 柱子在世界裡的位置
        SDL_FRect pillar = {x, 300.0f, 30.0f, 200.0f};
        // 換算成螢幕座標
        SDL_FRect pillarScreen = worldToScreen(pillar, state->camera);
        // 畫柱子
        SDL_RenderFillRect(renderer, &pillarScreen);
    }

    // 地板
    // 綠色
    SDL_SetRenderDrawColor(renderer, 0, 180, 0, 255);
    // 換算成螢幕座標
    SDL_FRect groundScreen = worldToScreen(state->ground, state->camera);
    // 畫地板
    SDL_RenderFillRect(renderer, &groundScreen);

    // 【修正 6】呼叫 renderUnit 繪製雙方單位 (含血條、閃白與揮砍框)
    // 每個我方單位
    for (const auto& u : state->ally) {
        // 用自己的顏色畫
        renderUnit(renderer, u, state->camera, now, u->color);
    }
    // 每個敵方單位
    for (const auto& u : state->enemy) {
        // 統一用藍色畫
        renderUnit(renderer, u, state->camera, now, {60, 180, 220, 255});
    }

    // 【修正 6】繪製飛行中的投射物
    // 黃色：我方投射物
    SDL_SetRenderDrawColor(renderer, 255, 220, 100, 255);
    // 每個我方投射物
    for (const auto& p : state->allyProjectiles) {
        // 換算成螢幕座標
        SDL_FRect pScreen = worldToScreen(p->rect, state->camera);
        // 畫出來
        SDL_RenderFillRect(renderer, &pScreen);
    }
    // 粉紅色：敵方投射物
    SDL_SetRenderDrawColor(renderer, 255, 100, 220, 255);
    // 每個敵方投射物
    for (const auto& p : state->enemyProjectiles) {
        // 換算成螢幕座標
        SDL_FRect pScreen = worldToScreen(p->rect, state->camera);
        // 畫出來
        SDL_RenderFillRect(renderer, &pScreen);
    }

    // ---- 下方 UI（後畫的會蓋住先畫的，所以數值欄位最後畫） ----
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);                         // 黑色
    SDL_RenderFillRect(renderer, &state->uiArea);                           // 下方整塊黑色背景
    state->wallet.render(renderer, state->bigText, state->moneyArea);       // 右邊：金錢 350/1000
    for (Button* b : state->buttons) b->render(renderer, state, now);       // 畫 8 個按鈕（多型）
    for (int i = 0; i < AppState::SLOT_COUNT; i++) {                        // 檢查滑鼠停在哪個角色按鈕上
        if (state->summonBtns[i].isHovered()) state->infoPanel.render(renderer, state, i);   // 顯示它的數值，蓋住升級按鈕
    }

    // 前面都畫在「看不到的畫布」上，這行才一次顯示到螢幕
    SDL_RenderPresent(renderer);
    // 繼續下一幀
    return SDL_APP_CONTINUE;
}

// Cleanup
// 程式結束時執行一次，釋放所有資源
void SDL_AppQuit(void* appstate, SDL_AppResult result) {
    // 把 void* 轉回 AppState*
    auto* state = static_cast<AppState*>(appstate);
    // 初始化失敗時可能是 nullptr，要先檢查
    if (state) {
        // 釋放場上剩下的單位與投射物
        // 我方單位
        for (auto* u : state->ally)             delete u;
        // 敵方單位
        for (auto* u : state->enemy)            delete u;
        // 我方投射物
        for (auto* p : state->allyProjectiles)  delete p;
        // 敵方投射物
        for (auto* p : state->enemyProjectiles) delete p;
        // 貼圖屬於 renderer，要在 renderer 之前釋放
        // 每一張角色貼圖
        for (auto* tex : state->slotSprite) {
            // 有載入成功才需要釋放
            if (tex) SDL_DestroyTexture(tex);
        }
        // 字型和文字引擎也要在 renderer 之前釋放，最後才關閉 SDL3_ttf
        state->smallText.close();      // 小字
        state->bigText.close();        // 大字
        TTF_Quit();                    // 關閉 SDL3_ttf（和 TTF_Init 成對）
        // 釋放渲染器
        if (state->renderer) SDL_DestroyRenderer(state->renderer);
        // 關閉視窗
        if (state->window)   SDL_DestroyWindow(state->window);
        // 最後釋放遊戲資料本身
        delete state;
    }
}
