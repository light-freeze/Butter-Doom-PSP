//
// DoomPSP: the Ultrasound music player (psp_gussynth.h).
//
// What the card did: each note is one looped sample with a six-stage volume
// envelope in logarithmic steps. The mixing loops are what costs: about a
// 1/400th of the CPU per voice at 22050 Hz on a PSP-1001.
//
// Gus_Render runs on the Media Engine when it can (psp_me.h): what it
// changes is in `pl', in cache lines of its own, and it uses no floating
// point (pitches are worked out in 1/1024 semitones with tables).
//

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __PSP__
#include <pspiofilemgr.h>
#include <pspthreadman.h>
#endif

#include "psp_gussynth.h"

#ifdef __PSP__
#include "psp_me.h"
#else
#define PSPME_ALIGN __attribute__((aligned(64)))
typedef struct { void *start; unsigned int size; } pspme_range_t;
#define PSPMe_Run(func, arg, ranges, n) (func)(arg)
#endif

#define VOICES      32
#define FRAC        12
#define BLOCK       64          // envelopes and volumes move per block
#define MAX_LAYERS  16
#define INSTRUMENTS 256         // 0-127 melodic, 128 + key percussion
#define PERCUSSION  15          // MUS channel
#define MAX_SAMPLES (1 << 19)   // per layer: positions have 32 - FRAC bits

// Voice gains: 4096 is full. A voice at full gain alone gives a quarter of
// full scale, times LOUDNESS / 256: matched by measurement and ear to SC-55
// MP3 packs and to the AdLib music. The limiter catches the peaks.
#define GAIN_BITS   12
#define LOUDNESS    640
#define LIMIT       30000

// A file being read; the memory stick fails for a while after a resume.
#define READ_TRIES  20

// What loading must leave of the heap for the rest of the game.
#define HEAP_RESERVE (256 * 1024)

#define MODE_16BIT      1
#define MODE_UNSIGNED   2
#define MODE_LOOP       4
#define MODE_BIDIR      8
#define MODE_REVERSE    16
#define MODE_SUSTAIN    32
#define MODE_ENVELOPE   64

typedef struct
{
    void *data;                 // signed; one sample more than length
    int wide;                   // 16 bits
    unsigned int length;        // in samples << FRAC
    unsigned int loop_len;      // likewise; loops end at length; 0: no loop
    int rate, mode, balance;
    int scale_key, scale_factor;
    unsigned int low, high, root;   // 1/1000 Hz
    int pitch;                  // log2 of the step at key 0, see SetPitch
    int env_step[6];            // 12-bit volume << 9 per 1/44100 s
    int env_to[6];
} sample_t;

typedef struct
{
    char state;                 // 0 not loaded, 1 loaded, -1 can't be
    char wanted;
    int num;
    sample_t s[MAX_LAYERS];
} patch_t;

typedef struct
{
    char on, drum;
    char cut;                   // making way for the same key
    char released;              // 1; or 2: when the pedal goes up
    int chan, key, vel;
    const sample_t *s;
    unsigned int pos, inc;
    int env, stage;             // env: 12-bit logarithmic volume << 9
    int vol_left, vol_right;    // velocity, channel volume and pan, 0-4096
    int left, right;            // current gains << 16
} voice_t;

typedef struct
{
    int program, volume, expression, pan, sustain, vel;
    int bend;                   // 1/64 semitones
} channel_t;

gus_stats_t gus_stats;

static char patch_dir[192];
static char map_name[INSTRUMENTS][16];
static unsigned char map_to[INSTRUMENTS];
static patch_t patches[INSTRUMENTS];

static const unsigned char *score, *score_end;
static int out_rate, looping;
static int rate_pitch;                  // log2 of out_rate, see SetPitch
static int volume_to;                   // 0-127 << 16

#define OUT_MAX     512

// What the player changes while it renders.
typedef struct
{
    voice_t voices[VOICES];
    channel_t channels[16];
    const unsigned char *score_at;
    int playing, wait_samples, tick_frac;
    int volume_now;                     // 0-127 << 16
    int limiter;                        // 0-4096
    int peak_voices, voice_samples;
    int mix[BLOCK * 2];
    int samples, result;                // of Render
    short out[OUT_MAX * 2];
} PSPME_ALIGN player_t;

