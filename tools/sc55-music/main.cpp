//
// Copyright(C) 2026 The Butter Doom authors
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// DESCRIPTION:
//     Makes Butter Doom music packs: plays the songs of a WAD on an
//     emulated Roland SC-55 (Nuked SC-55, with the user's own ROMs) and
//     saves them as MP3 files that loop without a gap.
//

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <numbers>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "backend/diagnostics.h"
#include "backend/emu.h"
#include "common/rom_loader.h"
#include "lame.h"

namespace fs = std::filesystem;

typedef std::vector<uint8_t> bytes_t;

static const char *const VERSION = TOOL_VERSION;

static const int OUT_RATE = 44100;
static const int MP3_FRAME = 1152;
static const double MAX_SECONDS = 20 * 60;

struct options_t
{
    std::vector<fs::path> wads;
    fs::path roms;
    fs::path out;
    std::string romset;
    std::vector<std::string> songs;
    int bitrate = 192;
    double gain_db = 5.5;       // about as loud as the usual SC-55 packs
    int jobs = 0;
    bool overwrite = false;
};

//
// Songs: MUS or MIDI data to a list of MIDI messages.
//

struct event_t
{
    double time;                // seconds
    bytes_t data;
};

struct song_t
{
    std::vector<event_t> events;
    double length = 0;          // seconds
};

// Reads past the end give 0 and set 'bad'.
struct reader_t
{
    const uint8_t *p, *end;
    bool bad = false;

    reader_t(const uint8_t *data, size_t len) : p(data), end(data + len) {}

    int U8()
    {
        if (p >= end)
        {
            bad = true;
            return 0;
        }
        return *p++;
    }
    uint32_t BE(int n)
    {
        uint32_t v = 0;

        while (n-- > 0)
        {
            v = (v << 8) | (uint32_t) U8();
        }
        return v;
    }
    uint32_t VarLen()
    {
        uint32_t v = 0;
        int c, n = 0;

        do
        {
            c = U8();
            v = (v << 7) | (uint32_t) (c & 0x7f);
        } while ((c & 0x80) && ++n < 5 && !bad);
        return v;
    }
};

// As mus2mid.c: 140 ticks a second, the channels handed out in order of
// use, leaving out MIDI's drum channel, which MUS channel 15 gets.
static bool ParseMus(const bytes_t &mus, song_t &song)
{
    static const uint8_t controllers[15] =
    {
        0x00, 0x20, 0x01, 0x07, 0x0a, 0x0b, 0x5b, 0x5d,
        0x40, 0x43, 0x78, 0x7b, 0x7e, 0x7f, 0x79,
    };
    int channels[16], volume[16], next = 0;
    uint64_t ticks = 0;
    size_t start;

    if (mus.size() < 16)
    {
        return false;
    }
    start = (size_t) (mus[6] | (mus[7] << 8));
    if (start >= mus.size())
    {
        return false;
    }

    std::fill(channels, channels + 16, -1);
    std::fill(volume, volume + 16, 127);
    reader_t r(mus.data() + start, mus.size() - start);

    for (;;)
    {
        int desc = r.U8(), type = (desc >> 4) & 7, ch = desc & 15;
        double time = (double) ticks / 140;
        auto add = [&](int status, int a, int b)
        {
            bytes_t m = {(uint8_t) (status | channels[ch]),
                         (uint8_t) (a & 0x7f)};

            if (b >= 0)
            {
                m.push_back((uint8_t) (b & 0x7f));
            }
            song.events.push_back({time, m});
        };

        if (r.bad)
        {
            return false;
        }
        if (type == 6)
        {
            break;
        }

        if (channels[ch] < 0)
        {
            if (ch == 15)
            {
                channels[ch] = 9;
            }
            else
            {
                channels[ch] = next++;
                next += next == 9;
                if (channels[ch] > 15)
                {
                    return false;
                }
            }
            add(0xb0, 0x7b, 0);
        }

        switch (type)
        {
            case 0:
                add(0x80, r.U8(), 0);
                break;
            case 1:
            {
                int key = r.U8();

                if (key & 0x80)
                {
                    volume[ch] = r.U8() & 0x7f;
                }
                add(0x90, key, volume[ch]);
                break;
            }
            case 2:
            {
                int bend = r.U8() * 64;

                add(0xe0, bend & 0x7f, bend >> 7);
                break;
            }
            case 3:
            {
                int c = r.U8();

                if (c < 10 || c > 14)
                {
                    return false;
                }
                add(0xb0, controllers[c], 0);
                break;
            }
            case 4:
            {
                int c = r.U8(), v = r.U8();

                if (c == 0)
                {
                    add(0xc0, v, -1);
                }
                else if (c <= 9)
                {
                    add(0xb0, controllers[c], std::min(v, 127));
                }
                else
                {
                    return false;
                }
                break;
            }
            default:
                break;
        }

        if (desc & 0x80)
        {
            ticks += r.VarLen();
        }
    }

    song.length = (double) ticks / 140;
    return true;
}

