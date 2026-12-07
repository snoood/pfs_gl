/*
 * pfs_audio_sdl.c - audio output and the music player.
 *
 * One SDL audio device (48 kHz, stereo, float). The mixer callback runs on
 * SDL's audio thread and pulls from the current music track:
 *
 *   decoder (stb_vorbis for OGG, raw PCM for WAV)
 *        -> SDL_AudioStream (converts the track's rate / channels / format
 *           to the device's, so every track plays at normal speed)
 *        -> level meter -> volume -> device
 *
 * Sound effects are decoded whole at load time and converted once to the
 * device format; up to PFS_SOUND_VOICES instances are mixed on top of the
 * music:  (music x music volume + sum(sound x its volume)) x master -> clamp.
 * The master volume is applied last, after every level and trigger has
 * been measured, so it never changes them.
 *
 * Trigger flags: each sound keeps a "peak map" (for every device frame of
 * the converted sample, the loudest original sample value that maps to
 * it), so the threshold is tested against the file's own sample values,
 * not resampled ones. The mixer accumulates peak x volume per sound;
 * audio_tick() latches that into the per-frame flag at the start of each
 * game frame and clears the accumulator.
 *
 * Public calls take the device lock while they touch shared state (the
 * callback runs with the same lock held).
 */
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pfs_internal.h"

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#define CHUNK_FRAMES 2048

enum { MUS_OGG, MUS_WAV };

struct pfs_music {
    int kind;
    uint8_t *owned;            /* our copy of the file, if any       */
    const uint8_t *data;       /* OGG file bytes                     */
    size_t size;
    Uint8 *pcm;                /* WAV: decoded PCM (SDL-allocated)   */
    Uint32 pcm_len;
    SDL_AudioFormat fmt;       /* format fed into the stream         */
    int channels, rate, frame_bytes;
    uint64_t length;           /* sample frames                      */
    struct pfs_music *next;
};

static struct {
    int ok;
    SDL_AudioDeviceID dev;
    SDL_AudioSpec spec;
    pfs_music *list;

    /* player (shared with the audio thread - lock to touch) */
    pfs_music *cur;
    int loop, ended;
    stb_vorbis *vorb;
    size_t pcm_pos;
    SDL_AudioStream *stream;
    float volume;
    float master;              /* master volume: final mix only, never triggers */
    float level;
    uint64_t out_frames;       /* device frames delivered for this track */
    float chunk[CHUNK_FRAMES * 8];

    /* sound effects (shared with the audio thread - lock to touch) */
    pfs_sound *sounds;
    struct voice { pfs_sound *s; uint32_t pos; int loop; unsigned order; } voices[PFS_SOUND_VOICES];
    unsigned voice_order;
} A;

struct pfs_sound {
    float *play;               /* converted to the device format       */
    float *peak;               /* per play frame: max |original sample| */
    uint32_t play_frames;
    uint64_t src_frames;
    int rate, channels;        /* the file's own                        */
    float volume, trigger;
    float peak_acc;            /* mixer: max peak x volume since latch  */
    float level;               /* latched for this game frame           */
    int flag;
    struct pfs_sound *next;
};

static void lock(void)   { if (A.ok) SDL_LockAudioDevice(A.dev); }
static void unlock(void) { if (A.ok) SDL_UnlockAudioDevice(A.dev); }

/* ------------------------------------------------------------ mixer side */

static void rewind_source(void)
{
    if (A.vorb) stb_vorbis_seek_start(A.vorb);
    A.pcm_pos = 0;
}

/* Push one chunk of source audio into the conversion stream. */
static void feed(void)
{
    pfs_music *m = A.cur;
    for (int attempt = 0; attempt < 2; attempt++) {
        if (m->kind == MUS_OGG) {
            int n = stb_vorbis_get_samples_float_interleaved(A.vorb, m->channels, A.chunk,
                                                             CHUNK_FRAMES * m->channels);
            if (n > 0) {
                SDL_AudioStreamPut(A.stream, A.chunk, n * m->channels * (int)sizeof(float));
                return;
            }
        } else {
            size_t left = m->pcm_len - A.pcm_pos;
            size_t want = (size_t)CHUNK_FRAMES * m->frame_bytes;
            size_t n = left < want ? left : want;
            if (n > 0) {
                SDL_AudioStreamPut(A.stream, m->pcm + A.pcm_pos, (int)n);
                A.pcm_pos += n;
                return;
            }
        }
        /* source exhausted */
        if (!A.loop || m->length == 0) break;
        rewind_source();
    }
    SDL_AudioStreamFlush(A.stream);
    A.ended = 1;
}