static player_t pl;

// Pitch tables (SetPitch), and the key frequencies in 1/1000 Hz.
#define PITCH_OCTAVE    12288           // 1/1024 semitones
static unsigned int exp_hi[96], exp_lo[128];    // 2^(x / PITCH_OCTAVE) << 30
static unsigned int key_mhz[128];

static void InitTables(void)
{
    int i;

    if (exp_lo[0] != 0)
    {
        return;
    }
    for (i = 0; i < 96; ++i)
    {
        exp_hi[i] = (unsigned int) (ldexp(pow(2.0, i * 128.0 / PITCH_OCTAVE),
                                          30) + 0.5);
    }
    for (i = 0; i < 128; ++i)
    {
        exp_lo[i] = (unsigned int) (ldexp(pow(2.0, (double) i / PITCH_OCTAVE),
                                          30) + 0.5);
        key_mhz[i] = (unsigned int) (440000.0 * pow(2.0, (i - 69) / 12.0)
                                     + 0.5);
    }
}

// round(PITCH_OCTAVE * log2(x))
static int PitchLog(double x)
{
    return (int) floor(PITCH_OCTAVE * log2(x) + 0.5);
}

// --- Files -------------------------------------------------------------

#ifdef __PSP__
typedef SceUID file_t;
#define NO_FILE 0

// Returns NO_FILE if there is none, below 0 for an error.
static file_t Open(const char *path)
{
    SceUID f = sceIoOpen(path, PSP_O_RDONLY, 0777);

    return f == (int) 0x80010002 ? NO_FILE : f;     // ENOENT
}

#define Close(f) sceIoClose(f)
#define Failed(f) ((f) < 0)
#define Skip(f, n) sceIoLseek32(f, n, PSP_SEEK_CUR)
#define ReadSome(f, buf, size) sceIoRead(f, buf, size)
#else
typedef FILE *file_t;
#define NO_FILE NULL
#define Open(path) fopen(path, "rb")
#define Close(f) fclose(f)
#define Failed(f) 0
#define Skip(f, n) fseek(f, n, SEEK_CUR)
#define ReadSome(f, buf, size) (int) fread(buf, 1, size, f)
#endif

// 1 or -1 (error). Too little counts as an error: the PSP going to sleep
// cuts reads short.
static int Read(file_t f, void *buf, int size)
{
    return ReadSome(f, buf, size) == size ? 1 : -1;
}

// --- Patches -----------------------------------------------------------

void Gus_SetPatches(const char *dir, const char *map, int map_len)
{
    const char *end = map + map_len;
    int i;

    InitTables();
    Gus_Unload();
    snprintf(patch_dir, sizeof(patch_dir), "%s", dir);
    for (i = 0; i < INSTRUMENTS; ++i)
    {
        map_to[i] = i;
        map_name[i][0] = '\0';
    }

    while (map < end)
    {
        char line[96], *p = line;
        int v[5], n = 0, k;

        while (map < end && *map != '\n')
        {
            if (n < (int) sizeof(line) - 1)
            {
                line[n++] = *map;
            }
            ++map;
        }
        ++map;
        line[n] = '\0';
        if (!isdigit((unsigned char) line[0]))
        {
            continue;
        }
        for (k = 0; k < 5; ++k)
        {
            v[k] = strtol(p, &p, 10);
            while (*p == ' ' || *p == '\t')
            {
                ++p;
            }
            if (*p == ',')
            {
                ++p;
            }
        }
        while (*p == ' ' || *p == '\t')
        {
            ++p;
        }
        if (v[0] < 0 || v[0] >= INSTRUMENTS || v[4] < 0 || v[4] >= INSTRUMENTS)
        {
            continue;
        }
        map_to[v[0]] = v[4];        // as on a card with 1 MB
        for (n = 0; n < 15 && isgraph((unsigned char) p[n]); ++n)
        {
            map_name[v[0]][n] = tolower((unsigned char) p[n]);
        }
        map_name[v[0]][n] = '\0';
    }
}

static unsigned int Get32(const unsigned char *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (unsigned int) p[3] << 24;
}

static int Get16(const unsigned char *p)
{
    return p[0] | p[1] << 8;
}