static bool ParseMidi(const bytes_t &mid, song_t &song)
{
    struct raw_t
    {
        uint64_t tick;
        uint32_t tempo;         // microseconds, or 0 for a message
        bytes_t data;
    };
    std::vector<raw_t> raw;
    reader_t r(mid.data(), mid.size());
    uint64_t length = 0, last = 0;
    double time = 0, tick_time;
    uint32_t len, division;
    int tracks;

    r.BE(4);
    len = r.BE(4);
    r.BE(2);
    tracks = (int) r.BE(2);
    division = r.BE(2);
    if (r.bad || len < 6 || (size_t) (r.end - r.p) < len - 6
     || division == 0)
    {
        return false;
    }
    r.p += len - 6;

    while (tracks > 0 && r.end - r.p >= 8)
    {
        uint32_t id = r.BE(4);
        uint64_t tick = 0;
        int status = 0;

        // Some files end short: what is there is played.
        len = r.BE(4);
        reader_t t(r.p, std::min((size_t) len, (size_t) (r.end - r.p)));
        r.p = t.end;
        if (id != 0x4d54726b)   // MTrk
        {
            continue;
        }
        --tracks;

        while (t.p < t.end)
        {
            bytes_t m;
            int c;

            tick += t.VarLen();
            c = t.U8();
            if (c == 0xff)
            {
                int type = t.U8();
                uint32_t n = t.VarLen();

                if (type == 0x51 && n == 3)
                {
                    raw.push_back({tick, std::max(t.BE(3), 1u), {}});
                    continue;
                }
                if (type == 0x2f || n > (size_t) (t.end - t.p))
                {
                    break;
                }
                t.p += n;
                continue;
            }
            if (c == 0xf0 || c == 0xf7)
            {
                uint32_t n = t.VarLen();

                if (n > (size_t) (t.end - t.p))
                {
                    break;
                }
                if (c == 0xf0)
                {
                    m.push_back(0xf0);
                }
                m.insert(m.end(), t.p, t.p + n);
                t.p += n;
            }
            else
            {
                if (c & 0x80)
                {
                    status = c;
                    c = t.U8();
                }
                if (status < 0x80 || status >= 0xf0)
                {
                    break;
                }
                m = {(uint8_t) status, (uint8_t) (c & 0x7f)};
                if ((status & 0xe0) != 0xc0)
                {
                    m.push_back((uint8_t) (t.U8() & 0x7f));
                }
            }
            if (t.bad)
            {
                break;
            }
            raw.push_back({tick, 0, m});
        }
        length = std::max(length, tick);
    }

    std::stable_sort(raw.begin(), raw.end(),
                     [](const raw_t &a, const raw_t &b)
                     { return a.tick < b.tick; });

    if (division & 0x8000)      // SMPTE: frames a second, ticks a frame
    {
        int fps = 256 - (int) (division >> 8);

        tick_time = 1.0 / (fps * std::max((int) (division & 0xff), 1));
    }
    else
    {
        tick_time = 0.5 / division;
    }
    for (const raw_t &e : raw)
    {
        time += (double) (e.tick - last) * tick_time;
        last = e.tick;
        if (e.tempo == 0)
        {
            song.events.push_back({time, e.data});
        }
        else if (!(division & 0x8000))
        {
            tick_time = e.tempo / 1e6 / division;
        }
    }
    song.length = time + (double) (length - last) * tick_time;
    return true;
}