static void stop_locked(void)
{
    if (A.vorb) stb_vorbis_close(A.vorb);
    if (A.stream) SDL_FreeAudioStream(A.stream);
    A.vorb = NULL;
    A.stream = NULL;
    A.cur = NULL;
    A.level = 0;
}

static int dev_channels(void) { return A.ok ? A.spec.channels : 2; }
static int dev_rate(void)     { return A.ok ? A.spec.freq : 48000; }

/* Music into out (already zeroed), scaled by the music volume. */
static void mix_music(float *f, int len)
{
    if (!A.cur || !A.stream) { A.level = 0; return; }

    while (!A.ended && SDL_AudioStreamAvailable(A.stream) < len) feed();
    int got = SDL_AudioStreamGet(A.stream, f, len);
    if (got < 0) got = 0;

    int n = got / (int)sizeof(float);
    float peak = 0, vol = A.volume;
    for (int i = 0; i < n; i++) {
        float a = fabsf(f[i]);
        if (a > peak) peak = a;
        f[i] *= vol;
    }
    A.level = peak > 1.0f ? 1.0f : peak;
    A.out_frames += (uint64_t)(got / ((int)sizeof(float) * A.spec.channels));

    if (A.ended && SDL_AudioStreamAvailable(A.stream) == 0) stop_locked();
}

/* Add every playing sound instance into out (frames x dch floats). */
static void mix_sounds(float *out, int frames, int dch)
{
    for (int v = 0; v < PFS_SOUND_VOICES; v++) {
        struct voice *vc = &A.voices[v];
        pfs_sound *s = vc->s;
        if (!s) continue;
        float vol = s->volume, pk = 0;
        int k = 0;
        while (k < frames) {
            if (vc->pos >= s->play_frames) {
                if (vc->loop && s->play_frames > 0) vc->pos = 0;
                else { vc->s = NULL; break; }
            }
            uint32_t take = s->play_frames - vc->pos;
            if (take > (uint32_t)(frames - k)) take = (uint32_t)(frames - k);
            const float *src = s->play + (size_t)vc->pos * dch;
            float *dst = out + (size_t)k * dch;
            for (uint32_t i = 0; i < take * (uint32_t)dch; i++) dst[i] += src[i] * vol;
            for (uint32_t i = 0; i < take; i++) if (s->peak[vc->pos + i] > pk) pk = s->peak[vc->pos + i];
            vc->pos += take;
            k += (int)take;
        }
        /* a one-shot that just reached its end is freed on the next pass */
        if (vc->s && !vc->loop && vc->pos >= s->play_frames) vc->s = NULL;
        pk *= vol;
        if (pk > s->peak_acc) s->peak_acc = pk;
    }
}

static void SDLCALL mix(void *userdata, Uint8 *out, int len)
{
    (void)userdata;
    memset(out, 0, (size_t)len);
    float *f = (float *)out;
    int n = len / (int)sizeof(float);
    mix_music(f, len);
    mix_sounds(f, n / A.spec.channels, A.spec.channels);   /* triggers measured in here */
    float m = A.master;
    for (int i = 0; i < n; i++) {
        float v = f[i] * m;          /* master last: it can't affect levels or flags */
        f[i] = v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v;
    }
}

void audio_tick(void)
{
    lock();
    for (pfs_sound *s = A.sounds; s; s = s->next) {
        s->level = s->peak_acc > 1.0f ? 1.0f : s->peak_acc;
        s->flag = s->trigger > 0 && s->peak_acc >= s->trigger;
        s->peak_acc = 0;
    }
    unlock();
}

/* ------------------------------------------------------------- lifecycle */

void audio_init(void)
{
    memset(&A, 0, sizeof A);
    A.volume = 1.0f;
    A.master = 1.0f;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "pfs: audio disabled (%s)\n", SDL_GetError());
        return;
    }
    SDL_AudioSpec want;
    SDL_zero(want);
    want.freq = 48000;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = mix;
    /* allowed_changes = 0: SDL converts to the real hardware format for us */
    A.dev = SDL_OpenAudioDevice(NULL, 0, &want, &A.spec, 0);
    if (!A.dev) {
        fprintf(stderr, "pfs: audio disabled (%s)\n", SDL_GetError());
        return;
    }
    A.ok = 1;
    SDL_PauseAudioDevice(A.dev, 0);
    fprintf(stderr, "pfs: audio %d Hz, %d channels (%s)\n", A.spec.freq, A.spec.channels,
            SDL_GetCurrentAudioDriver());
}

