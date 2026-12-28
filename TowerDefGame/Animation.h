#pragma once
// =====================================================================
// 圖片與動畫（main.cpp 會用到的畫面 class 都放在這裡）
//
//   SpriteSheet      一張 spritesheet：載入、切格子、畫出其中一格
//   Animator         記錄「現在播哪個動畫、播到第幾格」
//   CharacterArt     一個角色的圖：spritesheet + 發射點
//   Effect（抽象）─┬─ SheetEffect    播一次就消失的特效（命中、煙塵…）
//                  ├─ FadeEffect     角色死亡：變灰、縮小、淡出
//                  └─ ScrollEffect   富春山居圖的大卷軸：打開 → 停一下 → 收回
//   EffectManager    擁有並管理所有特效（組合）
//   Background       天空、遠山、5 個地點
//   Assets           擁有全部圖片，程式結束時統一釋放
// =====================================================================
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

// 載入 picture/ 裡的 PNG。依序找：執行檔旁邊、目前資料夾、原始碼旁邊
inline SDL_Surface* loadPicture(const std::string& file) {
    std::vector<std::string> paths;
    if (const char* base = SDL_GetBasePath()) paths.push_back(std::string(base) + "picture/" + file);
    paths.push_back("picture/" + file);
    std::string source = __FILE__;
    size_t slash = source.find_last_of("/\\");
    if (slash != std::string::npos) paths.push_back(source.substr(0, slash) + "/picture/" + file);

    for (const std::string& path : paths) {
        if (SDL_Surface* surf = SDL_LoadPNG(path.c_str())) return surf;
    }
    SDL_Log("Cannot load picture/%s: %s", file.c_str(), SDL_GetError());
    return nullptr;
}

// ---------------------------- SpriteSheet ----------------------------

class SpriteSheet {
private:
    SDL_Texture* tex = nullptr;
    int cellW = 0, cellH = 0;        // 一格的大小（圖片像素）
    float unit = 2.0f;               // 圖片的 1 個像素 = 幾個世界單位（越大顆粒越粗）
    SDL_FRect content = {0, 0, 0, 0}; // 第一格裡「真的有畫東西」的範圍（圖片像素）

    void findContent(SDL_Surface* surf) {
        int left = cellW, top = cellH, right = -1, bottom = -1;
        for (int y = 0; y < cellH; y++) {
            for (int x = 0; x < cellW; x++) {
                Uint8 r, g, b, a;
                if (!SDL_ReadSurfacePixel(surf, x, y, &r, &g, &b, &a) || a < 128) continue;
                left = std::min(left, x);  right  = std::max(right, x);
                top  = std::min(top, y);   bottom = std::max(bottom, y);
            }
        }
        if (right < 0) content = {0, 0, (float)cellW, (float)cellH};
        else content = {(float)left, (float)top, (float)(right - left + 1), (float)(bottom - top + 1)};
    }

public:
    SpriteSheet() = default;
    ~SpriteSheet() { if (tex) SDL_DestroyTexture(tex); }
    SpriteSheet(const SpriteSheet&) = delete;              // 裡面有貼圖的指標，禁止複製
    SpriteSheet& operator=(const SpriteSheet&) = delete;