static bool ParseSong(const bytes_t &data, song_t &song)
{
    bool ok = data[0] == 'M' && data[1] == 'U' ? ParseMus(data, song)
                                               : ParseMidi(data, song);

    return ok && song.length > 0.1 && song.length < MAX_SECONDS
        && std::any_of(song.events.begin(), song.events.end(),
                       [](const event_t &e)
                       { return (e.data[0] & 0xf0) == 0x90; });
}

//
// The WAD.
//

static bool ReadFile(const fs::path &path, bytes_t &data)
{
    std::ifstream f(path, std::ios::binary);

    if (!f)
    {
        return false;
    }
    data.assign(std::istreambuf_iterator<char>(f), {});
    return !f.bad();
}

// The music lumps by name; of several with one name the last, as in the game.
static bool ReadWad(const fs::path &path, std::map<std::string, bytes_t> &songs,
                    std::vector<std::string> &other)
{
    bytes_t wad;
    auto le32 = [&](size_t o)
    {
        return (uint32_t) wad[o] | (uint32_t) wad[o + 1] << 8
             | (uint32_t) wad[o + 2] << 16 | (uint32_t) wad[o + 3] << 24;
    };

    if (!ReadFile(path, wad) || wad.size() < 12
     || memcmp(wad.data() + 1, "WAD", 3) != 0)
    {
        return false;
    }

    uint64_t count = le32(4), dir = le32(8);

    if (dir + count * 16 > wad.size())
    {
        return false;
    }
    for (uint64_t i = 0; i < count; ++i)
    {
        size_t e = (size_t) (dir + i * 16);
        uint64_t pos = le32(e), size = le32(e + 4);
        std::string name;

        for (int c = 0; c < 8 && wad[e + 8 + (size_t) c] != 0; ++c)
        {
            name += (char) tolower(wad[e + 8 + (size_t) c]);
        }
        // D_INTROA is D_INTRO arranged for the AdLib.
        if (name.compare(0, 2, "d_") != 0 || name == "d_introa"
         || name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")
                != std::string::npos
         || size < 16 || pos + size > wad.size())
        {
            continue;
        }

        bytes_t data(wad.begin() + (long long) pos,
                     wad.begin() + (long long) (pos + size));

        if (!memcmp(data.data(), "MUS\x1a", 4)
         || !memcmp(data.data(), "MThd", 4))
        {
            songs[name] = std::move(data);
        }
        else
        {
            songs.erase(name);
            other.push_back(name);
        }
    }
    return true;
}

//
// Playing a song on the emulator.
//

struct sample_t
{
    float l, r;
};

struct recorder_t
{
    std::vector<sample_t> samples;
    uint64_t count = 0;         // samples the emulator has made
    uint64_t from = 0;          // record from this one
    double sum_l = 0, sum_r = 0;

    static void Callback(void *user, const AudioFrame<int32_t> &in)
    {
        recorder_t *rec = (recorder_t *) user;
        AudioFrame<float> f;
        sample_t s;

        Normalize(in, f);
        s = {f.left, f.right};
        rec->sum_l += s.l;
        rec->sum_r += s.r;
        if (rec->count++ >= rec->from)
        {
            rec->samples.push_back(s);
        }
    }
};

class player_t
{
public:
    recorder_t rec;

    bool Init(const common::LoadRomsetResult &roms)
    {
        RomLocationSet loaded{};

        if (!emu.Init({}) || !emu.LoadRoms(roms.romset, roms.romset_info,
                                           &loaded))
        {
            return false;
        }
        emu.Reset();
        // The mk2 plays some instruments out of tune without a GS reset.
        emu.PostSystemReset(roms.romset == Romset::MK2
                            ? EMU_SystemReset::GS_RESET
                            : EMU_SystemReset::NONE);
        // Nuked SC-55's own measure of time (R_NSPerStep in its renderer).
        step = emu.GetMCU().is_mk1 || emu.GetMCU().is_jv880 ? 600e-9 : 500e-9;
        for (int i = 0; i < 24000000; ++i)
        {
            emu.Step();
        }

        // Half a second of silence: the SC-55's output isn't centred on 0.
        rec.from = UINT64_MAX;
        emu.SetSampleCallback(recorder_t::Callback, &rec);
        RunTo(0.5);
        offset_l = (float) (rec.sum_l / (double) rec.count);
        offset_r = (float) (rec.sum_r / (double) rec.count);
        start = 0.5;
        return true;
    }