void audio_shutdown(void)
{
    if (A.ok) {
        SDL_PauseAudioDevice(A.dev, 1);
        SDL_CloseAudioDevice(A.dev);   /* audio thread stops here */
        A.ok = 0;
    }
    stop_locked();
    while (A.list) pfs_music_free(A.list);
    while (A.sounds) pfs_sound_free(A.sounds);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

/* ----------------------------------------------------------------- music */

pfs_music *pfs_music_load_memory(const void *data, size_t size, int copy)
{
    if (!data || size < 12) return NULL;
    pfs_music *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    const uint8_t *b = data;

    if (!memcmp(b, "OggS", 4)) {
        m->kind = MUS_OGG;
        if (copy) {
            m->owned = malloc(size);
            if (!m->owned) { free(m); return NULL; }
            memcpy(m->owned, data, size);
            b = m->owned;
        }
        m->data = b;
        m->size = size;
        int err = 0;
        stb_vorbis *v = stb_vorbis_open_memory(b, (int)size, &err, NULL);
        if (!v) {
            fprintf(stderr, "pfs: not a valid Ogg Vorbis stream (error %d)\n", err);
            free(m->owned); free(m);
            return NULL;
        }
        stb_vorbis_info info = stb_vorbis_get_info(v);
        m->channels = info.channels;
        m->rate = (int)info.sample_rate;
        m->length = stb_vorbis_stream_length_in_samples(v);
        m->fmt = AUDIO_F32SYS;
        m->frame_bytes = (int)sizeof(float) * m->channels;
        stb_vorbis_close(v);
    } else if (!memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WAVE", 4)) {
        m->kind = MUS_WAV;
        SDL_AudioSpec spec;
        if (!SDL_LoadWAV_RW(SDL_RWFromConstMem(data, (int)size), 1, &spec, &m->pcm, &m->pcm_len)) {
            fprintf(stderr, "pfs: bad WAV: %s\n", SDL_GetError());
            free(m);
            return NULL;
        }
        m->channels = spec.channels;
        m->rate = spec.freq;
        m->fmt = spec.format;
        m->frame_bytes = (SDL_AUDIO_BITSIZE(spec.format) / 8) * spec.channels;
        m->length = m->frame_bytes ? m->pcm_len / (Uint32)m->frame_bytes : 0;
    } else {
        fprintf(stderr, "pfs: unknown music format (expected OGG or WAV)\n");
        free(m);
        return NULL;
    }

    lock();
    m->next = A.list;
    A.list = m;
    unlock();
    return m;
}

pfs_music *pfs_music_load(const char *path)
{
    size_t size = 0;
    void *buf = plat_read_file(path, &size);
    if (!buf) return NULL;
    pfs_music *m = pfs_music_load_memory(buf, size, 0);
    if (m && m->kind == MUS_OGG) m->owned = buf;   /* keep: decoder reads it */
    else free(buf);                                /* WAV already decoded    */
    return m;
}

void pfs_music_free(pfs_music *m)
{
    if (!m) return;
    lock();
    if (A.cur == m) stop_locked();
    for (pfs_music **p = &A.list; *p; p = &(*p)->next)
        if (*p == m) { *p = m->next; break; }
    unlock();
    if (m->pcm) SDL_FreeWAV(m->pcm);
    free(m->owned);
    free(m);
}

void pfs_music_play(pfs_music *m, int loop)
{
    lock();
    stop_locked();
    if (m) {
        A.stream = SDL_NewAudioStream(m->fmt, (Uint8)m->channels, m->rate,
                                      AUDIO_F32SYS, A.ok ? A.spec.channels : 2,
                                      A.ok ? A.spec.freq : 48000);
        if (m->kind == MUS_OGG) {
            int err = 0;
            A.vorb = stb_vorbis_open_memory(m->data, (int)m->size, &err, NULL);
        }
        if (!A.stream || (m->kind == MUS_OGG && !A.vorb)) {
            fprintf(stderr, "pfs: could not start music\n");
            stop_locked();
        } else {
            A.cur = m;
            A.loop = loop;
            A.ended = 0;
            A.pcm_pos = 0;
            A.out_frames = 0;
        }
    }
    unlock();
}

void pfs_music_stop(void)
{
    lock();
    stop_locked();
    unlock();
}

/* Jump the current track to a sample frame (at its own rate). Whatever is
 * buffered for the old position is dropped, so the next mix block plays
 * from the new one. Looping tracks wrap; others end when sent past the end. */
static void seek_locked(uint64_t frame)
{
    pfs_music *m = A.cur;
    if (!m || !A.stream) return;
    if (frame >= m->length) {
        if (A.loop && m->length) frame %= m->length;
        else frame = m->length;
    }
    SDL_AudioStreamClear(A.stream);
    A.ended = 0;
    if (frame >= m->length) {                       /* past the end: finish */
        A.ended = 1;
        A.pcm_pos = m->pcm_len;
    } else if (m->kind == MUS_OGG) {
        if (!stb_vorbis_seek(A.vorb, (unsigned)frame)) {
            fprintf(stderr, "pfs: music seek to frame %llu failed\n", (unsigned long long)frame);
            stb_vorbis_seek_start(A.vorb);
            frame = 0;
        }
    } else {
        A.pcm_pos = (size_t)frame * (size_t)m->frame_bytes;
    }
    /* position counts device frames: put it where the new audio starts */
    A.out_frames = (uint64_t)((double)frame * dev_rate() / m->rate + 0.5);
}

void pfs_music_seek(double seconds)
{
    lock();
    if (A.cur) {
        if (seconds < 0) seconds = 0;
        double f = seconds * A.cur->rate + 0.5;
        seek_locked(f >= 1.8e19 ? UINT64_MAX : (uint64_t)f);
    }
    unlock();
}

void pfs_music_seek_samples(uint64_t sample)
{
    lock();
    seek_locked(sample);
    unlock();
}

int pfs_music_playing(void) { return A.cur != NULL; }
pfs_music *pfs_music_current(void) { return A.cur; }

void pfs_music_set_volume(float v)
{
    if (v < 0) v = 0;
    lock();
    A.volume = v;
    unlock();
}

float pfs_music_volume(void) { return A.volume; }

void pfs_set_master_volume(float v)
{
    if (v < 0) v = 0;
    if (v > 1) v = 1;
    lock();
    A.master = v;
    unlock();
}

float pfs_master_volume(void) { return A.master; }
float pfs_music_level(void)  { return A.cur ? A.level : 0.0f; }

double pfs_music_position(void)
{
    lock();
    double pos = 0;
    pfs_music *m = A.cur;
    if (m && A.ok && m->rate > 0) {
        pos = (double)A.out_frames / A.spec.freq;
        double len = (double)m->length / m->rate;
        if (len > 0) pos = A.loop ? fmod(pos, len) : (pos > len ? len : pos);
    }
    unlock();
    return pos;
}

uint64_t pfs_music_position_samples(void)
{
    pfs_music *m = A.cur;
    if (!m) return 0;
    return (uint64_t)(pfs_music_position() * m->rate + 0.5);
}

double pfs_music_length(const pfs_music *m)
{
    if (!m) m = A.cur;
    return m && m->rate ? (double)m->length / m->rate : 0;
}

int pfs_music_sample_rate(const pfs_music *m)
{
    if (!m) m = A.cur;
    return m ? m->rate : 0;
}

/* ---------------------------------------------------------- sound effects */

/* Run a whole buffer through an SDL_AudioStream and return everything it
 * produces (malloc'd, *out_bytes set). Input goes in moderate chunks:
 * SDL 2's resampler drops the tail of one very large Put even after a
 * flush, which would shorten the sound. */
static void *convert_all(SDL_AudioStream *st, const void *in, size_t in_bytes, int in_frame_bytes, size_t *out_bytes)
{
    const uint8_t *p = in;
    size_t step = (size_t)CHUNK_FRAMES * in_frame_bytes;
    for (size_t off = 0; off < in_bytes; off += step) {
        size_t n = in_bytes - off < step ? in_bytes - off : step;
        if (SDL_AudioStreamPut(st, p + off, (int)n) != 0) return NULL;
    }
    if (SDL_AudioStreamFlush(st) != 0) return NULL;
    size_t cap = (size_t)SDL_AudioStreamAvailable(st) + 4096, len = 0;
    uint8_t *buf = malloc(cap);
    if (!buf) return NULL;
    for (;;) {
        if (cap - len < 4096) {
            uint8_t *nb = realloc(buf, cap * 2);
            if (!nb) { free(buf); return NULL; }
            buf = nb;
            cap *= 2;
        }
        int got = SDL_AudioStreamGet(st, buf + len, (int)(cap - len));
        if (got < 0) { free(buf); return NULL; }
        if (got == 0) break;
        len += (size_t)got;
    }
    *out_bytes = len;
    return buf;
}

/* Decode a WAV or OGG file image to interleaved float at its own rate. */
static float *decode_float(const void *data, size_t size, int *channels, int *rate, uint64_t *frames)
{
    const uint8_t *b = data;
    if (size >= 4 && !memcmp(b, "OggS", 4)) {
        int err = 0;
        stb_vorbis *v = stb_vorbis_open_memory(b, (int)size, &err, NULL);
        if (!v) { fprintf(stderr, "pfs: sound: not a valid Ogg Vorbis stream (error %d)\n", err); return NULL; }
        stb_vorbis_info info = stb_vorbis_get_info(v);
        int ch = info.channels;
        size_t cap = 0, n = 0;
        float *buf = NULL;
        for (;;) {
            if (cap - n < (size_t)CHUNK_FRAMES * ch) {
                cap = cap ? cap * 2 : (size_t)CHUNK_FRAMES * ch * 4;
                float *nb = realloc(buf, cap * sizeof *buf);
                if (!nb) { free(buf); stb_vorbis_close(v); return NULL; }
                buf = nb;
            }
            int got = stb_vorbis_get_samples_float_interleaved(v, ch, buf + n, CHUNK_FRAMES * ch);
            if (got <= 0) break;
            n += (size_t)got * ch;
        }
        stb_vorbis_close(v);
        *channels = ch;
        *rate = (int)info.sample_rate;
        *frames = n / ch;
        return buf;
    }
    if (size >= 12 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WAVE", 4)) {
        SDL_AudioSpec spec;
        Uint8 *pcm = NULL;
        Uint32 len = 0;
        if (!SDL_LoadWAV_RW(SDL_RWFromConstMem(data, (int)size), 1, &spec, &pcm, &len)) {
            fprintf(stderr, "pfs: sound: bad WAV: %s\n", SDL_GetError());
            return NULL;
        }
        /* same rate and channels: only the sample format changes */
        SDL_AudioStream *st = SDL_NewAudioStream(spec.format, spec.channels, spec.freq,
                                                 AUDIO_F32SYS, spec.channels, spec.freq);
        size_t bytes = 0;
        float *buf = st ? convert_all(st, pcm, len, (SDL_AUDIO_BITSIZE(spec.format) / 8) * spec.channels, &bytes) : NULL;
        if (st) SDL_FreeAudioStream(st);
        SDL_FreeWAV(pcm);
        if (!buf) return NULL;
        int avail = (int)bytes;
        *channels = spec.channels;
        *rate = spec.freq;
        *frames = (uint64_t)avail / (sizeof(float) * spec.channels);
        return buf;
    }
    fprintf(stderr, "pfs: unknown sound format (expected WAV or OGG)\n");
    return NULL;
}

pfs_sound *pfs_sound_load_memory(const void *data, size_t size)
{
    if (!data || !size) return NULL;
    int ch = 0, rate = 0;
    uint64_t frames = 0;
    float *src = decode_float(data, size, &ch, &rate, &frames);
    if (!src) return NULL;

    pfs_sound *s = calloc(1, sizeof *s);
    int dch = dev_channels();
    SDL_AudioStream *st = s ? SDL_NewAudioStream(AUDIO_F32SYS, (Uint8)ch, rate, AUDIO_F32SYS, (Uint8)dch, dev_rate()) : NULL;
    int ok = 0;
    size_t bytes = 0;
    if (st && (s->play = convert_all(st, src, (size_t)frames * ch * sizeof(float), ch * (int)sizeof(float), &bytes))) {
        s->play_frames = (uint32_t)(bytes / (sizeof(float) * dch));
        s->peak = calloc((size_t)s->play_frames + 1, sizeof(float));
        ok = s->peak != NULL;
    }
    if (st) SDL_FreeAudioStream(st);
    if (!ok) {
        fprintf(stderr, "pfs: could not convert sound\n");
        free(src);
        if (s) { free(s->play); free(s->peak); free(s); }
        return NULL;
    }

    /* Peak map: every original sample frame counts towards the play frame
     * it lands on, so the trigger sees the file's exact values. */
    if (s->play_frames > 0) {
        for (uint64_t i = 0; i < frames; i++) {
            uint64_t j = i * s->play_frames / frames;
            float m = 0;
            for (int c = 0; c < ch; c++) {
                float a = fabsf(src[i * ch + c]);
                if (a > m) m = a;
            }
            if (m > s->peak[j]) s->peak[j] = m;
        }
    }
    free(src);
    s->src_frames = frames;
    s->rate = rate;
    s->channels = ch;
    s->volume = 1.0f;

    lock();
    s->next = A.sounds;
    A.sounds = s;
    unlock();
    return s;
}

pfs_sound *pfs_sound_load(const char *path)
{
    size_t size = 0;
    void *buf = plat_read_file(path, &size);
    if (!buf) return NULL;
    pfs_sound *s = pfs_sound_load_memory(buf, size);
    free(buf);
    return s;
}

static void stop_sound_locked(const pfs_sound *s)
{
    for (int v = 0; v < PFS_SOUND_VOICES; v++)
        if (A.voices[v].s && (!s || A.voices[v].s == s)) A.voices[v].s = NULL;
}

void pfs_sound_free(pfs_sound *s)
{
    if (!s) return;
    lock();
    stop_sound_locked(s);
    for (pfs_sound **p = &A.sounds; *p; p = &(*p)->next)
        if (*p == s) { *p = s->next; break; }
    unlock();
    free(s->play);
    free(s->peak);
    free(s);
}

int pfs_sound_play(pfs_sound *s, int loop)
{
    if (!s) return -1;
    if (!A.ok) return 0;          /* no audio device: silently nothing */
    lock();
    /* a free voice, else the oldest one-shot, else the oldest of all */
    int pick = -1;
    for (int v = 0; v < PFS_SOUND_VOICES && pick < 0; v++)
        if (!A.voices[v].s) pick = v;
    for (int pass = 0; pass < 2 && pick < 0; pass++) {
        unsigned best = 0;
        for (int v = 0; v < PFS_SOUND_VOICES; v++) {
            if (pass == 0 && A.voices[v].loop) continue;
            unsigned age = A.voice_order - A.voices[v].order;
            if (pick < 0 || age > best) { pick = v; best = age; }
        }
    }
    A.voices[pick].s = s;
    A.voices[pick].pos = 0;
    A.voices[pick].loop = loop;
    A.voices[pick].order = A.voice_order++;
    unlock();
    return 0;
}

void pfs_sound_stop(pfs_sound *s)
{
    if (!s) return;
    lock();
    stop_sound_locked(s);
    unlock();
}

void pfs_sound_stop_all(void)
{
    lock();
    stop_sound_locked(NULL);
    unlock();
}

int pfs_sound_playing(const pfs_sound *s)
{
    int n = 0;
    lock();
    for (int v = 0; v < PFS_SOUND_VOICES; v++)
        if (A.voices[v].s && A.voices[v].s == s) n++;
    unlock();
    return n;
}

void pfs_sound_set_volume(pfs_sound *s, float v)
{
    if (!s) return;
    lock();
    s->volume = v < 0 ? 0 : v > 1 ? 1 : v;
    unlock();
}

void pfs_sound_set_trigger(pfs_sound *s, float level)
{
    if (!s) return;
    lock();
    s->trigger = level;
    unlock();
}

float  pfs_sound_volume(const pfs_sound *s)    { return s ? s->volume : 0; }
float  pfs_sound_trigger(const pfs_sound *s)   { return s ? s->trigger : 0; }
int    pfs_sound_triggered(const pfs_sound *s) { return s ? s->flag : 0; }
float  pfs_sound_level(const pfs_sound *s)     { return s ? s->level : 0; }
double pfs_sound_length(const pfs_sound *s)    { return s && s->rate ? (double)s->src_frames / s->rate : 0; }
int    pfs_sound_sample_rate(const pfs_sound *s) { return s ? s->rate : 0; }
int    pfs_sound_channels(const pfs_sound *s)  { return s ? s->channels : 0; }
