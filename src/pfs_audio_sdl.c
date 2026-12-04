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
 * Public calls take the device lock while they touch player state.
 * Sound-effect banks will be mixed in the same callback later.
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
    float level;
    uint64_t out_frames;       /* device frames delivered for this track */
    float chunk[CHUNK_FRAMES * 8];
} A;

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

static void SDLCALL mix(void *userdata, Uint8 *out, int len)
{
    (void)userdata;
    memset(out, 0, (size_t)len);
    if (!A.cur || !A.stream) { A.level = 0; return; }

    while (!A.ended && SDL_AudioStreamAvailable(A.stream) < len) feed();
    int got = SDL_AudioStreamGet(A.stream, out, len);
    if (got < 0) got = 0;

    float *f = (float *)out;
    int n = got / (int)sizeof(float);
    float peak = 0, vol = A.volume;
    for (int i = 0; i < n; i++) {
        float s = f[i];
        float a = fabsf(s);
        if (a > peak) peak = a;
        s *= vol;
        f[i] = s > 1.0f ? 1.0f : s < -1.0f ? -1.0f : s;
    }
    A.level = peak > 1.0f ? 1.0f : peak;
    A.out_frames += (uint64_t)(got / ((int)sizeof(float) * A.spec.channels));

    if (A.ended && SDL_AudioStreamAvailable(A.stream) == 0) stop_locked();
}

/* ------------------------------------------------------------- lifecycle */

void audio_init(void)
{
    memset(&A, 0, sizeof A);
    A.volume = 1.0f;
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