    // To this time in seconds since Init.
    void RunTo(double time)
    {
        uint64_t target = (uint64_t) (time / step);

        for (; steps < target; ++steps)
        {
            emu.Step();
        }
    }

    void Play(const song_t &song)
    {
        for (const event_t &e : song.events)
        {
            RunTo(start + e.time);
            emu.PostMIDI(e.data);
        }
        start += song.length;
        RunTo(start);
    }

    // Ends every note and bend before the song starts again.
    void Rewind()
    {
        for (int ch = 0; ch < 16; ++ch)
        {
            emu.PostMIDI(bytes_t{(uint8_t) (0xb0 | ch), 0x7b, 0,
                                 (uint8_t) (0xb0 | ch), 0x79, 0});
        }
    }

    double Rate() { return PCM_GetOutputFrequency(emu.GetPCM()); }
    double Time() { return start; }

    void Centre()
    {
        for (sample_t &s : rec.samples)
        {
            s.l -= offset_l;
            s.r -= offset_r;
        }
    }

private:
    Emulator emu;
    double step = 0, start = 0;
    uint64_t steps = 0;
    float offset_l = 0, offset_r = 0;
};

// Resamples in[first .. first + length) to exactly count samples. cyclic:
// after its end comes its beginning again; otherwise silence.
static std::vector<sample_t> Resample(const std::vector<sample_t> &in,
                                      size_t first, size_t length,
                                      size_t count, bool cyclic)
{
    const int TAPS = 48, PHASES = 512;      // on each side; table steps
    const double ratio = (double) length / (double) count;
    const double cutoff = std::min(1.0, 0.96 / ratio);
    std::vector<float> table((size_t) (TAPS * PHASES + 2));
    std::vector<sample_t> out(count);

    for (size_t i = 0; i < table.size(); ++i)
    {
        double x = (double) i / PHASES, w = x / TAPS;
        double s = x == 0 ? cutoff
                 : std::sin(std::numbers::pi * x * cutoff)
                   / (std::numbers::pi * x);

        // Blackman window
        table[i] = w >= 1 ? 0 : (float) (s * (0.42
                   + 0.5 * std::cos(std::numbers::pi * w)
                   + 0.08 * std::cos(2 * std::numbers::pi * w)));
    }

    for (size_t i = 0; i < count; ++i)
    {
        double pos = (double) i * ratio;
        long long base = (long long) pos;
        double l = 0, r = 0;

        for (long long j = base - TAPS + 1; j <= base + TAPS; ++j)
        {
            double t = std::fabs(pos - (double) j) * PHASES;
            size_t k = (size_t) t;
            long long src = j;
            float c;

            if (k + 1 >= table.size())
            {
                continue;
            }
            if (cyclic)
            {
                src = (src + (long long) length) % (long long) length;
            }
            else if (src < 0 || src >= (long long) length)
            {
                continue;
            }
            c = table[k] + (table[k + 1] - table[k]) * (float) (t - (double) k);
            l += in[first + (size_t) src].l * c;
            r += in[first + (size_t) src].r * c;
        }
        out[i] = {(float) l, (float) r};
    }
    return out;
}

//
// MP3.
//

static size_t FrameSize(const uint8_t *p)
{
    static const int rates[16] =
    {
        0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0,
    };

    // MPEG 1 layer III at 44.1 kHz, all that we make.
    if (p[0] != 0xff || (p[1] & 0xfe) != 0xfa || (p[2] & 0x0c) != 0)
    {
        return 0;
    }
    return (size_t) (144000 * rates[p[2] >> 4] / OUT_RATE + ((p[2] >> 1) & 1));
}