static int At(const sample_t *s, unsigned int i)
{
    return s->wide ? ((short *) s->data)[i] : ((signed char *) s->data)[i];
}

static void Put(sample_t *s, unsigned int i, int v)
{
    if (s->wide)
    {
        ((short *) s->data)[i] = v;
    }
    else
    {
        ((signed char *) s->data)[i] = v;
    }
}

// h: the 96-byte sample header; f is at its data, and after it afterwards.
// Returns as Read, or -2 for lack of memory.
static int LoadSample(sample_t *s, const unsigned char *h, file_t f)
{
    unsigned int size = Get32(h + 8), ls = Get32(h + 12), le = Get32(h + 16);
    unsigned int n, i, total, width;
    int mode = h[55], loop, result;

    memset(s, 0, sizeof(*s));
    s->rate = Get16(h + 20);
    s->low = Get32(h + 22);
    s->high = Get32(h + 26);
    s->root = Get32(h + 30);
    s->balance = h[36] > 15 ? 7 : h[36];
    s->mode = mode;
    s->scale_key = Get16(h + 56);
    s->scale_factor = Get16(h + 58);
    s->wide = mode & MODE_16BIT;
    for (i = 0; i < 6; ++i)
    {
        int r = h[37 + i];

        s->env_step[i] = (r & 63) << (3 * (3 - (r >> 6)));
        s->env_to[i] = h[43 + i] << 13;
    }

    width = s->wide ? 2 : 1;
    size /= width;
    ls /= width;
    le /= width;
    if (le > size)
    {
        le = size;
    }
    loop = (mode & MODE_LOOP) && le > ls + 1;
    n = loop ? le : size;
    total = loop && (mode & MODE_BIDIR) ? n + (le - ls) : n;
    if (n == 0 || size > MAX_SAMPLES || total > MAX_SAMPLES
     || s->rate == 0 || s->root == 0)
    {
        Skip(f, Get32(h + 8));
        return 0;
    }

    s->data = malloc((total + 1) * width);
    if (s->data == NULL)
    {
        return -2;
    }
    result = Read(f, s->data, n * width);
    if (result != 1)
    {
        free(s->data);
        s->data = NULL;
        return result;
    }
    Skip(f, Get32(h + 8) - n * width);

    if (mode & MODE_UNSIGNED)
    {
        for (i = 0; i < n; ++i)
        {
            Put(s, i, At(s, i) ^ (s->wide ? 0x8000 : 0x80));
        }
    }
    if (mode & MODE_REVERSE)
    {
        for (i = 0; i < n / 2; ++i)
        {
            int v = At(s, i);

            Put(s, i, At(s, n - 1 - i));
            Put(s, n - 1 - i, v);
        }
    }
    for (i = n; i < total; ++i)         // to and fro: the way back
    {
        Put(s, i, At(s, n - 1 - (i - n)));
    }
    Put(s, total, loop ? At(s, ls) : 0);    // for the interpolation

    // The step at key 0 is rate / root * 440 Hz * 2^(-69 / 12) << FRAC.
    s->pitch = PitchLog(s->rate * 440000.0 / s->root * (1 << FRAC))
             - 69 * 1024;
    s->length = total << FRAC;
    s->loop_len = loop ? (total - ls) << FRAC : 0;
    gus_stats.bytes += (total + 1) * width;
    return 1;
}

static void FreePatch(patch_t *p)
{
    int i;

    for (i = 0; i < p->num; ++i)
    {
        free(p->s[i].data);
        gus_stats.bytes -= ((p->s[i].length >> FRAC) + 1)
                         * (p->s[i].wide ? 2 : 1);
    }
    memset(p, 0, sizeof(*p));
}

// 1, 0 (no such file, or not a patch), -1 (error), -2 (no memory).
static int TryLoadPatch(patch_t *p, const char *path)
{
    unsigned char head[239], h[96];
    file_t f = Open(path);
    int i, result;

    if (f == NO_FILE)
    {
        return 0;
    }
    if (Failed(f))
    {
        return -1;
    }

    result = Read(f, head, sizeof(head));
    if (result == 1 && memcmp(head, "GF1PATCH1", 9) == 0)
    {
        for (i = 0; i < head[198] && p->num < MAX_LAYERS; ++i)
        {
            result = Read(f, h, sizeof(h));
            if (result == 1)
            {
                result = LoadSample(&p->s[p->num], h, f);
            }
            if (result < 0)
            {
                break;
            }
            p->num += result;
        }
    }
    Close(f);

    return result < 0 ? result : p->num > 0;
}