    bool load(SDL_Renderer* renderer, const std::string& file, int cols, int rows, float worldPerPixel) {
        SDL_Surface* surf = loadPicture(file);
        if (!surf) return false;
        cellW = surf->w / cols;
        cellH = surf->h / rows;
        unit  = worldPerPixel;
        findContent(surf);
        tex = SDL_CreateTextureFromSurface(renderer, surf);
        SDL_DestroySurface(surf);
        if (!tex) return false;
        SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);   // 放大時維持一格一格的像素，不要變模糊
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);     // 煙塵是半透明的
        return true;
    }

    bool  ready()  const { return tex != nullptr; }
    float worldW() const { return cellW * unit; }
    float worldH() const { return cellH * unit; }
    float padBottom() const { return (cellH - content.y - content.h) * unit; }   // 腳底到格子下緣的空白

    // 畫出第 row 列、第 col 格。dst 是畫面上的位置（世界單位，已扣掉攝影機）
    void draw(SDL_Renderer* renderer, int col, int row, const SDL_FRect& dst, bool flip = false,
              double angle = 0.0, SDL_Color tint = {255, 255, 255, 255}) const {
        if (!tex) return;
        SDL_FRect src = { (float)(col * cellW), (float)(row * cellH), (float)cellW, (float)cellH };
        drawPart(renderer, src, dst, flip, angle, tint);
    }

    // 只畫出圖片的一部分（src 的單位是圖片像素）
    void drawPart(SDL_Renderer* renderer, const SDL_FRect& src, const SDL_FRect& dst, bool flip = false,
                  double angle = 0.0, SDL_Color tint = {255, 255, 255, 255}) const {
        if (!tex) return;
        SDL_SetTextureColorMod(tex, tint.r, tint.g, tint.b);
        SDL_SetTextureAlphaMod(tex, tint.a);
        SDL_RenderTextureRotated(renderer, tex, &src, &dst, angle, nullptr,
                                 flip ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE);
        SDL_SetTextureColorMod(tex, 255, 255, 255);     // 同一張圖大家共用，畫完要還原
        SDL_SetTextureAlphaMod(tex, 255);
    }

    // 把角色置中畫進按鈕的框裡（只取有畫東西的範圍，才不會太小）
    void drawIcon(SDL_Renderer* renderer, const SDL_FRect& area, Uint8 brightness) const {
        if (!tex) return;
        float scale = std::min(area.w / content.w, area.h / content.h);
        SDL_FRect dst = { area.x + (area.w - content.w * scale) * 0.5f,
                          area.y + (area.h - content.h * scale) * 0.5f, content.w * scale, content.h * scale };
        drawPart(renderer, content, dst, false, 0.0, {brightness, brightness, brightness, 255});
    }
    float pixelToWorld() const { return unit; }
};

// ---------------------------- Animator ----------------------------

// 順序 = spritesheet 的第幾列
enum class Clip { Idle, Walk, Windup, Attack, Hurt, WindupAir, AttackAir };

inline int clipFrames(Clip clip) {
    static const int FRAMES[] = {4, 6, 3, 4, 2, 3, 4};
    return FRAMES[(int)clip];
}

class Animator {
private:
    static constexpr Uint64 ATTACK_FRAME_MS = 80;
    static constexpr int HOLD_FRAME = 2;   // 攻擊的第 3 格可以停住（藍鵲消失中、卷軸還沒收回）

    Clip clip = Clip::Idle;
    Uint64 start = 0;
    Uint64 frameMs = 140;
    Uint64 holdMs = 0;

    Uint64 lengthOf(int frame) const { return frameMs + (isAttack() && frame == HOLD_FRAME ? holdMs : 0); }

public:
    Clip current() const { return clip; }
    bool isAttack() const { return clip == Clip::Attack || clip == Clip::AttackAir; }

    void loop(Clip next, Uint64 now, Uint64 msPerFrame) {          // 循環播放；已經在播就不要從頭開始
        if (clip == next) return;
        clip = next; start = now; frameMs = msPerFrame; holdMs = 0;
    }
    void playFor(Clip next, Uint64 now, Uint64 totalMs) {          // 播一次，剛好在 totalMs 播完
        clip = next; start = now; holdMs = 0;
        frameMs = std::max<Uint64>(1, totalMs / clipFrames(next));
    }
    void attack(bool air, Uint64 now, Uint64 hold) {
        clip = air ? Clip::AttackAir : Clip::Attack;
        start = now; frameMs = ATTACK_FRAME_MS; holdMs = hold;
    }
    int frame(Uint64 now) const {
        Uint64 t = now - start;
        int count = clipFrames(clip);
        if (clip == Clip::Idle || clip == Clip::Walk) return (int)(t / frameMs % count);
        for (int i = 0; i < count; i++) {
            if (t < lengthOf(i)) return i;
            t -= lengthOf(i);
        }
        return count - 1;   // 播完停在最後一格
    }
    bool finished(Uint64 now) const {
        Uint64 total = 0;
        for (int i = 0; i < clipFrames(clip); i++) total += lengthOf(i);
        return now - start >= total;
    }
};