static bool Encode(const std::vector<sample_t> &pcm, int bitrate, bytes_t &mp3)
{
    lame_t lame = lame_init();
    bytes_t buf(pcm.size() * 5 / 4 + 16384);
    int n = -1, m = -1;

    if (lame == NULL)
    {
        return false;
    }
    lame_set_in_samplerate(lame, OUT_RATE);
    lame_set_out_samplerate(lame, OUT_RATE);
    lame_set_num_channels(lame, 2);
    lame_set_mode(lame, JOINT_STEREO);
    lame_set_VBR(lame, vbr_off);
    lame_set_brate(lame, bitrate);
    lame_set_quality(lame, 2);
    lame_set_bWriteVbrTag(lame, 0);
    // Every frame stands alone, so the last can be followed by the first.
    lame_set_disable_reservoir(lame, 1);
    if (lame_init_params(lame) >= 0)
    {
        n = lame_encode_buffer_interleaved_ieee_float(
                lame, &pcm[0].l, (int) pcm.size(), buf.data(),
                (int) buf.size());
    }
    if (n >= 0)
    {
        m = lame_encode_flush(lame, buf.data() + n, (int) buf.size() - n);
    }
    lame_close(lame);
    if (n < 0 || m < 0)
    {
        return false;
    }
    buf.resize((size_t) (n + m));
    mp3 = std::move(buf);
    return true;
}

// Encodes a whole number of frames that can be repeated without a gap.
static bool EncodeLoop(const std::vector<sample_t> &loop, int bitrate,
                       bytes_t &mp3)
{
    // What comes out of a decoder is late by the encoder's 576 samples and
    // the decoder's 529. The file starts half a frame before the song does
    // (with the loop's end), as a decoder can't play that half right.
    const size_t DELAY = 576 + 529, SKIP = 4;
    const size_t lead = SKIP * (size_t) MP3_FRAME - DELAY
                      + (size_t) MP3_FRAME / 2;
    const size_t frames = loop.size() / (size_t) MP3_FRAME;
    const size_t total = lead + loop.size() + 4 * (size_t) MP3_FRAME;
    std::vector<sample_t> pcm(total);
    bytes_t all;
    size_t pos = 0, from = 0, n = 0;

    for (size_t i = 0; i < total; ++i)
    {
        pcm[i] = loop[(i + loop.size() * 8 - lead) % loop.size()];
    }
    if (!Encode(pcm, bitrate, all))
    {
        return false;
    }
    for (; n < SKIP + frames; ++n)
    {
        size_t size = pos + 4 <= all.size() ? FrameSize(&all[pos]) : 0;

        if (n == SKIP)
        {
            from = pos;
        }
        if (size == 0 || pos + size > all.size())
        {
            return false;
        }
        pos += size;
    }
    mp3.assign(all.begin() + (long long) from, all.begin() + (long long) pos);
    return true;
}

// The title songs play once in the game; every other one is repeated.
static bool PlaysOnce(const std::string &name)
{
    return name == "d_intro" || name == "d_dm2ttl";
}

static const char *MakeMp3(const common::LoadRomsetResult &roms,
                           const song_t &song, bool once,
                           const options_t &opt, bytes_t &mp3)
{
    player_t player;
    std::vector<sample_t> pcm;
    float peak = 0, gain = (float) std::pow(10, opt.gain_db / 20);

    if (!player.Init(roms))
    {
        return "the emulator can't use the ROMs";
    }

    recorder_t &rec = player.rec;

    if (once)
    {
        const size_t quiet = (size_t) (player.Rate() / 5);
        size_t end = 0;

        rec.from = rec.count;
        player.Play(song);
        // Until it has been silent for 0.2 s, 10 s at most.
        for (int i = 1; i <= 100; ++i)
        {
            player.RunTo(player.Time() + i * 0.1);
        }
        player.Centre();
        for (size_t i = 0; i < rec.samples.size(); ++i)
        {
            if (std::fabs(rec.samples[i].l) > 2e-4f
             || std::fabs(rec.samples[i].r) > 2e-4f)
            {
                end = i + 1;
            }
        }
        end = std::min(end + quiet, rec.samples.size());
        pcm = Resample(rec.samples, 0, end,
                       (size_t) ((double) end * OUT_RATE / player.Rate()),
                       false);
    }
    else
    {
        // The second time round has the notes still fading from the first.
        const size_t fade = (size_t) (player.Rate() / 50);
        size_t first, length, frames;

        rec.from = rec.count
                 + (uint64_t) ((song.length - 0.05) * player.Rate());
        player.Play(song);
        first = rec.samples.size();
        player.Rewind();
        player.Play(song);
        length = rec.samples.size() - first;
        player.Centre();
        if (first < fade)
        {
            return "the song is too short";
        }

        // Over the last 20 ms into the end of the first time round, which
        // is what the beginning follows on from.
        for (size_t i = 0; i < fade; ++i)
        {
            sample_t &s = rec.samples[first + length - fade + i];
            const sample_t &p = rec.samples[first - fade + i];
            float f = (float) (i + 1) / (float) fade;

            s.l += (p.l - s.l) * f;
            s.r += (p.r - s.r) * f;
        }

        // A whole number of MP3 frames: the tempo changes by 13 ms a song
        // at most.
        frames = (size_t) std::lround((double) length / player.Rate()
                                      * OUT_RATE / MP3_FRAME);
        pcm = Resample(rec.samples, first, length,
                       std::max<size_t>(frames, 1) * (size_t) MP3_FRAME, true);
    }

    if (pcm.empty())
    {
        return "the song is silent";
    }
    for (const sample_t &s : pcm)
    {
        peak = std::max({peak, std::fabs(s.l), std::fabs(s.r)});
    }
    if (peak < 1e-4f)
    {
        return "the song is silent";
    }
    gain = std::min(gain, 0.95f / peak);
    for (sample_t &s : pcm)
    {
        s.l *= gain;
        s.r *= gain;
    }

    if (once ? !Encode(pcm, opt.bitrate, mp3)
             : !EncodeLoop(pcm, opt.bitrate, mp3))
    {
        return "MP3 encoding failed";
    }
    return NULL;
}