static void LoadPatch(int id, const volatile int *cancel)
{
    patch_t *p = &patches[id];
    char path[sizeof(patch_dir) + 24];
    int result = 0, tries;

    if (p->state == 1 || map_name[id][0] == '\0')
    {
        return;
    }

    snprintf(path, sizeof(path), "%s/%s.pat", patch_dir, map_name[id]);
    for (tries = 0; tries < READ_TRIES && !*cancel; ++tries)
    {
        result = TryLoadPatch(p, path);
        if (result == 1)
        {
            p->state = 1;
            return;
        }
        FreePatch(p);
        p->wanted = 1;
        if (result != -1)
        {
            break;
        }
#ifdef __PSP__
        sceKernelDelayThread(250 * 1000);
#endif
    }

    p->state = -1;
    if (!*cancel && strcmp(map_name[id], "blank") != 0)
    {
        ++gus_stats.missing;
        gus_stats.no_memory += result == -2;
    }
}

void Gus_Unload(void)
{
    int i;

    pl.playing = 0;
    memset(pl.voices, 0, sizeof(pl.voices));
    for (i = 0; i < INSTRUMENTS; ++i)
    {
        FreePatch(&patches[i]);
    }
}

// --- The song ----------------------------------------------------------

enum { EV_OFF, EV_ON, EV_BEND, EV_SYSTEM, EV_CONTROL, EV_END = 6 };

// Reads an event: its type, its channel, up to two values (-1: none), and
// whether a delay follows.
static int Event(const unsigned char **pp, int *chan, int *a, int *b,
                 int *last)
{
    const unsigned char *p = *pp;
    int e, type;

    *a = *b = -1;
    *chan = 0;
    *last = 1;
    if (score_end - p < 3)
    {
        // Only an end marker fits.
        return EV_END;
    }
    e = *p++;
    type = (e >> 4) & 7;
    *chan = e & 15;
    *last = e & 0x80;
    switch (type)
    {
        case EV_OFF:
        case EV_BEND:
        case EV_SYSTEM:
            *a = *p++;
            break;
        case EV_ON:
            *a = *p++;
            if (*a & 0x80)
            {
                *a &= 0x7f;
                *b = *p++ & 0x7f;
            }
            break;
        case EV_CONTROL:
            *a = *p++;
            *b = *p++ & 0x7f;
            break;
    }
    *pp = p;
    return type;
}

static int Delay(const unsigned char **pp)
{
    unsigned int t = 0;
    int c;

    do
    {
        if (*pp >= score_end)
        {
            break;
        }
        c = *(*pp)++;
        t = t * 128 + (c & 0x7f);
    } while (c & 0x80);

    return t > 100000 ? 100000 : t;
}

int Gus_LoadSong(const unsigned char *mus, int len, const volatile int *cancel)
{
    const unsigned char *p;
    unsigned char program[16];
    int chan, a, b, last, type, i, loaded = 0;
    void *reserve;

    pl.playing = 0;
    memset(pl.voices, 0, sizeof(pl.voices));
    gus_stats.patches = gus_stats.missing = gus_stats.no_memory = 0;

    if (len < 16 || memcmp(mus, "MUS\x1a", 4) != 0 || Get16(mus + 6) >= len)
    {
        return 0;
    }
    score = mus + Get16(mus + 6);
    score_end = mus + len;

    for (i = 0; i < INSTRUMENTS; ++i)
    {
        patches[i].wanted = 0;
    }
    memset(program, 0, sizeof(program));
    for (p = score; (type = Event(&p, &chan, &a, &b, &last)) != EV_END;)
    {
        if (type == EV_CONTROL && a == 0)
        {
            program[chan] = b;
        }
        if (type == EV_ON)
        {
            patches[map_to[chan == PERCUSSION ? 128 + a : program[chan]]]
                .wanted = 1;
        }
        if (last)
        {
            Delay(&p);
        }
    }

    // Make room first; a patch missing for lack of memory gets a new try.
    for (i = 0; i < INSTRUMENTS; ++i)
    {
        if (!patches[i].wanted || patches[i].state == -1)
        {
            char wanted = patches[i].wanted;

            FreePatch(&patches[i]);
            patches[i].wanted = wanted;
        }
    }
    reserve = malloc(HEAP_RESERVE);
    if (reserve == NULL)
    {
        gus_stats.no_memory = 1;
        return 0;
    }
    for (i = 0; i < INSTRUMENTS && !*cancel; ++i)
    {
        if (patches[i].wanted)
        {
            LoadPatch(i, cancel);
            loaded += patches[i].state == 1;
        }
    }
    free(reserve);
    gus_stats.patches = loaded;

    return loaded > 0 && !*cancel;
}

