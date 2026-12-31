#pragma once
// RaySeed Zero-Dependency Minimal 3D Spatial Audio Mixer
// Supports 3D distance attenuation, stereo panning from listener basis, channel groups
// (master, sfx, music, ui), uncompressed PCM WAV loading, procedural tone clips, and
// deterministic stereo mixdown (works identically in headless CI & live playback).
#include "json_lite.hpp"
#include "math_types.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#ifdef _WIN32
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
  #include <mmsystem.h>
#else
  #include <dlfcn.h>
#endif

namespace aether {

struct AudioClip {
    std::string name;
    uint32_t sampleRate = 48000;
    std::vector<float> samples; // mono float [-1, 1]
};

struct AudioVoice {
    uint32_t id = 0;
    std::string clipName;
    std::string group = "sfx"; // sfx, music, ui
    Vec3 position{0, 0, 0};
    bool spatial = true;
    bool loop = false;
    float volume = 1.0f;
    float minDist = 1.0f;
    float maxDist = 40.0f;
    size_t cursor = 0;
    bool active = true;
};

class AudioEngine3D {
public:
    static constexpr uint32_t SAMPLE_RATE = 48000;

    AudioEngine3D() {
        groupVolume["master"] = 1.0f;
        groupVolume["sfx"]    = 1.0f;
        groupVolume["music"]  = 0.7f;
        groupVolume["ui"]     = 0.9f;
        registerSynthTone("beep", 880.0f, 0.12f);
        registerSynthTone("click", 1400.0f, 0.04f);
    }

    void setListener(const Vec3& pos, const Vec3& forward, const Vec3& right) {
        std::lock_guard<std::mutex> lk(mtx);
        listenerPos = pos;
        listenerFwd = normalize(forward);
        listenerRight = normalize(right);
    }

    void setGroupVolume(const std::string& group, float vol) {
        std::lock_guard<std::mutex> lk(mtx);
        groupVolume[group] = std::clamp(vol, 0.0f, 2.0f);
    }

    float getGroupVolume(const std::string& group) const {
        std::lock_guard<std::mutex> lk(mtx);
        auto it = groupVolume.find(group);
        return (it != groupVolume.end()) ? it->second : 1.0f;
    }

    void registerSynthTone(const std::string& name, float freqHz, float durationSec) {
        AudioClip clip;
        clip.name = name;
        clip.sampleRate = SAMPLE_RATE;
        size_t n = size_t(std::max(0.01f, durationSec) * float(SAMPLE_RATE));
        clip.samples.resize(n);
        for (size_t i = 0; i < n; ++i) {
            float t = float(i) / float(SAMPLE_RATE);
            float env = 1.0f - (float(i) / float(n));
            clip.samples[i] = std::sin(6.2831853f * freqHz * t) * env * 0.5f;
        }
        std::lock_guard<std::mutex> lk(mtx);
        clips[name] = std::move(clip);
    }

    // Minimal PCM 16-bit WAV loader (mono or stereo -> mono mix)
    bool loadWavClip(const std::string& name, const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f.is_open()) return false;
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (bytes.size() < 44 || std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0)
            return false;
        uint16_t channels = uint16_t(bytes[22] | (bytes[23] << 8));
        uint32_t sr = uint32_t(bytes[24] | (bytes[25] << 8) | (bytes[26] << 16) | (bytes[27] << 24));
        uint16_t bits = uint16_t(bytes[34] | (bytes[35] << 8));
        if (channels == 0 || bits != 16) return false;
        size_t pos = 12;
        while (pos + 8 <= bytes.size()) {
            uint32_t csz = uint32_t(bytes[pos + 4] | (bytes[pos + 5] << 8) | (bytes[pos + 6] << 16) | (bytes[pos + 7] << 24));
            if (std::memcmp(bytes.data() + pos, "data", 4) == 0) {
                size_t dataStart = pos + 8;
                size_t dataEnd = std::min(bytes.size(), dataStart + csz);
                size_t frameBytes = size_t(channels) * 2;
                size_t frames = (dataEnd - dataStart) / frameBytes;
                AudioClip clip;
                clip.name = name;
                clip.sampleRate = sr ? sr : SAMPLE_RATE;
                clip.samples.resize(frames);
                for (size_t i = 0; i < frames; ++i) {
                    float sum = 0.0f;
                    for (uint16_t c = 0; c < channels; ++c) {
                        size_t o = dataStart + i * frameBytes + size_t(c) * 2;
                        int16_t s = int16_t(uint16_t(bytes[o]) | (uint16_t(bytes[o + 1]) << 8));
                        sum += float(s) / 32768.0f;
                    }
                    clip.samples[i] = sum / float(channels);
                }
                std::lock_guard<std::mutex> lk(mtx);
                clips[name] = std::move(clip);
                return true;
            }
            pos += 8 + csz;
        }
        return false;
    }