// ---------------------------- 角色的圖 ----------------------------

struct CharacterArt {
    SpriteSheet sheet;
    SpriteSheet leftSheet;             // 朝左專用（只有圖畫：直接翻轉的話，畫會左右相反）
    bool hasAirAttack = false;         // 長頸鹿：打天空是另一套動作
    SDL_FPoint muzzle = {40.0f, 50.0f}; // 發射點：從格子的底部中央算，往前、往上幾個世界單位

    // (footX, footY) = 腳底中心在畫面上的位置
    void draw(SDL_Renderer* renderer, const Animator& anim, Uint64 now, float footX, float footY,
              bool faceRight, SDL_Color tint = {255, 255, 255, 255}, float scale = 1.0f) const {
        const SpriteSheet& s = (!faceRight && leftSheet.ready()) ? leftSheet : sheet;
        float w = s.worldW() * scale, h = s.worldH() * scale;
        SDL_FRect dst = { SDL_roundf((footX - w * 0.5f) * 2.0f) * 0.5f, SDL_roundf((footY - h) * 2.0f) * 0.5f, w, h };
        s.draw(renderer, anim.frame(now), (int)anim.current(), dst, !faceRight && !leftSheet.ready(), 0.0, tint);
    }
};

enum ProjectileArt { ART_NONE = -1, ART_LAPTOP, ART_FEATHER, ART_ITEMS, ART_DIVE, ART_CABBAGE, ART_SCROLL, ART_ROLLER, ART_BEAM, ART_BULLET, PROJECTILE_ART_COUNT };
enum EffectArt { FX_NONE = -1, FX_HIT, FX_DEATH, FX_SHOCKWAVE, FX_CABBAGE, FX_DIVE, FX_DIVE_HIT, FX_TOWER, EFFECT_ART_COUNT };

// ---------------------------- 特效 ----------------------------

class Effect {
protected:
    Uint64 start;
    Uint64 lifeMs;

public:
    Effect(Uint64 now, Uint64 life) : start(now), lifeMs(life) {}
    virtual ~Effect() = default;
    bool finished(Uint64 now) const { return now >= start + lifeMs; }
    virtual bool behindUnits() const { return false; }   // true = 畫在角色後面
    virtual void render(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const = 0;
};

class SheetEffect : public Effect {
private:
    const SpriteSheet& sheet;
    float x, y;            // 世界座標
    bool onGround;         // true = (x, y) 是底部中央，false = 正中央
    Uint64 frameMs;

public:
    SheetEffect(const SpriteSheet& s, int frames, Uint64 msPerFrame, float px, float py, bool ground, Uint64 now)
        : Effect(now, frames * msPerFrame), sheet(s), x(px), y(py), onGround(ground), frameMs(msPerFrame) {}

    void render(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const override {
        float w = sheet.worldW(), h = sheet.worldH();
        SDL_FRect dst = { x - camera.x - w * 0.5f, y - camera.y - (onGround ? h : h * 0.5f), w, h };
        sheet.draw(renderer, (int)((now - start) / frameMs), 0, dst);
    }
};

class FadeEffect : public Effect {
private:
    const CharacterArt& art;
    Animator pose;         // 停在死亡那一刻的姿勢
    float footX, footY;
    bool faceRight;

public:
    FadeEffect(const CharacterArt& a, const Animator& anim, float x, float y, bool right, Uint64 now)
        : Effect(now, 400), art(a), pose(anim), footX(x), footY(y), faceRight(right) {}