// --- Voices ------------------------------------------------------------

// The step through the sample per output sample, << FRAC: 2^(p / 12288)
// with p = the sample's pitch + the key in 1/1024 semitones - the rate's.
static void SetPitch(voice_t *v)
{
    const sample_t *s = v->s;
    int p = s->pitch - rate_pitch + s->scale_key * 1024
          + (v->key - s->scale_key) * s->scale_factor;
    unsigned int octave, rest;

    if (!v->drum)
    {
        p += pl.channels[v->chan].bend * 16;
    }
    if (p < 0)
    {
        v->inc = 1;
        return;
    }
    octave = p / PITCH_OCTAVE;
    if (octave >= 8 + FRAC)
    {
        v->inc = 256 << FRAC;
        return;
    }
    rest = p % PITCH_OCTAVE;
    v->inc = (unsigned int) ((unsigned long long) exp_hi[rest >> 7]
                             * exp_lo[rest & 127] >> 30) >> (30 - octave);
}

// After a note starts or its channel changes.
static void SetVolume(voice_t *v)
{
    const channel_t *c = &pl.channels[v->chan];
    int gain = v->vel * v->vel;                     // 0-16129
    int pan = c->pan + (v->s->balance - 7) * 8;

    gain = gain * c->volume / 127 * c->volume / 127;
    gain = gain * c->expression / 127 * c->expression / 127;
    gain = (gain << GAIN_BITS) / 16129;
    pan = pan < 0 ? 0 : pan > 127 ? 127 : pan;
    v->vol_left = pan <= 64 ? gain : gain * (128 - pan) / 64;
    v->vol_right = pan >= 64 ? gain : gain * pan / 64;
}

static void NoteOn(int chan, int key, int vel)
{
    int drum = chan == PERCUSSION, i;
    const patch_t *p = &patches[map_to[drum ? 128 + key
                                            : pl.channels[chan].program]];
    const sample_t *s;
    voice_t *v = NULL;
    unsigned int hz = key_mhz[key & 127], best = 0xFFFFFFFFu;

    if (p->state != 1 || vel == 0)
    {
        return;
    }

    s = &p->s[0];
    for (i = 0; i < p->num && !drum; ++i)
    {
        unsigned int d = p->s[i].root > hz ? p->s[i].root - hz
                                           : hz - p->s[i].root;

        if (hz >= p->s[i].low && hz <= p->s[i].high)
        {
            s = &p->s[i];
            break;
        }
        if (d < best)
        {
            best = d;
            s = &p->s[i];
        }
    }

    for (i = 0; i < VOICES; ++i)
    {
        if (!pl.voices[i].on)
        {
            v = &pl.voices[i];
        }
        else if (pl.voices[i].chan == chan && pl.voices[i].key == key)
        {
            // The same key again: the old note fades in a few milliseconds.
            pl.voices[i].cut = 1;
        }
    }
    if (v == NULL)
    {
        // The quietest released note, else the quietest.
        int level, least = 0x7fffffff;

        for (i = 0; i < VOICES; ++i)
        {
            level = (pl.voices[i].left >> 16) + (pl.voices[i].right >> 16)
                  + (pl.voices[i].released || pl.voices[i].cut ? 0 : 1 << 20);
            if (level < least)
            {
                least = level;
                v = &pl.voices[i];
            }
        }
    }

    memset(v, 0, sizeof(*v));
    v->on = 1;
    v->drum = drum;
    v->chan = chan;
    v->key = key;
    v->vel = vel;
    v->s = s;
    v->env = (s->mode & MODE_ENVELOPE) ? 0 : 0xff << 13;
    SetPitch(v);
    SetVolume(v);
}

