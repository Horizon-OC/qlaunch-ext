/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* Pain... and suffering.           */

#include "Frames.hpp"
#include "Sfx.hpp"
#include "Json.hpp"
#include "Qext.hpp"
#include "Packs.hpp"
#include <SDL3/SDL.h>
#include <pthread.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>

namespace Sfx {

    namespace {

        /// @brief Maximum data-driven clips in the registry.
        constexpr int kMaxClips = 192;

        /// @brief Maximum decoded SFX clips kept resident (LRU).
        constexpr int kSfxCacheMax = 4;

        /// @brief Maximum length of a clip id or asset name (S2 cue names reach 38 chars).
        constexpr int kIdMax = 64;

        /// @brief Output sample rate in Hz.
        constexpr int kOutRate = 48000;

        /// @brief Output channel count (stereo).
        constexpr int kOutCh = 2;

        /// @brief Mixer frames rendered per Tick().
        constexpr int kFramesPerTick = 800;

        /// @brief Ticks of PCM allowed to sit in the SDL audio queue.
        constexpr int kQueueTicks = 4;

        /// @brief Simultaneous UI voice count.
        constexpr int kVoices = 8;

        /// @brief Decoded PCM clip plus playback gain.
        struct Clip {
            const short *pcm;
            unsigned frames;
            unsigned ch;
            unsigned rate;
            float gain;
        };

        /// @brief Live voice playing one clip.
        struct Voice {
            const short *pcm;
            unsigned frames;
            unsigned ch;
            unsigned step;
            unsigned pos;
            float left, right;
            bool on;
            int slot;
            unsigned fade, fadeLeft; /* mixed frames; fade 0 = not stopping */
        };

        /// @brief Registry entry: metadata + lazily decoded PCM (LRU cached).
        struct RegClip {
            char id[kIdMax];
            char asset[kIdMax];
            char packDir[192];
            float db;
            Clip clip;
            bool jitter;
            unsigned lastUsed;
        };

        /// @brief Clip registry backing store.
        RegClip s_registry[kMaxClips];

        /// @brief Number of live entries in s_registry.
        int s_registryCount = 0;

        /// @brief Live mixer voices.
        Voice s_voices[kVoices];

        /// @brief Round-robin cursor into s_voices.
        unsigned s_voiceCursor = 0;

        /// @brief Maximum clip starts waiting on a link delay at once.
        constexpr int kPendingMax = 32;

        /// @brief Largest sfx_links.json the menu reads.
        constexpr unsigned kLinksSizeCap = 1024u * 1024u;

        /// @brief A clip start waiting for its link delay to elapse.
        struct Pending {
            int slot;
            float pitch;
            float framesLeft;
            bool on;
        };

        /// @brief Delayed starts, advanced once per Tick().
        Pending s_pending[kPendingMax];

        /// @brief Parsed pack link table (sfx_links.json); null until loaded.
        JxDoc *s_linkDoc = nullptr;

        /// @brief Text backing s_linkDoc (the parsed tokens point into it).
        unsigned char *s_linkText = nullptr;

        /// @brief Pack directory whose link table loads on the first PlayLink().
        char s_linkPackDir[192] = { 0 };

        /// @brief True once audio output is open.
        bool s_isReady = false;

        /// @brief Device-bound SDL audio stream (null when closed).
        SDL_AudioStream *s_audioStream = 0;

        /// @brief Scratch buffer holding one mixed tick.
        short s_mixBuffer[kFramesPerTick * kOutCh];

        /// @brief Ticks elapsed (seeds hover jitter).
        unsigned s_tickCount = 0;

        /// @brief Successful stream pushes.
        unsigned s_appendCount = 0;

        /// @brief Dropped or rejected stream pushes.
        unsigned s_appendFailCount = 0;

        /// @brief Total Play() calls accepted.
        unsigned s_playCount = 0;

        /// @brief RNG state for hover pitch jitter.
        unsigned s_randomState = 0x12345678;

        /// @brief True while video PCM mode mutes UI voices.
        bool s_videoMode = false;

        /// @brief True while paused: Tick() outputs silence, keeps the ring.
        bool s_videoPaused = false;

        /// @brief Guards the video ring (worker pushes, main thread drains).
        pthread_mutex_t s_videoMutex = PTHREAD_MUTEX_INITIALIZER;

        /// @brief Video PCM ring capacity in shorts (2s of stereo @48kHz).
        /// Mirrors sLaunch's two-second audio ring so the demuxer can read
        /// ~0.6s ahead without the mixer running dry (choppy audio).
        static constexpr unsigned kVidCap = 48000u * 2u * 2u;