    void render(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const override {
        float t = (float)(now - start) / (float)lifeMs;    // 0 → 1
        Uint8 c = (Uint8)(255 - 125 * t);
        SDL_Color tint = { c, c, c, (Uint8)(255 * (1.0f - t)) };
        art.draw(renderer, pose, start, footX - camera.x, footY - camera.y, faceRight, tint, 1.0f - 0.3f * t);
    }
};

class ScrollEffect : public Effect {
private:
    static constexpr Uint64 STAY_MS = 180, CLOSE_MS = 260;
    const SpriteSheet& scroll;
    const SpriteSheet& roller;
    float x, bottomY;      // 角色這一側的卷軸位置、地面
    float lead, speed, maxW;
    bool toRight;
    Uint64 openMs;

public:
    static Uint64 totalMs(float distance, float speed) { return (Uint64)(distance / speed * 1000.0f) + STAY_MS + CLOSE_MS; }

    // lead = 一開始就露出的寬度（角色中心到身體前緣），之後以 speed 往前打開 distance 這麼遠
    ScrollEffect(const SpriteSheet& s, const SpriteSheet& r, float px, float groundY, float leadW,
                 float spd, float distance, bool right, Uint64 now)
        : Effect(now, totalMs(distance, spd)), scroll(s), roller(r), x(px), bottomY(groundY),
          lead(leadW), speed(spd), maxW(leadW + distance), toRight(right), openMs((Uint64)(distance / spd * 1000.0f)) {}

    bool behindUnits() const override { return true; }

    void render(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now) const override {
        Uint64 t = now - start;
        float w = maxW;
        if (t < openMs) w = lead + speed * t / 1000.0f;
        else if (t > openMs + STAY_MS) w = maxW * (1.0f - (float)(t - openMs - STAY_MS) / (float)CLOSE_MS);
        w = SDL_clamp(w, 0.0f, maxW);

        // 紙面：依打開的寬度，從整幅畫切出一段。兩個方向都不翻轉，畫才不會左右相反
        float unit = scroll.pixelToWorld(), full = scroll.worldW(), h = scroll.worldH();
        float left = (toRight ? x : x - w) - camera.x, top = bottomY - h - camera.y;
        for (float done = 0.0f; done < w; ) {                            // 比整幅畫還長時，接著畫下一段
            float part = std::min(full, w - done);
            float srcX = toRight ? 0.0f : full - part;
            SDL_FRect src = { srcX / unit, 0.0f, part / unit, h / unit };
            SDL_FRect dst = { toRight ? left + done : left + w - done - part, top, part, h };
            scroll.drawPart(renderer, src, dst);
            done += part;
        }
        float rw = roller.worldW(), rh = roller.worldH(), ry = bottomY - rh - camera.y;
        SDL_FRect still = { x - camera.x - rw * 0.5f, ry, rw, rh };
        SDL_FRect front = { x + (toRight ? w : -w) - camera.x - rw * 0.5f, ry, rw, rh };
        roller.draw(renderer, 0, 0, still);
        roller.draw(renderer, (int)(w / 14.0f) % 4, 0, front, !toRight);
    }
};

class Assets;

class EffectManager {
private:
    std::vector<std::unique_ptr<Effect>> effects;   // unique_ptr：從 vector 移除時自動 delete
    const Assets* assets = nullptr;

public:
    void setAssets(const Assets* a) { assets = a; }
    const Assets* getAssets() const { return assets; }
    void add(std::unique_ptr<Effect> e) { effects.push_back(std::move(e)); }
    void play(EffectArt art, float x, float y, Uint64 now);   // 播一個一次性的特效
    void clear() { effects.clear(); }
    void update(Uint64 now) {
        effects.erase(std::remove_if(effects.begin(), effects.end(),
                          [now](const std::unique_ptr<Effect>& e) { return e->finished(now); }), effects.end());
    }
    void render(SDL_Renderer* renderer, const SDL_FRect& camera, Uint64 now, bool behind) const {
        for (const auto& e : effects) {
            if (e->behindUnits() == behind && !e->finished(now)) e->render(renderer, camera, now);
        }
    }
};

// ---------------------------- 背景 ----------------------------

class Background {
private:
    static constexpr int PLACE_COUNT = 5;
    static constexpr float TOP_Y = 104.0f;       // 圖片上緣的世界座標（地面剛好落在 y = 500）
    SpriteSheet sky, bossSky, far;
    SpriteSheet places[PLACE_COUNT];