//
// The program.
//

static std::string Text(const fs::path &path)
{
    std::u8string s = path.u8string();

    return std::string(s.begin(), s.end());
}

static bool WriteFile(const fs::path &path, const bytes_t &data)
{
    // Under another name first, so a stopped run leaves no half a song.
    fs::path part = path;
    std::error_code err;

    part += ".part";
    {
        std::ofstream f(part, std::ios::binary);

        f.write((const char *) data.data(), (std::streamsize) data.size());
        f.close();
        if (!f)
        {
            fs::remove(part, err);
            return false;
        }
    }
    fs::rename(part, path, err);
    return !err;
}

// The game's folder names: the WAD's name, and the shareware shares Doom's.
static fs::path MusicFolder(const fs::path &wad)
{
    std::string name = Text(wad.stem());

    for (char &c : name)
    {
        c = c >= 'A' && c <= 'Z' ? (char) (c + 32) : c;
    }
    if (name == "doom1")
    {
        name = "doom";
    }
    return fs::path(std::u8string(name.begin(), name.end()));
}

static bool LoadRoms(const options_t &opt, common::LoadRomsetResult &roms)
{
    // The original SC-55 first: its sound is what the usual packs have.
    static const char *const preferred[] =
    {
        "mk1-v1.21", "mk1-v1.20", "mk1-v1.10", "mk1-v1.00", "mk1-v2.00",
        "cm300-v1.20", "cm300-v1.10", "mk2-v1.01", "",
    };
    std::error_code err;

    if (!fs::is_directory(opt.roms, err))
    {
        return false;
    }
    if (!opt.romset.empty())
    {
        return common::LoadRomset(opt.roms, opt.romset,
                                  common::RomLoader::Hashing, {}, roms)
                   == common::LoadRomsetError{};
    }
    for (const char *name : preferred)
    {
        roms = common::LoadRomsetResult();
        if (common::LoadRomset(opt.roms, name, common::RomLoader::Hashing, {},
                               roms) == common::LoadRomsetError{}
         && roms.romset != Romset::JV880)
        {
            return true;
        }
    }
    return false;
}

struct job_t
{
    std::vector<std::string> names;     // the lumps that hold this song
    song_t song;
    bool once;
};