        /// @brief Refill threshold in shorts (0.6s of stereo @48kHz).
        static constexpr unsigned kVidHungry = 48000u * 2u * 6u / 10u;

        /// @brief Video PCM ring buffer (allocated on VideoBegin to save memory).
        short *s_videoBuffer = nullptr;

        /// @brief Read head into s_videoBuffer.
        unsigned s_videoHead = 0;

        /// @brief Buffered (unplayed) sample count.
        unsigned s_videoLength = 0;

        /// @brief Total video samples queued since begin/seek.
        unsigned s_videoPlayed = 0;

        /// @brief Read a little-endian u32 from raw bytes.
        /// @param p Byte pointer (4 bytes available).
        /// @return Decoded value.
        unsigned Rd32(const unsigned char *p)
        {
            return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
        }

        /// @brief Parse a 16-bit PCM WAV blob into a Clip.
        /// @param d WAV bytes.
        /// @param n Byte count.
        /// @param c Output clip (zeroed on failure).
        /// @return True when the blob is 16-bit PCM mono/stereo.
        bool ParseWav(const unsigned char *d, unsigned n, Clip &c)
        {
            c.pcm = 0;
            c.frames = 0;
            c.ch = 0;
            c.rate = 0;

            if (!d || n < 44) {
                return false;
            }

            if (memcmp(d, "RIFF", 4) != 0 || memcmp(d + 8, "WAVE", 4) != 0) {
                return false;
            }

            unsigned fmt = 0;
            unsigned bits = 0;
            unsigned ch = 0;
            unsigned rate = 0;
            const short *data = 0;
            unsigned dframes = 0;
            unsigned off = 12;

            while (off + 8 <= n) {
                unsigned id = Rd32(d + off);
                unsigned sz = Rd32(d + off + 4);
                unsigned body = off + 8;

                if (body > n || sz > n) {
                    break;
                }

                unsigned avail = n - body;
                unsigned take = sz < avail ? sz : avail;

                if (id == 0x20746D66u) {
                    if (take >= 16) {
                        fmt = (unsigned)d[body] | ((unsigned)d[body + 1] << 8);
                        ch = (unsigned)d[body + 2] | ((unsigned)d[body + 3] << 8);
                        rate = Rd32(d + body + 4);
                        bits = (unsigned)d[body + 14] | ((unsigned)d[body + 15] << 8);
                    }
                } else if (id == 0x61746164u) {
                    if (ch >= 1 && ch <= 2 && take >= 2) {
                        data = (const short *)(d + body);
                        dframes = take / (2u * ch);
                    }
                }

                off = body + sz + (sz & 1u);
            }

            if (fmt != 1 || bits != 16 || ch < 1 || ch > 2 || !data || !dframes) {
                return false;
            }

            c.pcm = data;
            c.frames = dframes;
            c.ch = ch;
            c.rate = rate;
            return true;
        }

        static void StopVoicesUsing(const short *pcm)
        {
            if (!pcm)
                return;
            for (unsigned i = 0; i < kVoices; i++) {
                if (s_voices[i].on && s_voices[i].pcm == pcm)
                    s_voices[i].on = false;
            }
        }

        static bool IsPcmPlaying(const short *pcm)
        {
            if (!pcm)
                return false;
            for (unsigned i = 0; i < kVoices; i++) {
                if (s_voices[i].on && s_voices[i].pcm == pcm)
                    return true;
            }
            return false;
        }

        static void FreeDecoded(RegClip &r)
        {
            if (r.clip.pcm) {
                StopVoicesUsing(r.clip.pcm);
                free((void *)r.clip.pcm);
                r.clip.pcm = nullptr;
            }
            r.clip.frames = 0;
            r.clip.ch = 0;
            r.clip.rate = 0;
        }

        static void FreeDecodedIfIdle(RegClip &r)
        {
            if (r.clip.pcm && !IsPcmPlaying(r.clip.pcm))
                FreeDecoded(r);
        }

        /// @brief Clear the clip registry, freeing owned PCM.
        void ClearReg()
        {
            for (unsigned i = 0; i < kVoices; i++)
                s_voices[i].on = false;
            for (int i = 0; i < s_registryCount; i++)
                FreeDecoded(s_registry[i]);
            memset(s_registry, 0, sizeof(s_registry));
            s_registryCount = 0;
            for (int i = 0; i < kPendingMax; i++)
                s_pending[i].on = false;
        }

        static int DecodedCount()
        {
            int n = 0;
            for (int i = 0; i < s_registryCount; i++) {
                if (s_registry[i].clip.pcm)
                    n++;
            }
            return n;
        }