    // 左右重複鋪滿整個畫面。speed = 跟著攝影機移動的比例，越小感覺越遠
    static void tile(SDL_Renderer* renderer, const SpriteSheet& s, const SDL_FRect& camera, float speed, float y, Uint8 alpha = 255) {
        float w = s.worldW();
        if (w <= 0.0f) return;
        float x = -std::fmod(camera.x * speed + w * 4.0f, w);
        for (; x < camera.w; x += w) {
            SDL_FRect dst = { SDL_floorf(x * 2.0f) * 0.5f, y, w, s.worldH() };
            s.draw(renderer, 0, 0, dst, false, 0.0, {255, 255, 255, alpha});
        }
    }

public:
    void load(SDL_Renderer* renderer) {
        static const char* NAMES[PLACE_COUNT] = {"0_ntu", "1_station", "2_zoo", "3_museum", "4_volcano"};
        sky.load(renderer, "background/sky.png", 1, 1, 3.0f);
        bossSky.load(renderer, "background/sky_boss.png", 1, 1, 3.0f);
        far.load(renderer, "background/far.png", 1, 1, 3.0f);
        for (int i = 0; i < PLACE_COUNT; i++)
            places[i].load(renderer, std::string("background/") + NAMES[i] + ".png", 1, 1, 3.0f);
    }

    // firstCenter = 第一座塔的中心，spacing = 塔距；第 i 張圖的正中央對齊第 i 座塔
    void render(SDL_Renderer* renderer, const SDL_FRect& camera, float groundY, float firstCenter, float spacing) const {
        float top = TOP_Y - camera.y;
        tile(renderer, sky, camera, 0.05f, top);

        // 越靠近火山，天空越紅
        float bossX = firstCenter + spacing * (PLACE_COUNT - 1);
        float t = (camera.x + camera.w * 0.5f - (bossX - spacing * 0.95f)) / (spacing * 0.6f);
        if (t > 0.0f) tile(renderer, bossSky, camera, 0.05f, top, (Uint8)(255 * std::min(t, 1.0f)));

        tile(renderer, far, camera, 0.3f, groundY - far.worldH() - camera.y);
        for (int i = 0; i < PLACE_COUNT; i++) {
            float x = firstCenter + spacing * i - places[i].worldW() * 0.5f - camera.x;
            if (x > camera.w || x + places[i].worldW() < 0.0f) continue;       // 畫面外的不用畫
            SDL_FRect dst = { SDL_floorf(x * 2.0f) * 0.5f, top, places[i].worldW(), places[i].worldH() };
            places[i].draw(renderer, 0, 0, dst);
        }
    }
};

// ---------------------------- 全部圖片 ----------------------------

class Assets {
public:
    static constexpr int CHARACTER_COUNT = 13;   // 和 unitSlots 的順序相同
    static constexpr int TOWER_COUNT = 5;

    CharacterArt characters[CHARACTER_COUNT];
    SpriteSheet towers[TOWER_COUNT];             // 全新 = 我方
    SpriteSheet ruins[TOWER_COUNT];              // 戰損 = 敵方
    SpriteSheet projectiles[PROJECTILE_ART_COUNT];
    SpriteSheet effects[EFFECT_ART_COUNT];
    Background background;