    uint32_t play3D(const std::string& clipName, const Vec3& pos, float volume = 1.0f,
                    const std::string& group = "sfx", bool loop = false, float minDist = 1.0f, float maxDist = 40.0f) {
        std::lock_guard<std::mutex> lk(mtx);
        if (clips.find(clipName) == clips.end()) return 0;
        AudioVoice v;
        v.id = ++nextVoiceId;
        v.clipName = clipName;
        v.group = group;
        v.position = pos;
        v.spatial = true;
        v.loop = loop;
        v.volume = std::clamp(volume, 0.0f, 4.0f);
        v.minDist = std::max(0.1f, minDist);
        v.maxDist = std::max(v.minDist + 0.1f, maxDist);
        voices.push_back(std::move(v));
        return nextVoiceId;
    }

    uint32_t play2D(const std::string& clipName, float volume = 1.0f, const std::string& group = "ui", bool loop = false) {
        std::lock_guard<std::mutex> lk(mtx);
        if (clips.find(clipName) == clips.end()) return 0;
        AudioVoice v;
        v.id = ++nextVoiceId;
        v.clipName = clipName;
        v.group = group;
        v.spatial = false;
        v.loop = loop;
        v.volume = std::clamp(volume, 0.0f, 4.0f);
        voices.push_back(std::move(v));
        return nextVoiceId;
    }

    void stopVoice(uint32_t voiceId) {
        std::lock_guard<std::mutex> lk(mtx);
        voices.erase(std::remove_if(voices.begin(), voices.end(),
                                    [voiceId](const AudioVoice& v) { return v.id == voiceId; }),
                     voices.end());
    }

    // Mix interleaved stereo float frames (outStereo.size() == frames * 2)
    void mixFrames(float* outStereo, size_t frames) {
        std::memset(outStereo, 0, frames * 2 * sizeof(float));
        std::lock_guard<std::mutex> lk(mtx);
        float master = groupVolume["master"];
        for (auto& v : voices) {
            if (!v.active) continue;
            auto cit = clips.find(v.clipName);
            if (cit == clips.end() || cit->second.samples.empty()) { v.active = false; continue; }
            const auto& smp = cit->second.samples;
            float gVol = master * (groupVolume.count(v.group) ? groupVolume[v.group] : 1.0f) * v.volume;
            float gainL = gVol, gainR = gVol;
            if (v.spatial) {
                Vec3 toS = v.position - listenerPos;
                float dist = length(toS);
                float att = 1.0f;
                if (dist > v.minDist) {
                    att = std::clamp(1.0f - (dist - v.minDist) / std::max(v.maxDist - v.minDist, 0.1f), 0.0f, 1.0f);
                    att *= att;
                }
                float pan = (dist > 1e-4f) ? std::clamp(dot(toS / dist, listenerRight), -1.0f, 1.0f) : 0.0f;
                gainL = gVol * att * std::sqrt(0.5f * (1.0f - pan));
                gainR = gVol * att * std::sqrt(0.5f * (1.0f + pan));
            }
            for (size_t i = 0; i < frames; ++i) {
                if (v.cursor >= smp.size()) {
                    if (v.loop) v.cursor = 0;
                    else { v.active = false; break; }
                }
                float s = smp[v.cursor++];
                outStereo[i * 2 + 0] += s * gainL;
                outStereo[i * 2 + 1] += s * gainR;
            }
        }
        voices.erase(std::remove_if(voices.begin(), voices.end(),
                                    [](const AudioVoice& v) { return !v.active; }),
                     voices.end());
        for (size_t i = 0; i < frames * 2; ++i) {
            outStereo[i] = std::clamp(outStereo[i], -1.0f, 1.0f);
        }
    }