static void Release(voice_t *v)
{
    if (v->drum)
    {
        return;                 // percussion plays to its end
    }
    v->released = 1;
    if (v->stage < 3)
    {
        v->stage = 3;
    }
}

// Advance the envelope by time (in 1/44100 s). Returns 0 at its end.
static int Envelope(voice_t *v, int time)
{
    const sample_t *s = v->s;

    if (v->cut)
    {
        v->env -= time << 11;
        return v->env > 0;
    }
    if (!(s->mode & MODE_ENVELOPE))
    {
        if (v->released == 1)
        {
            v->env -= time << 9;
        }
        return v->env > 0;
    }

    while (time > 0)
    {
        int step, dist, need;

        if (v->stage > 5)
        {
            // The end; but a patch that ends its envelope loud (the Pro
            // Patches drums) wants the sample played out.
            return v->env > 64 << 13;
        }
        if (v->stage > 2 && (s->mode & MODE_SUSTAIN)
         && v->released != 1 && !v->drum)
        {
            return 1;
        }
        step = s->env_step[v->stage];
        if (step == 0)
        {
            return 1;
        }
        dist = s->env_to[v->stage] - v->env;
        if ((dist < 0 ? -dist : dist) > step * time)
        {
            v->env += dist > 0 ? step * time : -step * time;
            return 1;
        }
        need = ((dist < 0 ? -dist : dist) + step - 1) / step;
        v->env = s->env_to[v->stage];
        time -= need;
        ++v->stage;
    }
    return 1;
}

// The mixing loops. x: the interpolated 16-bit sample; l, r: gains.
#define FETCH(type, shift)                                                  \
    const type *q = d + (pos >> FRAC);                                      \
    int x = q[0];                                                           \
    x = (x << (shift)) + ((((q[1] - x) << (shift))                          \
                           * (int) (pos & ((1 << FRAC) - 1))) >> FRAC);     \
    pos += inc;

#define LOOPS(type, shift)                                                  \
    do {                                                                    \
        const type *d = (const type *) s->data;                             \
                                                                            \
        if ((dl | dr) != 0)                                                 \
        {                                                                   \
            do                                                              \
            {                                                               \
                FETCH(type, shift)                                          \
                m[0] += x * (l >> 16);                                      \
                m[1] += x * (r >> 16);                                      \
                l += dl;                                                    \
                r += dr;                                                    \
                m += 2;                                                     \
            } while (m != stop);                                            \
        }                                                                   \
        else if ((l ^ r) >> 16)                                                    \
        {                                                                   \
            int gl = l >> 16, gr = r >> 16;                                 \
                                                                            \
            do                                                              \
            {                                                               \
                FETCH(type, shift)                                          \
                m[0] += x * gl;                                             \
                m[1] += x * gr;                                             \
                m += 2;                                                     \
            } while (m != stop);                                            \
        }                                                                   \
        else                                                                \
        {                                                                   \
            int g = l >> 16;                                                \
                                                                            \
            do                                                              \
            {                                                               \
                FETCH(type, shift)                                          \
                x *= g;                                                     \
                m[0] += x;                                                  \
                m[1] += x;                                                  \
                m += 2;                                                     \
            } while (m != stop);                                            \
        }                                                                   \
    } while (0)

