#pragma once
// 音樂跟音效的 class 都放這裡
// SoundEffect：一個音效 (WAV)
// MusicPlayer：背景音樂 (MP3)，會一直重播
// AudioManager：管理上面兩個，main.cpp 只會用到這個
// 音量在 main.cpp 的 musicVolume、buttonVolume、hitVolume 調
// SDL3 不能讀 MP3，所以用別人寫的 dr_mp3.h（https://github.com/mackron/dr_libs）
#include <SDL3/SDL.h>
#include <memory>
#include <string>
#include <vector>

#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "dr_mp3.h"

// 找聲音檔，找不到就回傳空字串
inline std::string findSoundFile(const std::string& file) {
    std::vector<std::string> paths;
    if (const char* base = SDL_GetBasePath()) paths.push_back(std::string(base) + file);
    paths.push_back(file);
    std::string source = __FILE__;
    size_t slash = source.find_last_of("/\\");
    if (slash != std::string::npos) paths.push_back(source.substr(0, slash) + "/" + file);

    for (const std::string& path : paths) {
        if (SDL_GetPathInfo(path.c_str(), nullptr)) return path;
    }
    SDL_Log("Sound file not found: %s", file.c_str());
    return "";
}

// --- SoundEffect ---

class SoundEffect {
private:
    SDL_AudioSpec spec = {};
    Uint8* data = nullptr;
    Uint32 length = 0;
    Uint64 minGapMs = 0;     // 隔多久才能再播一次
    Uint64 lastPlay = 0;

public:
    SoundEffect() = default;
    ~SoundEffect() { SDL_free(data); }
    SoundEffect(const SoundEffect&) = delete;             // 裡面有自己的記憶體，不能複製
    SoundEffect& operator=(const SoundEffect&) = delete;

    void load(const std::string& file, Uint64 gapMs) {
        minGapMs = gapMs;
        std::string path = findSoundFile(file);
        if (!path.empty() && !SDL_LoadWAV(path.c_str(), &spec, &data, &length))
            SDL_Log("Cannot load %s: %s", file.c_str(), SDL_GetError());
    }
    bool isReady(Uint64 now) const { return data && (lastPlay == 0 || now - lastPlay >= minGapMs); }

    // speed 越大聲音越高越短
    void playOn(SDL_AudioStream* stream, float volume, float speed, Uint64 now) {
        lastPlay = now;
        SDL_SetAudioStreamFormat(stream, &spec, nullptr);
        SDL_SetAudioStreamGain(stream, volume);
        SDL_SetAudioStreamFrequencyRatio(stream, speed);
        SDL_PutAudioStreamData(stream, data, (int)length);
        SDL_FlushAudioStream(stream);
    }
};

// --- MusicPlayer ---

class MusicPlayer {
private:
    void* fileData = nullptr;          // 整個 MP3 檔
    drmp3 decoder = {};
    bool opened = false;
    drmp3_uint64 position = 0;         // 播到哪裡
    drmp3_uint64 loopEnd = 0;          // 播到這裡就重播，0 = 播到最後
    SDL_AudioStream* stream = nullptr;

    void rewind() {
        drmp3_seek_to_pcm_frame(&decoder, 0);
        position = 0;
    }

    // SDL 快沒聲音可以播的時候會自己呼叫這個，要多少就解碼多少
    // 不寫在主迴圈是因為畫面卡住時音樂會斷
    static void SDLCALL feed(void* userdata, SDL_AudioStream* stream, int additional, int) {
        MusicPlayer* self = static_cast<MusicPlayer*>(userdata);
        const int CHUNK = 1024;                          // 一次解碼多少
        float buffer[CHUNK * 2];
        const int frameBytes = (int)(sizeof(float) * self->decoder.channels);
        bool justRewound = false;

        while (additional > 0) {
            drmp3_uint64 want = CHUNK;
            if (self->loopEnd > 0) want = SDL_min(want, self->loopEnd - self->position);
            drmp3_uint64 got = want > 0 ? drmp3_read_pcm_frames_f32(&self->decoder, want, buffer) : 0;
            if (got == 0) {                              // 播完了，從頭再播
                if (justRewound) return;                 // 從頭還是讀不到就是檔案壞了，不然會無限迴圈
                self->rewind();
                justRewound = true;
                continue;
            }
            justRewound = false;
            self->position += got;
            SDL_PutAudioStreamData(stream, buffer, (int)got * frameBytes);
            additional -= (int)got * frameBytes;
        }
    }

public:
    MusicPlayer() = default;
    ~MusicPlayer() { stop(); }
    MusicPlayer(const MusicPlayer&) = delete;
    MusicPlayer& operator=(const MusicPlayer&) = delete;

