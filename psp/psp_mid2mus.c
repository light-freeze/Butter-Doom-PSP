// Standard MIDI file to MUS: see psp_mid2mus.h.
//
// MUS (Doom's music format): a 16-byte header and the instruments used,
// then the score: events of one byte (bit 7: a delay follows, bits 4-6 the
// type, bits 0-3 the channel) and one or two data bytes; a delay is a
// variable-length number of 1/140 s. Channel 15 is percussion.

#include <stdlib.h>
#include <string.h>

#include "psp_mid2mus.h"

#define MAX_TRACKS      64
#define MAX_OUTPUT      (1024 * 1024)
#define MUS_RATE        140             // ticks a second

enum { MUS_OFF, MUS_ON, MUS_BEND, MUS_SYSTEM, MUS_CONTROL, MUS_END = 6 };

typedef struct
{
    const unsigned char *p, *end;
    unsigned long long tick;            // of the next event
    int status;                         // running status
    int done;
} track_t;

typedef struct
{
    unsigned char *data;
    int len, size, failed;
    int last_event;                     // where the last event starts, -1
} buffer_t;

static unsigned int Get32(const unsigned char *p)
{
    return (unsigned int) p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

// A variable-length number; marks the track done if it runs off the end.
static unsigned int ReadVar(track_t *t)
{
    unsigned int v = 0;
    int i, c;

    for (i = 0; i < 4; ++i)
    {
        if (t->p >= t->end)
        {
            t->done = 1;
            return 0;
        }
        c = *t->p++;
        v = v << 7 | (c & 0x7f);
        if (!(c & 0x80))
        {
            return v;
        }
    }
    t->done = 1;
    return 0;
}

static void NextDelta(track_t *t)
{
    unsigned int delta = ReadVar(t);

    if (!t->done && t->p >= t->end)
    {
        t->done = 1;                    // no event after it
    }
    t->tick += delta;
}

static void Put(buffer_t *b, int c)
{
    if (b->len == b->size)
    {
        int size = b->size ? b->size * 2 : 4096;
        unsigned char *data;

        if (size > MAX_OUTPUT || (data = realloc(b->data, size)) == NULL)
        {
            b->failed = 1;
            return;
        }
        b->data = data;
        b->size = size;
    }
    b->data[b->len++] = (unsigned char) c;
}

static void PutDelay(buffer_t *b, unsigned long long ticks)
{
    unsigned char bytes[8];
    int n = 0;

    // The player stops at 100000 ticks anyway.
    if (ticks > 0xfffffff)
    {
        ticks = 0xfffffff;
    }
    do
    {
        bytes[n++] = (unsigned char) (ticks & 0x7f);
        ticks >>= 7;
    } while (ticks > 0);
    while (n > 1)
    {
        Put(b, bytes[--n] | 0x80);
    }
    Put(b, bytes[0]);
}

typedef struct
{
    buffer_t score;
    unsigned long long now;             // MUS tick of the last event
    int velocity[16];                   // last one sent, -1: none yet
    int program[16];
    unsigned char used[128 + 135];      // instruments: programs, 135 + drum
    int channels;                       // bit mask, percussion left out
} song_t;

// An event at MUS tick at: a delay from the one before if needed.
static void Event(song_t *s, unsigned long long at, int type, int chan,
                  int a, int b)
{
    buffer_t *out = &s->score;

    if (out->last_event < 0 && at > 0)
    {
        // A score can't start with a delay: a pitch bend to the middle.
        out->last_event = out->len;
        Put(out, MUS_BEND << 4);
        Put(out, 128);
        s->now = 0;
    }
    if (out->last_event >= 0 && at > s->now)
    {
        out->data[out->last_event] |= 0x80;
        PutDelay(out, at - s->now);
    }
    if (at > s->now)
    {
        s->now = at;
    }

    out->last_event = out->len;
    Put(out, type << 4 | chan);
    if (a >= 0)
    {
        Put(out, a);
    }
    if (b >= 0)
    {
        Put(out, b);
    }
}

// MIDI controllers MUS has (MUS controller number), else -1; system events
// are 10 and up.
static int MusController(int c)
{
    switch (c)
    {
        case 0:   return 1;             // bank select
        case 1:   return 2;             // modulation
        case 7:   return 3;             // volume
        case 10:  return 4;             // pan
        case 11:  return 5;             // expression
        case 91:  return 6;             // reverb
        case 93:  return 7;             // chorus
        case 64:  return 8;             // sustain
        case 67:  return 9;             // soft pedal
        case 120: return 10;            // all sounds off
        case 123: return 11;            // all notes off
        case 126: return 12;            // mono
        case 127: return 13;            // poly
        case 121: return 14;            // reset all controllers
        default:  return -1;
    }
}

// One channel event (status, data bytes) at MUS tick at.
static void ChannelEvent(song_t *s, unsigned long long at, int status,
                         int d1, int d2)
{
    int chan = status & 15, c;

    // MIDI's drums are on channel 10 (9), MUS's on 16 (15).
    chan = chan == 9 ? 15 : chan == 15 ? 9 : chan;

    switch (status & 0xf0)
    {
        case 0x90:
            if (d2 > 0)
            {
                if (chan == 15)
                {
                    s->used[135 + d1] = 1;
                }
                else
                {
                    s->used[s->program[chan]] = 1;
                    s->channels |= 1 << chan;
                }
                if (d2 != s->velocity[chan])
                {
                    s->velocity[chan] = d2;
                    Event(s, at, MUS_ON, chan, d1 | 0x80, d2);
                }
                else
                {
                    Event(s, at, MUS_ON, chan, d1, -1);
                }
                break;
            }
            // Velocity 0: a note off.
        case 0x80:
            Event(s, at, MUS_OFF, chan, d1, -1);
            break;
        case 0xb0:
            c = MusController(d1);
            if (c >= 10)
            {
                Event(s, at, MUS_SYSTEM, chan, c, -1);
            }
            else if (c >= 0)
            {
                Event(s, at, MUS_CONTROL, chan, c, d2);
            }
            break;
        case 0xc0:
            s->program[chan] = d1;
            Event(s, at, MUS_CONTROL, chan, 0, d1);
            break;
        case 0xe0:
            Event(s, at, MUS_BEND, chan, (d2 << 7 | d1) >> 6, -1);
            break;
    }
}

unsigned char *MidToMus(const unsigned char *mid, int len, int *mus_len)
{
    static track_t tracks[MAX_TRACKS];
    static song_t s;
    const unsigned char *p = mid, *end = mid + len;
    int num_tracks = 0, format, division, i, instruments;
    unsigned long long last_tick = 0, acc = 0, denom, end_tick = 0;
    unsigned int tempo = 500000;        // microseconds a quarter note
    unsigned char *out;

    if (len < 14 || memcmp(p, "MThd", 4) != 0 || Get32(p + 4) < 6)
    {
        return NULL;
    }
    format = p[8] << 8 | p[9];
    division = p[12] << 8 | p[13];
    if (format > 1 || division == 0)
    {
        return NULL;
    }
    if (Get32(p + 4) > (unsigned int) (len - 8))
    {
        return NULL;
    }
    p += 8 + Get32(p + 4);

    // The tracks; other chunks are skipped.
    while (end - p >= 8)
    {
        unsigned int size = Get32(p + 4);
        const unsigned char *data = p + 8;

        if (size > (unsigned int) (end - data))
        {
            size = (unsigned int) (end - data);     // cut short: what's there
        }
        if (memcmp(p, "MTrk", 4) == 0)
        {
            if (num_tracks == MAX_TRACKS)
            {
                return NULL;
            }
            memset(&tracks[num_tracks], 0, sizeof(track_t));
            tracks[num_tracks].p = data;
            tracks[num_tracks].end = data + size;
            NextDelta(&tracks[num_tracks]);
            ++num_tracks;
        }
        p = data + size;
    }
    if (num_tracks == 0)
    {
        return NULL;
    }

    // Time: acc / denom seconds. Quarter notes: acc counts microseconds x
    // division; SMPTE (negative division): frames x ticks a frame.
    if (division & 0x8000)
    {
        int fps = 256 - (division >> 8), per_frame = division & 0xff;

        if (per_frame == 0)
        {
            return NULL;
        }
        // 29 means 29.97.
        denom = fps == 29 ? 2997ull * per_frame : 100ull * fps * per_frame;
    }
    else
    {
        denom = (unsigned long long) division * 1000000;
    }

    memset(&s, 0, sizeof(s));
    s.score.last_event = -1;
    for (i = 0; i < 16; ++i)
    {
        s.velocity[i] = -1;
    }

    for (;;)
    {
        track_t *t = NULL;
        unsigned long long at;
        int status, d1, d2;

        // The track with the earliest event; the first one on a tie.
        for (i = 0; i < num_tracks; ++i)
        {
            if (!tracks[i].done && (t == NULL || tracks[i].tick < t->tick))
            {
                t = &tracks[i];
            }
        }
        if (t == NULL || s.score.failed)
        {
            break;
        }

        if (division & 0x8000)
        {
            acc = t->tick * 100;
        }
        else
        {
            acc += (t->tick - last_tick) * tempo;
        }
        last_tick = t->tick;
        at = acc * MUS_RATE / denom;
        end_tick = t->tick;

        status = *t->p;
        if (status & 0x80)
        {
            ++t->p;
        }
        else if (t->status)
        {
            status = t->status;         // running status
        }
        else
        {
            t->done = 1;                // a data byte with no status
            continue;
        }

        if (status == 0xff)
        {
            unsigned int type, size;

            if (t->p >= t->end)
            {
                t->done = 1;
                continue;
            }
            type = *t->p++;
            size = ReadVar(t);
            if (t->done || size > (unsigned int) (t->end - t->p))
            {
                t->done = 1;
                continue;
            }
            if (type == 0x51 && size >= 3)
            {
                tempo = (unsigned int) t->p[0] << 16 | t->p[1] << 8 | t->p[2];
            }
            t->p += size;
            if (type == 0x2f)
            {
                t->done = 1;            // end of track
                continue;
            }
        }
        else if (status == 0xf0 || status == 0xf7)
        {
            unsigned int size = ReadVar(t);

            t->status = 0;
            if (t->done || size > (unsigned int) (t->end - t->p))
            {
                t->done = 1;
                continue;
            }
            t->p += size;
        }
        else if (status >= 0xf0)
        {
            t->done = 1;                // not allowed in a file
            continue;
        }
        else
        {
            int two = (status & 0xe0) != 0xc0;      // not C0/D0

            t->status = status;
            if (t->end - t->p < 1 + two)
            {
                t->done = 1;
                continue;
            }
            d1 = *t->p++ & 0x7f;
            d2 = two ? *t->p++ & 0x7f : 0;
            ChannelEvent(&s, at, status, d1, d2);
        }
        NextDelta(t);
    }

    if (s.score.failed || s.score.last_event < 0)
    {
        free(s.score.data);
        return NULL;
    }

    // The rest of the last bar: up to the latest end of a track.
    for (i = 0; i < num_tracks; ++i)
    {
        if (tracks[i].tick > end_tick)
        {
            end_tick = tracks[i].tick;
        }
    }
    if (!(division & 0x8000))
    {
        acc += (end_tick - last_tick) * tempo;
    }
    else
    {
        acc = end_tick * 100;
    }
    Event(&s, acc * MUS_RATE / denom, MUS_END, 0, -1, -1);
    // The player reads 3 bytes at a time.
    Put(&s.score, 0);
    Put(&s.score, 0);
    if (s.score.failed)
    {
        free(s.score.data);
        return NULL;
    }

    // Header, instrument list, score.
    instruments = 0;
    for (i = 0; i < (int) sizeof(s.used); ++i)
    {
        instruments += s.used[i];
    }
    *mus_len = 16 + instruments * 2 + s.score.len;
    out = malloc(*mus_len);
    if (out != NULL)
    {
        int at = 16, score_len = s.score.len > 0xffff ? 0xffff : s.score.len;
        int start = 16 + instruments * 2, primary = 0;

        for (i = 0; i < 15; ++i)
        {
            primary += (s.channels >> i) & 1;
        }
        memcpy(out, "MUS\x1a", 4);
        out[4] = score_len & 0xff;
        out[5] = score_len >> 8;
        out[6] = start & 0xff;
        out[7] = start >> 8;
        out[8] = primary;
        out[9] = 0;
        out[10] = 0;                    // secondary channels
        out[11] = 0;
        out[12] = instruments & 0xff;
        out[13] = instruments >> 8;
        out[14] = out[15] = 0;
        for (i = 0; i < (int) sizeof(s.used); ++i)
        {
            if (s.used[i])
            {
                out[at++] = i & 0xff;
                out[at++] = i >> 8;
            }
        }
        memcpy(out + start, s.score.data, s.score.len);
    }
    free(s.score.data);
    return out;
}