        static void EvictDecoded(int exceptSlot)
        {
            while (DecodedCount() >= kSfxCacheMax) {
                int victim = -1;
                for (int i = 0; i < s_registryCount; i++) {
                    if (i == exceptSlot || !s_registry[i].clip.pcm)
                        continue;
                    /* Never evict PCM still playing (would cut off SFX). */
                    if (IsPcmPlaying(s_registry[i].clip.pcm))
                        continue;
                    if (victim < 0 || s_registry[i].lastUsed < s_registry[victim].lastUsed)
                        victim = i;
                }
                if (victim < 0)
                    break; /* all cached clips playing; allow temporary overage */
                FreeDecoded(s_registry[victim]);
            }
        }

        static bool EnsureDecoded(int slot)
        {
            if (slot < 0 || slot >= s_registryCount)
                return false;
            RegClip &r = s_registry[slot];
            if (r.clip.pcm && r.clip.frames && r.clip.rate)
                return true;
            if (!r.packDir[0] || !r.asset[0])
                return false;

            char wavPath[320];
            snprintf(wavPath, sizeof(wavPath), "%s/assets/sfx/%s.wav", r.packDir, r.asset);
            wavPath[sizeof(wavPath) - 1] = 0;

            unsigned wavSize = 0;
            unsigned char *wavData = Packs::ReadFile(wavPath, 4 * 1024 * 1024, &wavSize);
            if (!wavData) {
                logging::LogLine("[sfx] missing '%s' for clip '%s'", wavPath, r.id);
                return false;
            }

            Clip c;
            c.gain = 1.0f;
            c.pcm = 0;
            c.frames = 0;
            c.ch = 0;
            c.rate = 0;
            bool ok = ParseWav(wavData, wavSize, c) && c.rate >= 8000 && c.rate <= 96000;
            if (ok) {
                unsigned pcmBytes = c.frames * (unsigned)c.ch * sizeof(short);
                short *ownedPcm = (short *)malloc(pcmBytes);
                if (ownedPcm) {
                    memcpy(ownedPcm, c.pcm, pcmBytes);
                    c.pcm = ownedPcm;
                    c.gain = powf(10.0f, r.db / 20.0f);
                    EvictDecoded(slot);
                    r.clip = c;
                } else {
                    ok = false;
                }
            }
            free(wavData);
            return ok && r.clip.pcm != nullptr;
        }

        /// @brief Store clip metadata, replacing any same-id entry (PCM loaded lazily).
        /// @return Slot index, or -1 when the registry is full/invalid.
        int RegisterClip(const char *id, const char *asset, float db, bool jitter,
                         const char *packDir)
        {
            if (!id || !id[0] || !asset || !asset[0] || !packDir || !packDir[0])
                return -1;

            for (int i = 0; i < s_registryCount; i++) {
                if (strncmp(s_registry[i].id, id, kIdMax) == 0) {
                    FreeDecoded(s_registry[i]);
                    RegClip &r = s_registry[i];
                    snprintf(r.asset, sizeof(r.asset), "%s", asset);
                    snprintf(r.packDir, sizeof(r.packDir), "%s", packDir);
                    r.db = db;
                    r.jitter = jitter;
                    r.lastUsed = 0;
                    return i;
                }
            }

            if (s_registryCount >= kMaxClips)
                return -1;

            RegClip *r = &s_registry[s_registryCount];
            memset(r, 0, sizeof(*r));
            snprintf(r->id, sizeof(r->id), "%s", id);
            snprintf(r->asset, sizeof(r->asset), "%s", asset);
            snprintf(r->packDir, sizeof(r->packDir), "%s", packDir);
            r->db = db;
            r->jitter = jitter;
            return s_registryCount++;
        }

        /// @brief Whether an sfx asset name is safe to join into a pack path.
        /// @param assetName Asset name from sfx.json.
        /// @return True when separator/traversal free.
        bool IsAssetNameUsable(const char *assetName)
        {
            if (!assetName || !assetName[0] || strlen(assetName) >= kIdMax)
                return false;
            for (const char *cursor = assetName; *cursor; cursor++) {
                char current = *cursor;
                bool lower = current >= 'a' && current <= 'z';
                bool upper = current >= 'A' && current <= 'Z';
                bool digit = current >= '0' && current <= '9';
                if (!lower && !upper && !digit && current != '_')
                    return false;
            }
            return true;
        }

        /// @brief Read a float field from a JSON object token.
        /// @param d Parsed document.
        /// @param obj Object token.
        /// @param key Field name.
        /// @param dflt Default when missing or malformed.
        /// @return Parsed value or default.
        float JFloat(const JxDoc &d, int obj, const char *key, float dflt)
        {
            int t = Jx::ObjGet(d, obj, key);

            if (Jx::TokType(d, t) != 4) {
                return dflt;
            }

            int len = d.toks[t].end - d.toks[t].start;

            if (len <= 0 || len > 32) {
                return dflt;
            }

            char buf[40];
            memcpy(buf, d.text + d.toks[t].start, (unsigned)len);
            buf[len] = 0;
            return strtof(buf, NULL);
        }