static bool ConvertWad(const fs::path &wad, const options_t &opt,
                       const fs::path &program,
                       const common::LoadRomsetResult &roms)
{
    std::map<std::string, bytes_t> songs;
    std::map<std::pair<bytes_t, bool>, size_t> known;
    std::vector<std::string> other;
    std::vector<job_t> jobs;
    std::vector<std::thread> threads;
    std::atomic<size_t> next = 0;
    std::atomic<int> failed = 0;
    std::mutex print;
    std::error_code err;
    size_t done = 0, total = 0, skipped = 0, count;
    fs::path folder = opt.out;

    printf("\n%s\n", Text(wad.filename()).c_str());
    if (!ReadWad(wad, songs, other))
    {
        printf("  This isn't a WAD file, or it is damaged.\n");
        return false;
    }

    if (folder.empty())
    {
        // Straight to the memory stick if that is where the WAD is.
        bool psp = fs::exists(wad.parent_path() / "EBOOT.PBP", err);

        folder = (psp ? wad.parent_path() : program) / "music";
    }
    folder /= MusicFolder(wad);
    fs::create_directories(folder, err);
    if (!fs::is_directory(folder, err))
    {
        printf("  Can't create the folder %s\n", Text(folder).c_str());
        return false;
    }

    for (auto &[name, data] : songs)
    {
        song_t song;
        bool once = PlaysOnce(name);

        if (!opt.songs.empty() && std::find(opt.songs.begin(), opt.songs.end(),
                                            name) == opt.songs.end())
        {
            continue;
        }
        if (!opt.overwrite && fs::exists(folder / (name + ".mp3"), err))
        {
            ++skipped;
            continue;
        }
        if (auto k = known.find({data, once}); k != known.end())
        {
            jobs[k->second].names.push_back(name);
            ++total;
            continue;
        }
        if (!ParseSong(data, song))
        {
            printf("  %s: not a song this program can play\n", name.c_str());
            ++failed;
            continue;
        }
        known[{data, once}] = jobs.size();
        jobs.push_back({{name}, std::move(song), once});
        ++total;
    }
    for (const std::string &name : other)
    {
        printf("  %s: already a recording, not converted\n", name.c_str());
    }
    if (skipped > 0)
    {
        printf("  %zu already converted (--overwrite makes them again)\n",
               skipped);
    }
    if (jobs.empty())
    {
        printf("  %s\n", failed > 0 || skipped > 0 ? "Nothing more to do."
                                                   : "No songs found.");
        return failed == 0;
    }
    printf("  %zu songs to %s\n", total, Text(folder).c_str());
    fflush(stdout);

    // The longest first, so none is left to finish alone.
    std::sort(jobs.begin(), jobs.end(), [](const job_t &a, const job_t &b)
              { return a.song.length > b.song.length; });

    // Each takes up to 100 MB of memory, so not more than 16 at a time.
    count = opt.jobs > 0 ? (size_t) opt.jobs
          : std::clamp(std::thread::hardware_concurrency(), 1u, 16u);
    for (size_t i = 0; i < std::min(count, jobs.size()); ++i)
    {
        threads.emplace_back([&]()
        {
            for (size_t n; (n = next++) < jobs.size();)
            {
                const job_t &job = jobs[n];
                const char *problem;
                bytes_t mp3;

                try
                {
                    problem = MakeMp3(roms, job.song, job.once, opt, mp3);
                }
                catch (const std::bad_alloc &)
                {
                    problem = "not enough memory";
                }

                std::scoped_lock lock(print);

                for (const std::string &name : job.names)
                {
                    const char *p = problem;

                    if (p == NULL
                     && !WriteFile(folder / (name + ".mp3"), mp3))
                    {
                        p = "can't write the file";
                    }
                    printf("  [%zu/%zu] %s.mp3  %d:%02d%s%s\n", ++done, total,
                           name.c_str(), (int) job.song.length / 60,
                           (int) job.song.length % 60,
                           p != NULL ? "  FAILED: " : "", p != NULL ? p : "");
                    failed += p != NULL;
                }
                fflush(stdout);
            }
        });
    }
    for (std::thread &t : threads)
    {
        t.join();
    }
    return failed == 0;
}

static void Usage()
{
    printf(
"Drop a WAD file on sc55-music.exe, or:\n"
"\n"
"  sc55-music [options] <wad> [<wad> ...]\n"
"\n"
"  --roms <folder>   your SC-55's ROM files (default: the roms folder beside\n"
"                    this program)\n"
"  --romset <name>   which SC-55 to use if there are several, such as\n"
"                    mk1-v1.21 or mk2-v1.01\n"
"  --out <folder>    where to make the <wad name> folder (default: the music\n"
"                    folder beside EBOOT.PBP if the WAD is there, otherwise\n"
"                    beside this program)\n"
"  --song <name>     only this song, such as d_e1m1 (can be repeated)\n"
"  --bitrate <kbps>  96 to 320 (default 192)\n"
"  --gain <dB>       loudness (default 5.5)\n"
"  --jobs <n>        songs to convert at the same time\n"
"  --overwrite       make songs again that are already there\n");
}