    ~AudioEngine3D() { stopOutput(); }

    // Start zero-dependency OS audio playback thread (winmm waveOut on Windows, dynamic ALSA on Linux).
    // Safe to call in headless mode: silently stays inactive if no audio hardware is present.
    bool startOutput() {
        if (outputRunning.load()) return true;
#ifdef _WIN32
        HMODULE winmm = LoadLibraryA("winmm.dll");
        if (!winmm) return false;
        using FnOpen = MMRESULT (WINAPI*)(LPHWAVEOUT, UINT, LPCWAVEFORMATEX, DWORD_PTR, DWORD_PTR, DWORD);
        using FnPrep = MMRESULT (WINAPI*)(HWAVEOUT, LPWAVEHDR, UINT);
        using FnUnprep = MMRESULT (WINAPI*)(HWAVEOUT, LPWAVEHDR, UINT);
        using FnWrite = MMRESULT (WINAPI*)(HWAVEOUT, LPWAVEHDR, UINT);
        using FnClose = MMRESULT (WINAPI*)(HWAVEOUT);
        using FnReset = MMRESULT (WINAPI*)(HWAVEOUT);
        auto pOpen   = reinterpret_cast<FnOpen>(GetProcAddress(winmm, "waveOutOpen"));
        auto pPrep   = reinterpret_cast<FnPrep>(GetProcAddress(winmm, "waveOutPrepareHeader"));
        auto pUnprep = reinterpret_cast<FnUnprep>(GetProcAddress(winmm, "waveOutUnprepareHeader"));
        auto pWrite  = reinterpret_cast<FnWrite>(GetProcAddress(winmm, "waveOutWrite"));
        auto pClose  = reinterpret_cast<FnClose>(GetProcAddress(winmm, "waveOutClose"));
        auto pReset  = reinterpret_cast<FnReset>(GetProcAddress(winmm, "waveOutReset"));
        if (!pOpen || !pPrep || !pUnprep || !pWrite || !pClose || !pReset) {
            FreeLibrary(winmm);
            return false;
        }
        WAVEFORMATEX wfx{};
        wfx.wFormatTag = WAVE_FORMAT_PCM;
        wfx.nChannels = 2;
        wfx.nSamplesPerSec = SAMPLE_RATE;
        wfx.wBitsPerSample = 16;
        wfx.nBlockAlign = 4;
        wfx.nAvgBytesPerSec = SAMPLE_RATE * 4;
        HWAVEOUT hwo = nullptr;
        if (pOpen(&hwo, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR || !hwo) {
            FreeLibrary(winmm);
            return false;
        }
        outputBackend = "winmm";
        outputRunning.store(true);
        outputThread = std::thread([this, winmm, hwo, pPrep, pUnprep, pWrite, pClose, pReset]() {
            constexpr size_t FRAMES = 1024;
            constexpr int NBUFS = 3;
            std::vector<int16_t> pcm[NBUFS];
            WAVEHDR hdr[NBUFS]{};
            std::vector<float> fbuf(FRAMES * 2, 0.0f);
            for (int b = 0; b < NBUFS; ++b) {
                pcm[b].assign(FRAMES * 2, 0);
                hdr[b].lpData = reinterpret_cast<LPSTR>(pcm[b].data());
                hdr[b].dwBufferLength = DWORD(FRAMES * 2 * sizeof(int16_t));
                pPrep(hwo, &hdr[b], sizeof(WAVEHDR));
                pWrite(hwo, &hdr[b], sizeof(WAVEHDR));
            }
            while (outputRunning.load()) {
                bool anyQueued = false;
                for (int b = 0; b < NBUFS; ++b) {
                    if (hdr[b].dwFlags & WHDR_DONE) {
                        mixFrames(fbuf.data(), FRAMES);
                        for (size_t i = 0; i < FRAMES * 2; ++i) {
                            pcm[b][i] = int16_t(std::clamp(fbuf[i], -1.0f, 1.0f) * 32767.0f);
                        }
                        pWrite(hwo, &hdr[b], sizeof(WAVEHDR));
                        anyQueued = true;
                    }
                }
                if (!anyQueued) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            pReset(hwo);
            for (int b = 0; b < NBUFS; ++b) pUnprep(hwo, &hdr[b], sizeof(WAVEHDR));
            pClose(hwo);
            FreeLibrary(winmm);
        });
        return true;
#else
        void* alsa = dlopen("libasound.so.2", RTLD_LAZY);
        if (!alsa) return false;
        using FnOpen = int (*)(void**, const char*, int, int);
        using FnSetParams = int (*)(void*, int, int, unsigned int, unsigned int, int, unsigned int);
        using FnWriteI = long (*)(void*, const void*, unsigned long);
        using FnPrepare = int (*)(void*);
        using FnClose = int (*)(void*);
        auto pOpen = reinterpret_cast<FnOpen>(dlsym(alsa, "snd_pcm_open"));
        auto pSet  = reinterpret_cast<FnSetParams>(dlsym(alsa, "snd_pcm_set_params"));
        auto pWrite = reinterpret_cast<FnWriteI>(dlsym(alsa, "snd_pcm_writei"));
        auto pPrep  = reinterpret_cast<FnPrepare>(dlsym(alsa, "snd_pcm_prepare"));
        auto pClose = reinterpret_cast<FnClose>(dlsym(alsa, "snd_pcm_close"));
        if (!pOpen || !pSet || !pWrite || !pPrep || !pClose) {
            dlclose(alsa);
            return false;
        }
        void* pcmHandle = nullptr;
        // SND_PCM_STREAM_PLAYBACK = 0, SND_PCM_FORMAT_S16_LE = 2, SND_PCM_ACCESS_RW_INTERLEAVED = 3
        if (pOpen(&pcmHandle, "default", 0, 0) < 0 || !pcmHandle) {
            dlclose(alsa);
            return false;
        }
        if (pSet(pcmHandle, 2, 3, 2, SAMPLE_RATE, 1, 50000) < 0) {
            pClose(pcmHandle);
            dlclose(alsa);
            return false;
        }
        outputBackend = "alsa";
        outputRunning.store(true);
        outputThread = std::thread([this, alsa, pcmHandle, pWrite, pPrep, pClose]() {
            constexpr size_t FRAMES = 1024;
            std::vector<float> fbuf(FRAMES * 2, 0.0f);
            std::vector<int16_t> pcm(FRAMES * 2, 0);
            while (outputRunning.load()) {
                mixFrames(fbuf.data(), FRAMES);
                for (size_t i = 0; i < FRAMES * 2; ++i) {
                    pcm[i] = int16_t(std::clamp(fbuf[i], -1.0f, 1.0f) * 32767.0f);
                }
                long r = pWrite(pcmHandle, pcm.data(), FRAMES);
                if (r < 0) pPrep(pcmHandle);
            }
            pClose(pcmHandle);
            dlclose(alsa);
        });
        return true;
#endif
    }

    void stopOutput() {
        if (outputRunning.exchange(false)) {
            if (outputThread.joinable()) outputThread.join();
        }
    }

    Json toStatusJson() const {
        std::lock_guard<std::mutex> lk(mtx);
        Json j = Json::object();
        j["clipCount"] = Json(int(clips.size()));
        j["activeVoices"] = Json(int(voices.size()));
        j["outputRunning"] = Json(outputRunning.load());
        j["outputBackend"] = Json(outputBackend);
        Json gv = Json::object();
        for (const auto& kv : groupVolume) gv[kv.first] = Json(kv.second);
        j["groups"] = gv;
        return j;
    }

private:
    mutable std::mutex mtx;
    std::atomic<bool> outputRunning{false};
    std::string outputBackend = "software";
    std::thread outputThread;
    uint32_t nextVoiceId = 0;
    Vec3 listenerPos{0, 0, 0};
    Vec3 listenerFwd{0, 0, -1};
    Vec3 listenerRight{1, 0, 0};
    std::unordered_map<std::string, float> groupVolume;
    std::unordered_map<std::string, AudioClip> clips;
    std::vector<AudioVoice> voices;
};

} // namespace aether
