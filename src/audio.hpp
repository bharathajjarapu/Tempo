#pragma once
#include <xaudio2.h>
#include <cstring>
#include <random>
#include "session.hpp"

// The embedded clips are PCM16, mono or stereo at 44.1 kHz.
inline XAUDIO2_BUFFER clip(int id, int& channels)
{
    auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!resource) return {};
    auto bytes = static_cast<const BYTE*>(LockResource(LoadResource(nullptr, resource)));
    DWORD size = SizeofResource(nullptr, resource);
    if (!bytes || size < 12 || memcmp(bytes, "RIFF", 4) || memcmp(bytes + 8, "WAVE", 4)) return {};
    channels = 0;
    for (DWORD pos = 12; pos + 8 <= size;)
    {
        DWORD count;
        memcpy(&count, bytes + pos + 4, 4);
        if (count > size - pos - 8) break;
        if (!memcmp(bytes + pos, "fmt ", 4) && count >= 16)
        {
            WAVEFORMATEX format{};
            memcpy(&format, bytes + pos + 8, 16);
            if (format.wFormatTag != WAVE_FORMAT_PCM || format.nSamplesPerSec != 44100 ||
                format.wBitsPerSample != 16 || format.nChannels < 1 || format.nChannels > 2)
                return {};
            channels = format.nChannels;
        }
        if (!memcmp(bytes + pos, "data", 4) && channels)
        {
            XAUDIO2_BUFFER buffer{};
            buffer.AudioBytes = count;
            buffer.pAudioData = bytes + pos + 8;
            buffer.Flags = XAUDIO2_END_OF_STREAM;
            return buffer;
        }
        pos += 8 + count + (count & 1);
    }
    return {};
}

class Audio
{
    IXAudio2* engine = nullptr;
    IXAudio2MasteringVoice* master = nullptr;
    IXAudio2SourceVoice* voices[2][4]{};
    unsigned next[2]{};
    std::minstd_rand random{std::random_device{}()};
    XAUDIO2_BUFFER clips[5]{};
    int channels[5]{};

  public:
    bool load(int pack)
    {
        for (auto& group : voices)
            for (auto voice : group)
                if (voice)
                {
                    voice->Stop();
                    voice->FlushSourceBuffers();
                }
        if (!pack) return true;
        for (int i = 0; i < 5; ++i)
            clips[i] = clip(100 + (pack - 1) * 5 + i, channels[i]);
        if (!engine && FAILED(XAudio2Create(&engine, 0, XAUDIO2_DEFAULT_PROCESSOR))) return false;
        if (!master && FAILED(engine->CreateMasteringVoice(&master))) return false;
        for (WORD ch = 1; ch <= 2; ++ch)
        {
            WAVEFORMATEX f{WAVE_FORMAT_PCM, ch, 44100, DWORD(88200 * ch), WORD(ch * 2), 16, 0};
            for (auto& voice : voices[ch - 1])
                if (!voice && FAILED(engine->CreateSourceVoice(&voice, &f))) return false;
        }
        return true;
    }

    void play(const Preferences& prefs, int index = -1)
    {
        if (!prefs.pack || !prefs.volume || !master) return;
        if (index < 0) index = std::uniform_int_distribution<int>(0, 2)(random);
        if (!clips[index].AudioBytes) return;
        int group = channels[index] - 1;
        auto voice = voices[group][next[group]++ % 4];
        if (!voice) return;
        voice->Stop();
        voice->FlushSourceBuffers();
        voice->SetVolume(prefs.volume * .01f * (index == 3 ? .6f : index == 4 ? .7f : 1.f));
        voice->SubmitSourceBuffer(&clips[index]);
        voice->Start();
    }

    ~Audio()
    {
        for (auto& group : voices)
            for (auto voice : group)
                if (voice) voice->DestroyVoice();
        if (master) master->DestroyVoice();
        if (engine) engine->Release();
    }
};