static void MixVoice(voice_t *v, int n, int time)
{
    const sample_t *s = v->s;
    unsigned int pos = v->pos, inc = v->inc, length = s->length;
    int *m = pl.mix, *end = pl.mix + n * 2;
    int alive, e, amp, l, r, dl, dr, to_left, to_right;

    alive = Envelope(v, time);
    e = v->env > 0 ? v->env >> 9 : 0;
    // The card's volume: 4 bits of exponent, 8 of mantissa; here 0-8176.
    amp = ((256 + (e & 255)) << (e >> 8)) >> 11;
    // Faded past hearing (-56 dB): most of a release, and the end of a drum.
    if (!alive || (amp < 13 && (v->cut || (v->stage > 0
                                        && (v->released == 1 || v->drum)))))
    {
        alive = 0;
        amp = 0;
    }

    // Up to 4096 << 16; moves there over the block.
    to_left = (amp * v->vol_left >> 13) << 16;
    to_right = (amp * v->vol_right >> 13) << 16;
    l = v->left;
    r = v->right;
    if (n == BLOCK)
    {
        dl = (to_left - l) / BLOCK;
        dr = (to_right - r) / BLOCK;
    }
    else
    {
        dl = (to_left - l) / n;
        dr = (to_right - r) / n;
    }
    v->left = l + dl * n;
    v->right = r + dr * n;

    if (((l | r) >> 16) == 0 && (dl | dr) == 0)
    {
        // Silent: only keep the place.
        pos += inc * n;
        while (pos >= length)
        {
            if (s->loop_len == 0 || v->stage > 5)
            {
                alive = 0;
                break;
            }
            pos -= s->loop_len;
        }
        m = end;
    }

    while (m != end)
    {
        int *stop = end;

        while (pos >= length)
        {
            if (s->loop_len == 0 || v->stage > 5)
            {
                v->on = 0;
                return;
            }
            pos -= s->loop_len;
        }
        if (pos + inc * (unsigned int) ((end - m) / 2 - 1) >= length)
        {
            // As many as fit before the end of the sample or its loop.
            stop = m + (length - pos + inc - 1) / inc * 2;
        }
        if (s->wide)
        {
            LOOPS(short, 0);
        }
        else
        {
            LOOPS(signed char, 8);
        }
    }

    v->pos = pos;
    if (!alive)
    {
        v->on = 0;
    }
}

// --- Playing -----------------------------------------------------------

static void Rewind(void)
{
    int i;

    pl.score_at = score;
    for (i = 0; i < 16; ++i)
    {
        channel_t *c = &pl.channels[i];

        memset(c, 0, sizeof(*c));
        c->volume = 100;
        c->expression = 127;
        c->pan = 64;
        c->vel = 127;
    }
}

void Gus_Start(int rate, int loop)
{
    memset(pl.voices, 0, sizeof(pl.voices));
    InitTables();
    out_rate = rate;
    rate_pitch = PitchLog(rate);
    looping = loop;
    pl.wait_samples = pl.tick_frac = 0;
    pl.limiter = 4096;
    pl.volume_now = volume_to;
    pl.peak_voices = 0;
    pl.voice_samples = 0;
    gus_stats.peak_voices = 0;
    gus_stats.voice_samples = 0;
    pl.playing = 1;
    Rewind();
}

void Gus_Stop(void)
{
    pl.playing = 0;
}

void Gus_SetVolume(int volume)
{
    volume_to = volume << 16;
}

// The events of one moment, then the time until the next.
static void Tick(void)
{
    int chan, a, b, last, type, i, t;

    do
    {
        channel_t *c;

        type = Event(&pl.score_at, &chan, &a, &b, &last);
        c = &pl.channels[chan];

        if (type == EV_END)
        {
            for (i = 0; i < VOICES; ++i)
            {
                if (pl.voices[i].on)
                {
                    Release(&pl.voices[i]);
                }
            }
            pl.playing = looping;
            Rewind();
            // Not at once: an empty song must not hang the player.
            pl.wait_samples += out_rate / 100;
            return;
        }
        if (type == EV_ON)
        {
            if (b >= 0)
            {
                c->vel = b;
            }
            NoteOn(chan, a, c->vel);
            continue;
        }
        if (type == EV_BEND)
        {
            c->bend = a - 128;
        }
        else if (type == EV_CONTROL)
        {
            switch (a)
            {
                case 0: c->program = b; break;
                case 3: c->volume = b; break;
                case 4: c->pan = b; break;
                case 5: c->expression = b; break;
                case 8: c->sustain = b >= 64; break;
            }
        }

        for (i = 0; i < VOICES; ++i)
        {
            voice_t *v = &pl.voices[i];

            if (!v->on || v->chan != chan)
            {
                continue;
            }
            if (type == EV_OFF && v->key == (a & 0x7f) && !v->released)
            {
                if (c->sustain)
                {
                    v->released = 2;
                }
                else
                {
                    Release(v);
                }
            }
            else if (type == EV_BEND)
            {
                SetPitch(v);
            }
            else if (type == EV_SYSTEM && a == 10)      // all sounds off
            {
                v->cut = 1;
            }
            else if (type == EV_SYSTEM && a == 11)      // all notes off
            {
                Release(v);
            }
            else if (type == EV_CONTROL && a >= 3 && a <= 5)
            {
                SetVolume(v);
            }
            else if (type == EV_CONTROL && a == 8 && !c->sustain
                  && v->released == 2)
            {
                Release(v);
            }
        }
    } while (!last);

    t = Delay(&pl.score_at) * out_rate + pl.tick_frac;    // 140 ticks a second
    pl.wait_samples += t / 140;
    pl.tick_frac = t % 140;
}