        /// @brief Read a boolean field from a JSON object token.
        /// @param d Parsed document.
        /// @param obj Object token.
        /// @param key Field name.
        /// @param dflt Default when missing.
        /// @return Parsed value or default.
        bool JFlag(const JxDoc &d, int obj, const char *key, bool dflt)
        {
            int t = Jx::ObjGet(d, obj, key);

            if (Jx::TokType(d, t) != 4) {
                return dflt;
            }

            return Jx::IsTrue(d, t);
        }

        /// @brief Read a string field from a JSON object token.
        /// @param d Parsed document.
        /// @param obj Object token.
        /// @param key Field name.
        /// @param out Output buffer.
        /// @param cap Buffer capacity.
        void JName(const JxDoc &d, int obj, const char *key, char *out, unsigned cap)
        {
            int t = Jx::ObjGet(d, obj, key);

            if (Jx::Str(d, t, out, cap) < 0 && cap) {
                out[0] = 0;
            }
        }

        /// @brief Start a voice for a registry slot.
        /// @param slot Registry slot from IdOf().
        /// @param pitch Playback rate multiplier, clamped 0.25-4.0.
        void StartVoice(int slot, float pitch, float pan = 0.0f)
        {
            if (!s_isReady || slot < 0 || slot >= s_registryCount)
                return;
            if (s_videoMode)
                return;
            if (!EnsureDecoded(slot))
                return;

            RegClip &r = s_registry[slot];
            r.lastUsed = ++s_tickCount;
            if (!r.clip.pcm || !r.clip.frames || !r.clip.rate)
                return;

            Voice &v = s_voices[s_voiceCursor];
            s_voiceCursor = (s_voiceCursor + 1u) % kVoices;
            v.pcm = r.clip.pcm;
            v.frames = r.clip.frames;
            v.ch = r.clip.ch;
            v.slot = slot;
            v.fade = v.fadeLeft = 0;

            float p = pitch;

            if (r.jitter) {
                s_randomState = s_randomState * 1664525u + 1013904223u + (s_tickCount++);
                float u = (float)(s_randomState >> 8) * (1.0f / 16777216.0f);
                p = powf(1.3f, u * 2.0f - 1.0f);
            }

            if (p < 0.25f) {
                p = 0.25f;
            } else if (p > 4.0f) {
                p = 4.0f;
            }

            v.step = (unsigned)((double)r.clip.rate * (double)p * 65536.0 / (double)kOutRate);

            if (!v.step) {
                v.step = 1;
            }

            v.pos = 0;
            /* The square-root law, unchanged in the middle. */
            pan = pan < -1.0f ? -1.0f : pan > 1.0f ? 1.0f : pan;
            v.left = r.clip.gain * sqrtf(1.0f - pan);
            v.right = r.clip.gain * sqrtf(1.0f + pan);
            v.on = true;
            s_playCount++;
        }

        /// @brief Start a clip now, or once delayFrames Tick() calls have passed.
        /// @param slot Registry slot from IdOf().
        /// @param pitch Playback rate multiplier.
        /// @param delayFrames Delay in frames at the menu tick rate (0 = now).
        void QueueVoice(int slot, float pitch, int delayFrames)
        {
            if (slot < 0)
                return;
            if (delayFrames <= 0) {
                StartVoice(slot, pitch);
                return;
            }
            for (int i = 0; i < kPendingMax; i++) {
                if (!s_pending[i].on) {
                    s_pending[i].slot = slot;
                    s_pending[i].pitch = pitch;
                    s_pending[i].framesLeft = (float)delayFrames;
                    s_pending[i].on = true;
                    return;
                }
            }
            logging::LogLine("[sfx] delayed queue full, dropped '%s'", s_registry[slot].id);
        }

        /// @brief Count delayed starts down by the time passed and start those that are due.
        /// A delay of N starts on the Nth Tick() after it was queued.
        void AdvancePending()
        {
            for (int i = 0; i < kPendingMax; i++) {
                Pending &p = s_pending[i];
                if (!p.on)
                    continue;
                if (p.framesLeft > 1.0f + 0.001f) {
                    p.framesLeft -= FrameClock::Step();
                    continue;
                }
                p.on = false;
                StartVoice(p.slot, p.pitch);
            }
        }