static int Run(const std::vector<fs::path> &args)
{
    common::LoadRomsetResult roms;
    options_t opt;
    std::error_code err;
    fs::path program = fs::absolute(args[0], err).parent_path();
    bool ok = true;

#ifdef _WIN32
    wchar_t exe[4096];
    DWORD len = GetModuleFileNameW(NULL, exe, 4096);

    if (len > 0 && len < 4096)
    {
        program = fs::path(exe).parent_path();
    }
#endif
    opt.roms = program / "roms";
    Diag_SetCallback(nullptr);

    printf("SC-55 music maker %s for Butter Doom\n", VERSION);
    for (size_t i = 1; i < args.size(); ++i)
    {
        std::string a = Text(args[i]);
        const bool more = i + 1 < args.size();

        if (a.compare(0, 2, "--") != 0)
        {
            opt.wads.push_back(args[i]);
        }
        else if (a == "--overwrite")
        {
            opt.overwrite = true;
        }
        else if (a == "--roms" && more)
        {
            opt.roms = args[++i];
        }
        else if (a == "--out" && more)
        {
            opt.out = args[++i];
        }
        else if (a == "--romset" && more)
        {
            opt.romset = Text(args[++i]);
        }
        else if (a == "--song" && more)
        {
            std::string s = Text(args[++i]);

            for (char &c : s)
            {
                c = (char) tolower((unsigned char) c);
            }
            opt.songs.push_back(s);
        }
        else if (a == "--bitrate" && more)
        {
            opt.bitrate = atoi(Text(args[++i]).c_str());
        }
        else if (a == "--gain" && more)
        {
            opt.gain_db = atof(Text(args[++i]).c_str());
        }
        else if (a == "--jobs" && more)
        {
            opt.jobs = std::clamp(atoi(Text(args[++i]).c_str()), 1, 64);
        }
        else
        {
            printf("\n");
            Usage();
            return 2;
        }
    }
    {
        static const int rates[] =
            {96, 112, 128, 160, 192, 224, 256, 320};

        if (std::find(std::begin(rates), std::end(rates), opt.bitrate)
                == std::end(rates))
        {
            printf("\nThe bitrate can be 96, 112, 128, 160, 192, 224, 256 or "
                   "320.\n");
            return 2;
        }
    }
    if (opt.wads.empty())
    {
        printf("\n");
        Usage();
        return 2;
    }

    if (!LoadRoms(opt, roms))
    {
        printf("\nNo complete set of SC-55 ROM files found in\n  %s\n\n"
               "This program needs the ROMs of a Roland SC-55, which belong to "
               "Roland and\naren't included. README.txt says which files it "
               "looks for.\n", Text(opt.roms).c_str());
        return 1;
    }
    printf("Using the SC-55 ROMs %s\n", roms.picked_name.c_str());

    for (const fs::path &wad : opt.wads)
    {
        ok &= ConvertWad(fs::absolute(wad, err), opt, program, roms);
    }
    printf("\n%s\n", ok ? "Done." : "Done, with problems (see above).");
    return ok ? 0 : 1;
}

#ifdef _WIN32
int wmain(int argc, wchar_t **argv)
{
    DWORD processes[2];
    UINT codepage = GetConsoleOutputCP();
    int result;

    SetConsoleOutputCP(CP_UTF8);
    result = Run(std::vector<fs::path>(argv, argv + argc));

    // Started from the desktop, the window would close with the program.
    if (GetConsoleProcessList(processes, 2) == 1)
    {
        printf("\nPress Enter to close this window.");
        fflush(stdout);
        getchar();
    }
    SetConsoleOutputCP(codepage);
    return result;
}
#else
int main(int argc, char **argv)
{
    return Run(std::vector<fs::path>(argv, argv + argc));
}
#endif