// Loudness, limiter and volume, from mix to out.
static void Output(short *out, int n)
{
    int peak = 0, gain, step, i, limit = pl.limiter;
    const int *m = pl.mix, *end = pl.mix + n * 2;

    for (i = 0; i < n * 2; ++i)
    {
        // GAIN_BITS and the quarter of full scale.
        int x = pl.mix[i] >> (GAIN_BITS + 2 - 4);      // 4 bits more

        x = (x * (LOUDNESS >> 5)) >> (4 + 8 - 5);
        pl.mix[i] = x;
        x ^= x >> 31;
        peak = x > peak ? x : peak;
    }

    // Down at once for a peak (within a few samples, below, so it doesn't
    // click), back up over about a third of a second.
    pl.limiter += (4096 - pl.limiter) * n >> 12;
    if (peak * (pl.limiter >> 2) >> 10 > LIMIT)
    {
        pl.limiter = LIMIT * 4096 / peak;
    }

    gain = pl.volume_now >> 8;
    if (pl.volume_now != volume_to)
    {
        // The whole range in 23 ms at 22050 Hz.
        int by = n << 14, d = volume_to - pl.volume_now;

        pl.volume_now += d > by ? by : d < -by ? -by : d;
    }
    step = ((pl.volume_now >> 8) - gain) / n;

    while (m != end)
    {
        int g, x, y;

        limit += (pl.limiter - limit) >> 3;
        g = ((gain >> 3) * limit) >> 12;            // 0-4064
        x = (m[0] * g) >> 12;
        y = (m[1] * g) >> 12;
        out[0] = x > 32767 ? 32767 : x < -32768 ? -32768 : x;
        out[1] = y > 32767 ? 32767 : y < -32768 ? -32768 : y;
        gain += step;
        m += 2;
        out += 2;
    }
}

static int Render(short *out, int samples)
{
    int i, n, time, active = 0;

    while (samples > 0)
    {
        while (pl.playing && pl.wait_samples <= 0)
        {
            Tick();
        }
        n = samples < BLOCK ? samples : BLOCK;
        if (pl.playing && pl.wait_samples < n)
        {
            n = pl.wait_samples;
        }
        time = n * 44100 / out_rate;

        memset(pl.mix, 0, n * 2 * sizeof(int));
        active = 0;
        for (i = 0; i < VOICES; ++i)
        {
            if (pl.voices[i].on)
            {
                ++active;
                MixVoice(&pl.voices[i], n, time);
            }
        }
        if (active > pl.peak_voices)
        {
            pl.peak_voices = active;
        }
        pl.voice_samples += active * n;

        Output(out, n);
        out += n * 2;
        samples -= n;
        if (pl.playing)
        {
            pl.wait_samples -= n;
        }
    }

    return pl.playing || active;
}

// On the Media Engine or here.
static void RenderJob(void *arg)
{
    pl.result = Render(pl.out, pl.samples);
}

int Gus_Render(short *out, int samples)
{
    static const pspme_range_t range = { &pl, sizeof(pl) };
    int result = 0;

    while (samples > 0)
    {
        pl.samples = samples < OUT_MAX ? samples : OUT_MAX;
        PSPMe_Run(RenderJob, NULL, &range, 1);
        memcpy(out, pl.out, pl.samples * 2 * sizeof(short));
        out += pl.samples * 2;
        samples -= pl.samples;
        result = pl.result;
    }
    gus_stats.peak_voices = pl.peak_voices;
    gus_stats.voice_samples = pl.voice_samples;

    return result;
}