    void play(SDL_AudioDeviceID device, const std::string& file, float volume, float loopSec) {
        stop();
        std::string path = findSoundFile(file);
        if (path.empty()) return;

        size_t size = 0;
        fileData = SDL_LoadFile(path.c_str(), &size);
        opened = fileData && drmp3_init_memory(&decoder, fileData, size, nullptr);
        if (!opened) {
            SDL_Log("Cannot play %s", file.c_str());
            stop();
            return;
        }
        loopEnd = (drmp3_uint64)(loopSec * decoder.sampleRate);

        SDL_AudioSpec spec = { SDL_AUDIO_F32, (int)decoder.channels, (int)decoder.sampleRate };
        stream = SDL_CreateAudioStream(&spec, nullptr);
        SDL_SetAudioStreamGain(stream, volume);
        SDL_SetAudioStreamGetCallback(stream, feed, this);
        SDL_BindAudioStream(device, stream);
    }

    void stop() {
        SDL_DestroyAudioStream(stream);                  // 要先停掉 stream 才能刪 decoder
        stream = nullptr;
        if (opened) drmp3_uninit(&decoder);
        opened = false;
        position = 0;
        SDL_free(fileData);
        fileData = nullptr;
    }
};

// --- AudioManager ---

enum SoundId {
    SOUND_BUTTON,       // 召喚成功
    SOUND_DENY,         // 錢不夠、還在冷卻或沒解鎖
    SOUND_HIT,          // 角色受傷
    SOUND_HIT_TOWER,    // 塔受傷
    SOUND_COUNT
};

class AudioManager {
private:
    static const int VOICES = 12;                        // 最多同時幾個音效
    SDL_AudioDeviceID device = 0;                        // 0 = 沒有喇叭，還是可以玩
    SoundEffect sounds[SOUND_COUNT];
    std::vector<SDL_AudioStream*> voices;
    MusicPlayer music;

public:
    AudioManager() {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO))
            device = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
        if (!device) {
            SDL_Log("No audio device: %s", SDL_GetError());
            return;
        }
        // 檔名、間隔(ms)，一堆角色同時受傷會很吵所以要隔一下
        sounds[SOUND_BUTTON].load("sound/button.wav", 0);
        sounds[SOUND_DENY].load("sound/deny.wav", 0);
        sounds[SOUND_HIT].load("sound/hit.wav", 70);
        sounds[SOUND_HIT_TOWER].load("sound/hit_tower.wav", 120);

        SDL_AudioSpec spec = { SDL_AUDIO_S16, 1, 44100 };
        for (int i = 0; i < VOICES; i++) {
            SDL_AudioStream* voice = SDL_CreateAudioStream(&spec, nullptr);
            SDL_BindAudioStream(device, voice);
            voices.push_back(voice);
        }
    }
    ~AudioManager() {
        music.stop();
        for (SDL_AudioStream* voice : voices) SDL_DestroyAudioStream(voice);
        if (device) SDL_CloseAudioDevice(device);
    }
    AudioManager(const AudioManager&) = delete;
    AudioManager& operator=(const AudioManager&) = delete;

    void playMusic(const std::string& file, float volume, float loopSec) {
        if (device) music.play(device, file, volume, loopSec);
    }

    // varyPitch：每次音高差一點點，不然一直重複很單調
    void play(SoundId id, float volume, bool varyPitch = false) {
        Uint64 now = SDL_GetTicks();
        if (!device || volume <= 0.0f || !sounds[id].isReady(now)) return;
        float speed = varyPitch ? 0.9f + SDL_randf() * 0.2f : 1.0f;
        for (SDL_AudioStream* voice : voices) {
            if (SDL_GetAudioStreamAvailable(voice) > 0) continue;   // 這個還在播，換下一個
            sounds[id].playOn(voice, volume, speed, now);
            return;
        }
    }
};