        /// @brief Release the pack link table.
        void FreeLinks()
        {
            if (s_linkDoc) {
                free(s_linkDoc->toks);
                free(s_linkDoc);
                s_linkDoc = nullptr;
            }
            free(s_linkText);
            s_linkText = nullptr;
        }

        /// @brief Load <pack>/assets/sfx_links.json. Optional: PlayLink is silent without it.
        /// @param packDir Theme pack directory (may be null).
        void LoadLinks(const char *packDir)
        {
            FreeLinks();
            if (!packDir || !packDir[0])
                return;

            char linksPath[256];
            snprintf(linksPath, sizeof(linksPath), "%s/assets/sfx_links.json", packDir);
            linksPath[sizeof(linksPath) - 1] = 0;

            unsigned textSize = 0;
            unsigned char *text = Packs::ReadFile(linksPath, kLinksSizeCap, &textSize);
            if (!text) {
                logging::LogLine("[sfx] no sfx_links.json, link playback disabled");
                return;
            }

            JxDoc *doc = (JxDoc *)calloc(1, sizeof(JxDoc));
            if (!doc || !Jx::Parse(*doc, (const char *)text, textSize)) {
                logging::LogLine("[sfx] sfx_links.json did not parse");
                free(doc);
                free(text);
                return;
            }
            s_linkDoc = doc;
            s_linkText = text;
            if (Jx::ObjGet(*doc, 0, "elements") < 0)
                logging::LogLine("[sfx] sfx_links.json has no \"elements\"");
        }

    } // namespace

    /// @brief Initialize SDL audio output and load the pack clip registry.
    /// Clips come only from the pack (assets/sfx.json + assets/sfx/*.wav);
    /// a missing registry logs and leaves playback silent.
    /// @param packDir Theme pack directory (may be null).
    /// @return True when audio is ready (registry may still be empty).
    bool Init(const char *packDir)
    {
        if (s_isReady) {
            return true;
        }

        memset(s_voices, 0, sizeof(s_voices));
        memset(s_mixBuffer, 0, sizeof(s_mixBuffer));

        if (!LoadAuto(packDir)) {
            logging::LogLine("[sfx] no pack registry, playback silent");
        }

        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            logging::LogLine("[sfx] SDL audio init failed: %s", SDL_GetError());
            return false;
        }