    void load(SDL_Renderer* renderer) {
        struct CharacterFile { const char* name; float unit; SDL_FPoint muzzle; };
        static const CharacterFile CHARACTERS[CHARACTER_COUNT] = {
            {"ubike", 3.0f, {}}, {"student", 2.0f, {50, 64}}, {"heron", 2.0f, {48, 54}}, {"suitcase", 3.0f, {34, 52}},
            {"train", 3.0f, {}}, {"magpie", 2.0f, {}}, {"elephant", 2.0f, {}}, {"giraffe", 2.0f, {}},
            {"ding", 3.0f, {48, 104}}, {"painting", 3.0f, {}}, {"lava_giant", 3.0f, {}}, {"lizard", 2.0f, {59, 27}},
            {"ufo", 3.0f, {94, 70}},
        };
        for (int i = 0; i < CHARACTER_COUNT; i++) {
            const CharacterFile& f = CHARACTERS[i];
            CharacterArt& art = characters[i];
            art.hasAirAttack = std::strcmp(f.name, "giraffe") == 0;
            art.muzzle = f.muzzle;
            art.sheet.load(renderer, std::string("characters/") + f.name + ".png", 6, art.hasAirAttack ? 7 : 5, f.unit);
            if (std::strcmp(f.name, "painting") == 0)
                art.leftSheet.load(renderer, "characters/painting_left.png", 6, 5, f.unit);
        }

        static const char* TOWERS[TOWER_COUNT] = {"0_ntu_xuexin", "1_station", "2_zoo", "3_museum", "4_volcano"};
        for (int i = 0; i < TOWER_COUNT; i++) {
            towers[i].load(renderer, std::string("castle/") + TOWERS[i] + ".png", 1, 1, 3.0f);
            ruins[i].load(renderer, std::string("castle/") + TOWERS[i] + "_ruin.png", 1, 1, 3.0f);
        }

        struct SheetFile { const char* name; int cols, rows; float unit; };
        static const SheetFile PROJECTILES[PROJECTILE_ART_COUNT] = {
            {"student_laptop", 4, 1, 2.0f}, {"heron_feather", 4, 1, 2.0f}, {"suitcase_items", 4, 3, 3.0f}, {"magpie_dive", 4, 1, 2.0f},
            {"ding_cabbage", 4, 1, 3.0f}, {"painting_scroll", 1, 1, 3.0f}, {"painting_roller", 4, 1, 3.0f}, {"lizard_beam", 4, 1, 2.0f},
            {"ufo_bullet", 4, 1, 3.0f},
        };
        for (int i = 0; i < PROJECTILE_ART_COUNT; i++) {
            const SheetFile& f = PROJECTILES[i];
            projectiles[i].load(renderer, std::string("projectile/") + f.name + ".png", f.cols, f.rows, f.unit);
        }
        for (int i = 0; i < EFFECT_ART_COUNT; i++)
            effects[i].load(renderer, std::string("effect/") + EFFECTS[i].name + ".png", EFFECTS[i].frames, 1, 2.0f);

        background.load(renderer);
    }

    struct EffectFile { const char* name; int frames; Uint64 frameMs; bool onGround; };
    static constexpr EffectFile EFFECTS[EFFECT_ART_COUNT] = {
        {"hit", 4, 60, false}, {"death", 5, 90, false}, {"elephant_shockwave", 6, 70, true}, {"cabbage_burst", 6, 70, true},
        {"dive_burst", 6, 70, true}, {"dive_hit", 6, 70, false}, {"tower_change", 8, 90, true},
    };
};

inline void EffectManager::play(EffectArt art, float x, float y, Uint64 now) {
    if (!assets || art == FX_NONE) return;
    const Assets::EffectFile& f = Assets::EFFECTS[art];
    add(std::make_unique<SheetEffect>(assets->effects[art], f.frames, f.frameMs, x, y, f.onGround, now));
}