        SDL_AudioSpec spec;
        spec.format = SDL_AUDIO_S16;
        spec.channels = kOutCh;
        spec.freq = kOutRate;
        s_audioStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);

        if (!s_audioStream) {
            logging::LogLine("[sfx] Can't open stream, error: %s", SDL_GetError());
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            return false;
        }

        if (!SDL_ResumeAudioStreamDevice(s_audioStream)) {
            logging::LogLine("[sfx] Can't resume stream, error: %s", SDL_GetError());
            SDL_DestroyAudioStream(s_audioStream);
            s_audioStream = 0;
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            return false;
        }

        s_isReady = true;
        return true;
    }

    /// @brief Shut down voices and audio output.
    void Shutdown()
    {
        for (unsigned i = 0; i < kVoices; i++) {
            s_voices[i].on = false;
        }

        if (s_audioStream) {
            SDL_DestroyAudioStream(s_audioStream);
            s_audioStream = 0;
        }

        if (s_isReady) {
            s_isReady = false;
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        }
        ClearReg();
        FreeLinks();
        pthread_mutex_lock(&s_videoMutex);
        s_videoMode = false;
        s_videoPaused = false;
        s_videoHead = 0;
        s_videoLength = 0;
        short *vbuf = s_videoBuffer;
        s_videoBuffer = nullptr;
        pthread_mutex_unlock(&s_videoMutex);
        free(vbuf);
    }

    /// @brief Play a clip by its data-driven id.
    /// @param name Clip id from sfx.json (for example "Cmn_Btn_Decide").
    /// @param pitch Playback rate multiplier, clamped 0.25-4.0.
    void Stop(const char *name, int fadeFrames)
    {
        const int slot = IdOf(name);
        const unsigned fade = fadeFrames > 0 ? (unsigned)fadeFrames * (unsigned)kFramesPerTick : 1u;
        for (unsigned i = 0; i < kVoices; i++) {
            Voice &v = s_voices[i];
            if (slot >= 0 && v.on && v.slot == slot && !v.fade) {
                v.fade = v.fadeLeft = fade;
            }
        }
    }

    void PlayByName(const char *name, float pitch, float pan)
    {
        StartVoice(IdOf(name), pitch, pan);
    }

    /// @brief Play the sound the S2 link table ties to a UI element's event.
    /// @param element UI element name (for example "LHomeBtnAppletCtrl").
    /// @param event Event name (for example "select_Cursor_Valid_Trig_Trig").
    /// @param pitch Playback rate multiplier, clamped 0.25-4.0.
    /// @return True when a link matched a registered clip (may start after its delay).
    bool PlayLink(const char *element, const char *event, float pitch)
    {
        if (!element || !element[0] || !event || !event[0])
            return false;

        if (!s_linkDoc && s_linkPackDir[0]) {
            LoadLinks(s_linkPackDir);
            s_linkPackDir[0] = 0; /* one attempt per pack */
        }

        if (!s_linkDoc)
            return false;

        const JxDoc &d = *s_linkDoc;
        int link = Jx::ObjGet(d, Jx::ObjGet(d, Jx::ObjGet(d, 0, "elements"), element), event);
        if (link < 0)
            return false;

        /* "clip", or {"clip", "delay"} when the start is delayed. */
        const bool delayed = Jx::TokType(d, link) == 1;
        char clip[kIdMax] = { 0 };
        if (Jx::Str(d, delayed ? Jx::ObjGet(d, link, "clip") : link, clip, sizeof(clip)) < 0)
            return false;

        int slot = IdOf(clip);
        if (slot < 0)
            return false;

        QueueVoice(slot, pitch, delayed ? (int)Jx::Num(d, Jx::ObjGet(d, link, "delay"), 0) : 0);
        return true;
    }

    /// @brief Resolve a clip name to its registry slot.
    /// @param name Clip id from sfx.json.
    /// @return Slot index, or -1 when missing.
    int IdOf(const char *name)
    {
        if (!name || !name[0]) {
            return -1;
        }

        for (int i = 0; i < s_registryCount; i++) {
            if (strncmp(s_registry[i].id, name, kIdMax) == 0) {
                return i;
            }
        }

        return -1;
    }

    /// @brief Number of clips in the registry.
    /// @return Clip count.
    int ClipCount()
    {
        return s_registryCount;
    }

    /// @brief Look up a clip id by slot.
    /// @param slot Registry slot from IdOf().
    /// @return Clip id string, or "" when out of range.
    const char *ClipName(int slot)
    {
        if (slot < 0 || slot >= s_registryCount) {
            return "";
        }

        return s_registry[slot].id;
    }

    /// @brief Load the clip registry from a JSON buffer with pack wav lookup.
    /// @param json JSON text with a "clips" array.
    /// @param len Text length in bytes.
    /// @param packDir Theme pack directory for assets/sfx/*.wav (may be null).
    /// @return True when at least one clip loaded.
    bool LoadJsonPack(const char *json, unsigned len, const char *packDir)
    {
        JxDoc doc;

        if (!Jx::Parse(doc, json, len)) {
            return false;
        }

        if (Jx::TokType(doc, 0) != 1) {
            return false;
        }

        int clips = Jx::ObjGet(doc, 0, "clips");

        if (Jx::TokType(doc, clips) != 2) {
            return false;
        }

        ClearReg();
        int n = Jx::ArrSize(doc, clips);

        for (int i = 0; i < n; i++) {
            int on = Jx::ArrAt(doc, clips, i);

            if (Jx::TokType(doc, on) != 1) {
                continue;
            }

            char id[kIdMax] = { 0 };
            char asset[kIdMax] = { 0 };
            JName(doc, on, "id", id, sizeof(id));
            JName(doc, on, "asset", asset, sizeof(asset));

            if (!id[0] || !asset[0] || !IsAssetNameUsable(asset))
                continue;

            float db = JFloat(doc, on, "db", 0.0f);
            bool jitter = JFlag(doc, on, "jitter", false);
            if (RegisterClip(id, asset, db, jitter, packDir) >= 0)
                logging::LogLine("[sfx] clip '%s' registered (lazy)", id);
        }

        return s_registryCount > 0;
    }

    /// @brief Load the pack assets/sfx.json registry (pack-only, no fallback).
    /// @param packDir Theme pack directory (may be null).
    /// @return True when at least one clip loaded.
    bool LoadAuto(const char *packDir)
    {
        if (!packDir || !packDir[0]) {
            return false;
        }

        char jsonPath[256];
        snprintf(jsonPath, sizeof(jsonPath), "%s/assets/sfx.json", packDir);
        jsonPath[sizeof(jsonPath) - 1] = 0;

        unsigned jsonSize = 0;
        unsigned char *jsonData = Packs::ReadFile(jsonPath, 65536, &jsonSize);

        if (!jsonData) {
            return false;
        }

        /* The link table costs several hundred KB: load it on first use only. */
        FreeLinks();
        snprintf(s_linkPackDir, sizeof(s_linkPackDir), "%s", packDir ? packDir : "");
        bool jsonOk = LoadJsonPack((const char *)jsonData, jsonSize, packDir);
        free(jsonData);
        return jsonOk;
    }

    /// @brief Mix one tick of the clips that are playing.
    static void MixVoices(short *dst)
    {
        for (unsigned f = 0; f < (unsigned)kFramesPerTick; f++) {
            int l = 0;
            int r = 0;

            for (unsigned vi = 0; vi < kVoices; vi++) {
                Voice &v = s_voices[vi];

                if (!v.on) {
                    continue;
                }

                unsigned idx = v.pos >> 16;

                if (idx >= v.frames) {
                    v.on = false;
                    continue;
                }

                unsigned fr8 = (v.pos >> 8) & 255u;
                unsigned nx = idx + 1u < v.frames ? idx + 1u : idx;
                int s0l;
                int s0r;
                int s1l;
                int s1r;

                if (v.ch == 1) {
                    s0l = v.pcm[idx];
                    s0r = s0l;
                    s1l = v.pcm[nx];
                    s1r = s1l;
                } else {
                    s0l = v.pcm[idx * 2u];
                    s0r = v.pcm[idx * 2u + 1u];
                    s1l = v.pcm[nx * 2u];
                    s1r = v.pcm[nx * 2u + 1u];
                }

                float fade = 1.0f;
                if (v.fade) {
                    fade = (float)v.fadeLeft / (float)v.fade;
                    if (!v.fadeLeft--) {
                        v.on = false;
                        continue;
                    }
                }

                l += (int)((float)(s0l + (((s1l - s0l) * (int)fr8) >> 8)) * v.left * fade);
                r += (int)((float)(s0r + (((s1r - s0r) * (int)fr8) >> 8)) * v.right * fade);
                v.pos += v.step;
            }

            if (l > 32767) {
                l = 32767;
            } else if (l < -32768) {
                l = -32768;
            }

            if (r > 32767) {
                r = 32767;
            } else if (r < -32768) {
                r = -32768;
            }

            dst[f * 2u] = (short)l;
            dst[f * 2u + 1u] = (short)r;
        }
    }

    void Finish()
    {
        constexpr int kMaxTicks = 180;

        if (!s_isReady || !s_audioStream || s_videoMode) {
            return;
        }
        for (int i = 0; i < kMaxTicks; i++) {
            bool playing = false;
            for (const Voice &voice : s_voices) {
                playing = playing || voice.on;
            }
            if (!playing) {
                return;
            }
            MixVoices(s_mixBuffer);
            SDL_PutAudioStreamData(s_audioStream, s_mixBuffer, kFramesPerTick * kOutCh * (int)sizeof(short));
        }
    }

    /// @brief Mix one tick and queue it on the SDL audio stream. Call every frame.
    void Tick()
    {
        if (!s_isReady) {
            return;
        }
        if (!s_audioStream) {
            if (!SDL_WasInit(SDL_INIT_AUDIO)) {
                SDL_InitSubSystem(SDL_INIT_AUDIO);
            }
            SDL_AudioSpec spec;
            spec.format = SDL_AUDIO_S16;
            spec.channels = kOutCh;
            spec.freq = kOutRate;
            s_audioStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
            if (s_audioStream) {
                SDL_ResumeAudioStreamDevice(s_audioStream);
                s_appendFailCount = 0;
            } else {
                return;
            }
        }

        AdvancePending();

        /* A mix of one 60 Hz frame. A faster loop finds the queue full some of the time, and then nothing
           is mixed: what is mixed and not queued would be skipped over. */
        const int tickBytes = kFramesPerTick * kOutCh * (int)sizeof(short);
        if (SDL_GetAudioStreamQueued(s_audioStream) >= kQueueTicks * tickBytes) {
            return;
        }

        short *dst = s_mixBuffer;

        if (s_videoMode) {
            pthread_mutex_lock(&s_videoMutex);

            if (s_videoPaused || !s_videoBuffer) {
                for (unsigned f = 0; f < (unsigned)kFramesPerTick * (unsigned)kOutCh; f++) {
                    dst[f] = 0;
                }

                pthread_mutex_unlock(&s_videoMutex);
            } else {
                for (unsigned f = 0; f < (unsigned)kFramesPerTick * (unsigned)kOutCh; f++) {
                    if (s_videoLength > 0) {
                        dst[f] = s_videoBuffer[s_videoHead];
                        s_videoHead = (s_videoHead + 1u) % kVidCap;
                        s_videoLength--;
                    } else {
                        dst[f] = 0;
                    }
                }

                pthread_mutex_unlock(&s_videoMutex);
            }

            s_videoPlayed += kFramesPerTick;
        } else {
            MixVoices(dst);
        }

        if (SDL_PutAudioStreamData(s_audioStream, dst, tickBytes)) {
            s_appendCount++;
        } else {
            s_appendFailCount++;
            /* Reopen audio device if it was lost (e.g. after game exit). */
            if (s_appendFailCount > 10) {
                SDL_DestroyAudioStream(s_audioStream);
                s_audioStream = 0;
                SDL_AudioSpec spec;
                spec.format = SDL_AUDIO_S16;
                spec.channels = kOutCh;
                spec.freq = kOutRate;
                s_audioStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
                if (s_audioStream) {
                    SDL_ResumeAudioStreamDevice(s_audioStream);
                    s_appendFailCount = 0;
                } else {
                    s_isReady = false;
                }
            }
        }
    }

    /// @brief Mute UI voices and start queuing video PCM.
    void VideoBegin()
    {
        for (unsigned i = 0; i < kVoices; i++) {
            s_voices[i].on = false;
        }

        pthread_mutex_lock(&s_videoMutex);
        if (!s_videoBuffer)
            s_videoBuffer = (short *)malloc(kVidCap * sizeof(short));
        s_videoMode = s_videoBuffer != nullptr;
        s_videoPaused = false;
        s_videoHead = 0;
        s_videoLength = 0;
        pthread_mutex_unlock(&s_videoMutex);
        s_videoPlayed = 0;
    }

    /// @brief Stop video PCM mode and drain the video buffer.
    void VideoEnd()
    {
        pthread_mutex_lock(&s_videoMutex);
        s_videoMode = false;
        s_videoPaused = false;
        s_videoHead = 0;
        s_videoLength = 0;
        short *buf = s_videoBuffer;
        s_videoBuffer = nullptr;
        pthread_mutex_unlock(&s_videoMutex);
        free(buf);
    }

    /// @brief Push interleaved stereo PCM into the video buffer.
    /// @param pcm Interleaved frames, or null to ignore.
    /// @param frames Frame count (stereo pairs).
    void VideoPush(const short *pcm, unsigned frames)
    {
        if (!pcm) {
            return;
        }

        pthread_mutex_lock(&s_videoMutex);

        if (s_videoBuffer) {
            for (unsigned i = 0; i < frames * 2u; i++) {
                if (s_videoLength >= kVidCap)
                    break;
                s_videoBuffer[(s_videoHead + s_videoLength) % kVidCap] = pcm[i];
                s_videoLength++;
            }
        }

        pthread_mutex_unlock(&s_videoMutex);
    }

    /// @brief Seek the video clock without pushing samples.
    /// @param secs New clock position in seconds.
    void VideoSeekTo(double secs)
    {
        pthread_mutex_lock(&s_videoMutex);
        s_videoHead = 0;
        s_videoLength = 0;
        pthread_mutex_unlock(&s_videoMutex);
        s_videoPlayed = secs > 0.0 ? (unsigned)(secs * 48000.0) : 0u;
    }

    /// @brief Whether the video buffer wants more PCM.
    /// @return True when below the refill threshold.
    bool VideoHungry()
    {
        pthread_mutex_lock(&s_videoMutex);
        bool hungry = s_videoLength < kVidHungry;
        pthread_mutex_unlock(&s_videoMutex);
        return hungry;
    }

    /// @brief Give buffered video audio in seconds.
    /// @return Buffered seconds (0 when empty).
    double VideoBuffered()
    {
        pthread_mutex_lock(&s_videoMutex);
        double secs = (double)s_videoLength / (48000.0 * 2.0);
        pthread_mutex_unlock(&s_videoMutex);
        return secs;
    }

    /// @brief Hold or release video PCM output (pause without draining).
    /// @param paused True to output silence and keep buffered PCM.
    void VideoSetPaused(bool paused)
    {
        pthread_mutex_lock(&s_videoMutex);
        s_videoPaused = paused;
        pthread_mutex_unlock(&s_videoMutex);
    }

    /// @brief Give the video clock in seconds.
    /// @return Seconds played.
    double VideoTime()
    {
        return (double)s_videoPlayed / 48000.0;
    }

    /// @brief Free cached decoded SFX PCM to reduce memory (clips reload on play).
    ///        Playing clips are preserved so SFX aren't cut off.
    void Trim()
    {
        for (int i = 0; i < s_registryCount; i++)
            FreeDecodedIfIdle(s_registry[i]);
        /* Free video ring when not in active video mode. */
        pthread_mutex_lock(&s_videoMutex);
        if (!s_videoMode && s_videoBuffer) {
            free(s_videoBuffer);
            s_videoBuffer = nullptr;
            s_videoHead = 0;
            s_videoLength = 0;
        }
        pthread_mutex_unlock(&s_videoMutex);
    }

} /* namespace Sfx */
