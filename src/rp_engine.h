// rp_engine.h - Ripplez: the sound. Up to 64 taps, chopped before and smeared after.
//
//   in --> predelay + Tone + Low Cut --> Chopper --(+)--> memory --> 1..64 taps --> Slurm --> Duck --> wet --> Mix
//                                                  ^          |
//                                                  +----------+  Feedback: one Length-long delay round the whole machine
//
// Tap k of N sits at  Length * spread_law((k+1)/N)  and has the level taper_law(k). Every tap reads at a whole sample and
// never moves: when a time changes, the old set of taps cross-fades into the new one (23 ms), so nothing bends or aliases.
// The only reads that move are Slurm's detuned voices, through a 16-point windowed sinc.
//
// Every number here that the maker does not publish is our reading (docs/DESIGN.md).
// MIT, (c) 2026 GreasyCratez.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace rp {

constexpr int kMaxTaps = 64, kChunk = 64;
enum Chop { kOff, kTri, kSaw, kRamp, kSquare, kRandom, kSwell, kTrigger, kChops };

inline float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float ease(float t) { return t * t * (3.f - 2.f * t); }             // a cross-fade with no corners
// straight up to 0.8, then bends towards 1.2: the ceiling of the loop and of the wet sound
inline float ceilingOf(float x)
{
    const float a = std::fabs(x);
    if (a <= .8f) return x;
    const float e = (a - .8f) * 2.5f;
    return std::copysign(.8f + .4f * e / (1.f + e), x);
}

// the last stop while the pedal is on: straight up to 0.75, never past 0.89
inline float outCeiling(float x)
{
    const float a = std::fabs(x);
    if (a <= .75f) return x;
    const float e = (a - .75f) / .14f;
    return std::copysign(.75f + .14f * e / (1.f + e), x);
}

struct Settings {
    float level = 1;                       // linear
    float mix = .45f;                      // 0..1
    int taps = 16;
    float length = .6f;                    // seconds, all taps fit in it
    float predelay = 0;                    // seconds
    float feedback = .2f;                  // 0..1
    float spread = 0, taper = 0, width = .5f;              // -1..1
    float tone = 0, slurm = 0;             // -1..1, 0..1
    int chop = kOff;
    float speed = 2;                       // Hz (the LFO shapes)
    float rise = .2f;                      // seconds: Swell's rise, Trigger's release
    int sens = 5;                          // 0..9
    double gridPhase = -1;                 // LFO position from the song, or -1
    bool engage = true, freeze = false, tails = false, killDry = false;
    float lowCut = 0;                      // Hz, 0 = off
    float duck = 0;                        // 0..1
    // bends, all 0 = stock
    float bShuffle = 0, bStuck = 0, bDrag = 0, bJam = 0, bMissing = 0, bInvert = 0, bStarve = 0;
};

// spacing: s 0 = even; negative crowds the taps early (they slow down), positive crowds them late (they speed up).
// Up to half way the gaps change linearly, beyond it exponentially. u and the result run 0..1.
inline float spreadCurve(float u, float a)
{
    const float c = .9f * std::min(a, .5f) * 2.f, x = std::max(0.f, a - .5f) * 2.f;
    const float q = (1.f - c) * u + c * u * u;
    if (x <= 0) return q;
    return lerp(q, (std::exp(5.f * u) - 1.f) / (std::exp(5.f) - 1.f), x);
}
inline float spreadLaw(float u, float s) { return s <= 0 ? spreadCurve(u, -s) : 1.f - spreadCurve(1.f - u, s); }
// level: t positive fades down, negative fades up. pos = 0 first tap, 1 last.
inline float taperLaw(float pos, float t)
{
    if (t < 0) pos = 1.f - pos;
    const float a = std::fabs(t);
    const float g = 1.f - .9f * std::min(a, .5f) * 2.f * pos, x = std::max(0.f, a - .5f) * 2.f;
    return x <= 0 ? g : lerp(g, std::exp(-5.f * pos), x);
}

struct Plan {
    int n = 0, loop = 4410;                // taps, and the feedback delay in samples
    int d[kMaxTaps] = {};
    float gl[kMaxTaps] = {}, gr[kMaxTaps] = {};
    bool operator==(const Plan& o) const
    {
        return n == o.n && loop == o.loop && !std::memcmp(d, o.d, sizeof(int) * size_t(n)) && !std::memcmp(gl, o.gl, sizeof(float) * size_t(n))
               && !std::memcmp(gr, o.gr, sizeof(float) * size_t(n));
    }
};

// A ring whose first kChunk samples are repeated after its end, so a run of up to kChunk samples is always in one piece.
struct Ring {
    std::vector<float> b;
    int mask = 0, w = 0;
    void alloc(int need) { int n = 1; while (n < need + kChunk) n <<= 1; b.assign(size_t(n + kChunk), 0.f); mask = n - 1; w = 0; }
    void write(const float* x, int n)
    {
        for (int i = 0; i < n; i++) {
            const int p = (w + i) & mask;
            b[size_t(p)] = x[i];
            if (p < kChunk) b[size_t(p + mask + 1)] = x[i];
        }
        w = (w + n) & mask;
    }
    // the run of samples that were written d samples before the next n to be written (before write: d >= n)
    const float* ahead(int d) const { return b.data() + ((w - d) & mask); }
    // after write(n): the run d samples before the n just written
    const float* behind(int d, int n) const { return b.data() + ((w - n - d) & mask); }
};

class Engine {
public:
    // what the tests look at
    struct Look { Plan plan; float chopGain = 1; int opens = 0; float duck = 1; } look;

    void prepare(float sampleRate)
    {
        fs = sampleRate;
        for (int c = 0; c < 2; c++) { mem[c].alloc(int(10.2f * fs)); pre[c].alloc(int(2.05f * fs)); sl[c].alloc(int(.06f * fs)); }
        for (int k = 0; k < 4; k++) for (int c = 0; c < 2; c++) {
            static const float ms[2][4] = {{4.7f, 7.9f, 12.3f, 17.9f}, {5.3f, 8.9f, 11.3f, 19.1f}};
            ap[c][k].assign(size_t(std::max(1, int(ms[c][k] * .001f * fs))), 0.f);
            apAt[c][k] = 0;
        }
        // the sinc table: 16 points, 64 steps of a sample (Kaiser 8), one more row to blend into
        for (int p = 0; p <= kPhases; p++) {
            const float frac = float(p) / kPhases;
            double sum = 0, v[kSinc];
            for (int i = 0; i < kSinc; i++) {
                const double x = (i - (kSinc / 2 - 1)) - frac, wx = x / (kSinc / 2), pix = 3.14159265358979 * x;
                v[i] = (std::fabs(x) < 1e-9 ? 1.0 : std::sin(pix) / pix) * (std::fabs(wx) < 1 ? bessel(8.0 * std::sqrt(1 - wx * wx)) / bessel(8.0) : 0);
                sum += v[i];
            }
            for (int i = 0; i < kSinc; i++) sinc[p][i] = float(v[i] / sum);
        }
        started = false; fadeAt = -1; engG = -1;
        preD = preNext = 0; preFade = -1;
        fast = slow = duckEnv = 0; phase = 0; chopG = 0; swell = 0; gate = 0; open = false; since = 0; armed = true;
        frz = 0; frzLoop = 0; lcMix = lcHz = 0; mixDry = -1; fbSm = tailSm = 0; chopA = chopB = 1; apWarm = starve = 0;
        for (int c = 0; c < 2; c++) lp1[c] = lp2[c] = hi[c] = lc1[c] = lc2[c] = dcx[c] = dcy[c] = 0;
        for (int v = 0; v < 6; v++) { lfo[v] = v * .17f; slD[v] = -1; }
        rnd = 0x1234567u; hold = .5f; dragPh = 0; stuckPh = 0; slurmNow = 0; toneNow = 0; duckG = 1;
    }

    // n <= kChunk; in and out may be the same buffers.
    void process(const Settings& s, const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        const float* in[2] = {inL, inR};
        float dry[2][kChunk], x[2][kChunk];
        const float blk = n / fs;
        for (int c = 0; c < 2; c++)
            for (int i = 0; i < n; i++) {
                const float v = in[c][i];
                dry[c][i] = v;
                x[c][i] = std::isfinite(v) ? clampf(v, -4.f, 4.f) : 0.f;
            }
        float key[kChunk];                                  // what the detectors hear
        for (int i = 0; i < n; i++) key[i] = std::max(std::fabs(x[0][i]), std::fabs(x[1][i]));

        const float engTarget = s.engage ? 1.f : 0.f;
        if (engG < 0) engG = engTarget;

        predelayAndTone(s, x, n);
        chopper(s, key, x, n);

        // into the machine
        const Plan want = planFor(s);
        if (!started) { cur = want; started = true; fadeAt = -1; }
        else if (fadeAt < 0 && !(want == cur)) { next = want; fadeAt = 0; }
        look.plan = fadeAt >= 0 ? next : cur;
        const int fadeLen = std::max(64, int(.023f * fs));
        float fadeW[kChunk];
        for (int i = 0; i < n; i++) fadeW[i] = fadeAt < 0 ? 0.f : ease(std::min(1.f, float(fadeAt + i + 1) / fadeLen));

        // Feedback and Freeze
        if (s.freeze && frz <= 0) frzLoop = fadeAt >= 0 ? next.loop : cur.loop;
        const float frzStep = 1.f / (.01f * fs);
        const float fb = clampf(s.feedback, 0.f, 1.f) * .97f * (1.f - 2.f * clampf(s.bInvert, 0.f, 1.f));
        const float fbNow = fbSm;
        fbSm = fb;                                          // ramped over the chunk below
        float frzW[kChunk];
        {
            float z = frz;
            for (int i = 0; i < n; i++) { z = clampf(z + (s.freeze ? frzStep : -frzStep), 0.f, 1.f); frzW[i] = ease(z); }
            frz = z;
        }
        float eng[kChunk];
        {
            float e = engG;
            const float step = 1.f / (.008f * fs);
            for (int i = 0; i < n; i++) { e += clampf(engTarget - e, -step, step); eng[i] = e; }
            engG = e;
        }
        const float dcR = 1.f - 62.8f / fs;
        for (int c = 0; c < 2; c++) {
            float wr[kChunk];
            const float* a = mem[c].ahead(cur.loop);
            const float* b = mem[c].ahead(fadeAt >= 0 ? next.loop : cur.loop);
            const float* h = mem[c].ahead(frzLoop > 0 ? frzLoop : cur.loop);
            for (int i = 0; i < n; i++) {
                const float back = lerp(a[i], b[i], fadeW[i]);
                const float y = back - dcx[c] + dcR * dcy[c];
                dcx[c] = back; dcy[c] = std::fabs(y) < 1e-12f ? 0.f : y;
                float v = x[c][i] * eng[i] + ceilingOf(dcy[c] * lerp(fbNow, fb, float(i + 1) / n));
                if (frzW[i] > 0) v = lerp(v, h[i], frzW[i]);       // frozen: an exact copy, round and round
                wr[i] = std::fabs(v) < 1e-12f ? 0.f : v;
            }
            mem[c].write(wr, n);
        }

        // the taps
        float wet[2][kChunk] = {};
        readTaps(cur, wet, n);
        if (fadeAt >= 0) {
            float other[2][kChunk] = {};
            readTaps(next, other, n);
            for (int c = 0; c < 2; c++) for (int i = 0; i < n; i++) wet[c][i] = lerp(wet[c][i], other[c][i], fadeW[i]);
            fadeAt += n;
            if (fadeAt >= fadeLen) { cur = next; fadeAt = -1; }
        }

        slurm(s, wet, n);

        // Duck, then the mix
        float pk = 0;
        for (int i = 0; i < n; i++) pk = std::max(pk, key[i]);
        duckEnv += (1.f - std::exp(-blk / (pk > duckEnv ? .005f : .2f))) * (std::min(pk, 2.f) - duckEnv);
        const float duck0 = duckG;
        duckG = 1.f - .94f * s.duck * clampf(duckEnv * 4.f, 0.f, 1.f);
        look.duck = duckG;

        const float m = clampf(s.mix, 0.f, 1.f);
        const float wetT = .9f * (m >= 1 ? 1.f : std::pow(std::sin(m * 1.5707963f), 1.15f));     // taps add up: a touch under unity
        const float dryT = s.killDry || m >= 1 ? 0.f : std::cos(m * 1.5707963f);
        if (mixDry < 0) { mixDry = dryA = dryT; mixWet = wetA = wetT; lvl = lvlA = s.level; }
        float dg_[kChunk], wg_[kChunk], lv_[kChunk];
        {
            const float k = std::min(1.f, 1.f / (.003f * fs));
            auto glide = [k](float& a1, float& a2, float t, float* out, int count) {
                for (int i = 0; i < count; i++) { a1 += k * (t - a1); a2 += k * (a1 - a2); out[i] = a2; }
                if (std::fabs(a2 - t) < 2e-4f && std::fabs(a1 - t) < 2e-4f) a1 = a2 = t;
            };
            glide(dryA, mixDry, dryT, dg_, n); glide(wetA, mixWet, wetT, wg_, n); glide(lvlA, lvl, s.level, lv_, n);
        }
        const float tt = s.tails ? 1.f : 0.f, tail0 = tailSm;
        tailSm += clampf(tt - tailSm, -blk / .01f, blk / .01f);

        const float sv0 = starve;
        starve += clampf(clampf(s.bStarve, 0.f, 1.f) - starve, -blk / .04f, blk / .04f);
        const float sv1 = starve;
        float* out[2] = {outL, outR};
        for (int c = 0; c < 2; c++)
            for (int i = 0; i < n; i++) {
                const float t = float(i + 1) / n, e = eng[i];
                float w = wet[c][i] * lerp(duck0, duckG, t);
                if (sv0 > 0 || sv1 > 0) {                   // a sagging supply: the quiet ends gate off, the loud ones fold flat
                    const float sv = lerp(sv0, sv1, t);
                    const float d = w * (1.f + 9.f * sv), a = std::fabs(d);
                    const float crush = (d >= 0 ? d / (1.f + a) : .6f * d / (1.f + .6f * a)) * .55f * clampf((a - .12f * sv) * 12.f, 0.f, 1.f);
                    w = lerp(w, crush, std::min(1.f, sv * 1.5f));
                }
                w = ceilingOf(w * wg_[i] * lv_[i]);
                const float wg = lerp(e, 1.f, lerp(tail0, tailSm, t));       // tails: the echoes ring out when switched off
                const float dg = lerp(1.f, dg_[i] * lv_[i], e);
                if (e <= 0 && wg <= 0) out[c][i] = dry[c][i];                // off: the input, bit for bit
                else out[c][i] = outCeiling((std::isfinite(dry[c][i]) ? clampf(dry[c][i], -4.f, 4.f) * dg : 0.f) + w * wg);
            }
    }

private:
    static constexpr int kSinc = 16, kPhases = 64;
    static double bessel(double x) { double s = 1, t = 1; for (int k = 1; k < 30; k++) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; }
    float noise() { rnd ^= rnd << 13; rnd ^= rnd >> 17; rnd ^= rnd << 5; return float(rnd >> 8) * 5.9604645e-8f; }

    void predelayAndTone(const Settings& s, float (&x)[2][kChunk], int n)
    {
        const int want = int(clampf(s.predelay, 0.f, 2.f) * fs + .5f);
        const int fadeLen = std::max(64, int(.023f * fs));
        if (!started) preD = want;
        else if (preFade < 0 && want != preD) { preNext = want; preFade = 0; }
        for (int c = 0; c < 2; c++) {
            pre[c].write(x[c], n);
            const float* a = pre[c].behind(preD, n);
            if (preFade >= 0) {
                const float* b = pre[c].behind(preNext, n);
                for (int i = 0; i < n; i++) x[c][i] = lerp(a[i], b[i], ease(std::min(1.f, float(preFade + i + 1) / fadeLen)));
            } else {
                float t[kChunk];
                std::memcpy(t, a, sizeof(float) * size_t(n));
                std::memcpy(x[c], t, sizeof(float) * size_t(n));
            }
        }
        if (preFade >= 0) { preFade += n; if (preFade >= fadeLen) { preD = preNext; preFade = -1; } }

        // Tone: left of noon two low-passes, right of noon the lows thinned and the rest lifted. Noon = untouched.
        const float tone0 = toneNow;
        toneNow += clampf(s.tone - toneNow, -n / (.05f * fs), n / (.05f * fs));
        if (toneNow != 0 || tone0 != 0) {
            const float a = std::max(std::fabs(toneNow), std::fabs(tone0));
            const bool dark = (toneNow != 0 ? toneNow : tone0) < 0;
            const float fc = dark ? std::min(.45f * fs, 18000.f * std::pow(700.f / 18000.f, a)) : 900.f;
            const float k = 1.f - std::exp(-6.2831853f * fc / fs);
            for (int c = 0; c < 2; c++)
                for (int i = 0; i < n; i++) {
                    const float v = x[c][i] + 1e-18f, am = std::fabs(lerp(tone0, toneNow, float(i + 1) / n));
                    const float blend = std::min(1.f, am * 8.f);          // eases in just off noon
                    lp1[c] += k * (v - lp1[c]); lp2[c] += k * (lp1[c] - lp2[c]);
                    hi[c] = lp1[c];
                    x[c][i] = dark ? lerp(v, lp2[c] * (1.f + .25f * am), blend) : (v - .85f * am * hi[c]) * (1.f + .45f * am);
                }
        }
        const float lcOn = s.lowCut > 0 ? 1.f : 0.f;
        if (s.lowCut > 0) lcHz += lcHz <= 0 ? s.lowCut - lcHz : .1f * (s.lowCut - lcHz);
        if (lcMix > 0 || lcOn > 0) {
            const float k = 1.f - std::exp(-6.2831853f * std::max(20.f, lcHz) / fs), step = 1.f / (.02f * fs);
            float m = lcMix;
            for (int c = 0; c < 2; c++) {
                m = lcMix;
                for (int i = 0; i < n; i++) {
                    const float v = x[c][i] + 1e-18f;
                    m += clampf(lcOn - m, -step, step);
                    lc1[c] += k * (v - lc1[c]);
                    const float h = v - lc1[c];
                    lc2[c] += k * (h - lc2[c]);
                    x[c][i] = lerp(v, h - lc2[c], ease(m));
                }
            }
            lcMix = m;
        }
    }

    void chopper(const Settings& s, const float* key, float (&x)[2][kChunk], int n)
    {
        const bool lfoShape = s.chop >= kTri && s.chop <= kRandom;
        if (lfoShape && s.gridPhase >= 0) {
            const float want = float(s.gridPhase - std::floor(s.gridPhase));
            if (want < phase - .5f) hold = noise();
            phase = want;
        }
        const float thr = std::pow(10.f, (-9.f - 4.5f * s.sens) * .05f);
        const float fa = 1.f - std::exp(-1.f / (.001f * fs)), fr = 1.f - std::exp(-1.f / (.04f * fs)), sa = 1.f - std::exp(-1.f / (.03f * fs));
        const float step = 1.f / (.004f * fs);                 // no edge of the chopper is faster than 4 ms
        const float makeup = lfoShape ? 1.41f : 1.f;
        const float soft = std::min(1.f, 1.f / (.0007f * fs));
        const float stuck = clampf(s.bStuck, 0.f, 1.f);
        const float relK = std::exp(-1.f / (std::max(.003f, s.rise) * .33f * fs));
        for (int i = 0; i < n; i++) {
            fast += (key[i] > fast ? fa : fr) * (key[i] - fast);
            slow += sa * (fast - slow);
            phase += s.speed / fs;
            if (phase >= 1) { phase -= std::floor(phase); hold = noise(); }
            since += 1;
            float g = 1;
            switch (s.chop) {
            case kTri: g = 1.f - std::fabs(2.f * phase - 1.f); break;
            case kSaw: g = 1.f - phase; break;
            case kRamp: g = phase; break;
            case kSquare: g = phase < .5f ? 1.f : 0.f; break;
            case kRandom: g = hold; break;
            case kSwell:
                if (fast < .5f * thr) armed = true;
                if (fast > thr && since > .08f * fs && (armed || (key[i] >= fast && fast > 2.2f * slow))) { armed = false; since = 0; swell = 0; look.opens++; }
                swell = std::min(1.f, swell + 1.f / (std::max(.003f, s.rise) * fs));
                g = swell * swell;
                break;
            case kTrigger:
                if (!open && fast > thr) { open = true; since = 0; look.opens++; }
                else if (open && fast < .5f * thr && since > .02f * fs) open = false;
                if (open) gate = std::min(1.f, gate + 1.f / (.002f * fs));
                else gate = gate < 1e-4f ? 0.f : gate * relK;
                g = gate;
                break;
            default: break;
            }
            g *= makeup;
            if (stuck > 0) {                                   // the chopper's clock sticks: a hard stutter of its own
                stuckPh += (7.f + 6.f * hold) / fs;
                if (stuckPh >= 1) stuckPh -= 1;
                g = lerp(g, stuckPh < .4f ? 1.5f : 0.f, stuck);
            }
            if (!started) chopG = g;
            if (!started) chopA = chopB = chopG;
            chopG += clampf(g - chopG, -step, step);
            chopA += soft * (chopG - chopA); chopB += soft * (chopA - chopB);
            if (std::fabs(chopB - 1.f) < 2e-4f && chopG == 1.f) chopA = chopB = 1.f;
            if (chopB != 1.f) { x[0][i] *= chopB; x[1][i] *= chopB; }
        }
        look.chopGain = chopB;
    }

    Plan planFor(const Settings& s)
    {
        Plan p;
        p.n = std::max(1, std::min(kMaxTaps, s.taps));
        float length = clampf(s.length, .01f, 10.f);
        if (s.bDrag > 0) {                                     // the clock drags in steps
            dragPh += .9f * float(kChunk) / fs;
            if (dragPh >= 1) dragPh -= 1;
            static const float st[6] = {0, .35f, 1, -.6f, .7f, -1};
            length = clampf(length * (1.f + .2f * s.bDrag * st[int(dragPh * 6) % 6]), .01f, 10.f);
        }
        const float ls = length * fs;
        p.loop = std::max(kChunk * 2, int(ls + .5f));
        const float spread = clampf(s.spread, -1.f, 1.f), taper = clampf(s.taper, -1.f, 1.f), w = clampf(s.width, -1.f, 1.f);
        const float other = 1.f - std::fabs(w);
        float g[kMaxTaps], pl[kMaxTaps], pr[kMaxTaps];
        for (int k = 0; k < p.n; k++) {
            p.d[k] = int(clampf(ls * spreadLaw(float(k + 1) / p.n, spread), 0.f, ls) + .5f);
            g[k] = taperLaw(p.n > 1 ? float(k) / (p.n - 1) : 0.f, taper);
            const bool first = ((k & 1) == 0) == (w >= 0);      // the sign picks which side is first
            pl[k] = first ? 1.f : other;
            pr[k] = first ? other : 1.f;
        }
        if (s.bShuffle > 0)                                    // the levels and sides land on the wrong taps
            for (int k = 0; k < p.n; k++) {
                const uint32_t h = (uint32_t(k) + 7u) * 2654435761u;
                if (float(h >> 24) / 256.f < s.bShuffle) {
                    const int j = int((h >> 8) % uint32_t(p.n));
                    std::swap(g[k], g[j]); std::swap(pl[k], pr[j]);
                }
            }
        if (s.bMissing > 0)
            for (int k = 0; k < p.n - 1; k++)
                if (float(((uint32_t(k) + 3u) * 2246822519u) >> 24) / 256.f < .85f * s.bMissing) g[k] = 0;
        // Level: the same loudness for any number of taps and any shape. Taps that sit close together add up in the lows,
        // so each pair counts by how alike two sounds that far apart usually are (about 0.15 ms).
        double pw = 0;
        const float tau = .00015f * fs;
        for (int k = 0; k < p.n; k++) {
            pw += double(g[k] * g[k]) * (pl[k] * pl[k] + pr[k] * pr[k]);
            for (int j = k + 1; j < p.n; j++) {
                const float dist = float(p.d[j] - p.d[k]);
                if (dist > 6 * tau) break;
                pw += 2.0 * std::exp(-dist / tau) * g[k] * g[j] * (pl[k] * pl[j] + pr[k] * pr[j]);
            }
        }
        const float fbk = clampf(s.feedback, 0.f, 1.f) * .97f;
        const float norm = float(std::sqrt(2.0 / std::max(1e-6, pw))) * std::sqrt(1.f - .8f * fbk * fbk);
        for (int k = 0; k < p.n; k++) {
            const float sign = (s.bInvert > 0 && (k & 1)) ? 1.f - 2.f * s.bInvert : 1.f;
            p.gl[k] = g[k] * pl[k] * norm * sign;
            p.gr[k] = g[k] * pr[k] * norm * sign;
        }
        return p;
    }

    void readTaps(const Plan& p, float (&wet)[2][kChunk], int n) const
    {
        for (int c = 0; c < 2; c++) {
            float* out = wet[c];
            const float* gain = c ? p.gr : p.gl;
            for (int k = 0; k < p.n; k++) {
                const float g = gain[k];
                if (g == 0) continue;
                const float* r = mem[c].behind(p.d[k], n);
                for (int i = 0; i < n; i++) out[i] += r[i] * g;
            }
        }
    }

    // Slurm: three slowly detuning voices a side and a short diffusion behind them. 0 = not there at all.
    void slurm(const Settings& s, float (&wet)[2][kChunk], int n)
    {
        const float jam = clampf(s.bJam, 0.f, 1.f);
        const float target = std::max(clampf(s.slurm, 0.f, 1.f), jam);
        const float a0 = slurmNow;
        slurmNow += clampf(target - slurmNow, -n / (.04f * fs), n / (.04f * fs));
        const float a = slurmNow;
        for (int c = 0; c < 2; c++) sl[c].write(wet[c], n);
        if (a <= 0 && a0 <= 0) {
            if (apFull) { for (auto& side : ap) for (auto& line : side) std::fill(line.begin(), line.end(), 0.f); apFull = false; }
            apWarm = 0;
            return;
        }
        apFull = true;
        static const float baseMs[6] = {11.3f, 16.1f, 21.7f, 12.7f, 17.9f, 23.3f}, rate[6] = {.19f, .31f, .53f, .23f, .37f, .47f};
        static const float cents[6] = {9, 8, 7, 8.5f, 7.5f, 6.5f};
        const float apG = .55f + .39f * jam;
        for (int c = 0; c < 2; c++) {
            float v[kChunk] = {};
            float warm = apWarm;
            for (int k = 0; k < 3; k++) {
                const int id = c * 3 + k;
                lfo[id] += rate[id] * n / fs;
                if (lfo[id] >= 1) lfo[id] -= 1;
                const float depth = cents[id] * .00057779f / (6.2831853f * rate[id]);       // seconds
                const float to = (baseMs[id] * .001f + depth * std::sin(6.2831853f * lfo[id])) * fs;
                const float from = slD[id] < 0 ? to : slD[id];
                slD[id] = to;
                for (int i = 0; i < n; i++) {
                    const float d = from + (to - from) * float(i + 1) / n + float(n - 1 - i);      // behind the newest sample
                    const int di = int(d);
                    const float up = 1.f - (d - float(di));                                         // the fraction above di + 1
                    const float ph = up * kPhases;
                    const int pi = std::min(kPhases - 1, int(ph));
                    const float pf = ph - float(pi);
                    const float* r = sl[c].b.data() + ((sl[c].w - 1 - di - 1 - (kSinc / 2 - 1)) & sl[c].mask);
                    float acc0 = 0, acc1 = 0;
                    for (int t = 0; t < kSinc; t++) { acc0 += r[t] * sinc[pi][t]; acc1 += r[t] * sinc[pi + 1][t]; }
                    v[i] += acc0 + (acc1 - acc0) * pf;
                }
            }
            for (int i = 0; i < n; i++) { warm = std::min(1.f, warm + 1.f / (.04f * fs)); v[i] *= ease(warm); }   // no corner as it starts
            if (c) apWarm = warm;
            for (int k = 0; k < 4; k++) {
                float* line = ap[c][k].data();
                const int len = int(ap[c][k].size());
                int at = apAt[c][k];
                for (int i = 0; i < n; i++) {
                    const float z = line[at], y = z - apG * v[i];
                    float w = v[i] + apG * y;
                    if (std::fabs(w) < 1e-12f) w = 0;
                    line[at] = w;
                    v[i] = y;
                    if (++at == len) at = 0;
                }
                apAt[c][k] = at;
            }
            for (int i = 0; i < n; i++) {
                const float am = lerp(a0, a, float(i + 1) / n);
                const float th = am * 1.25f;
                const float cs = 1.f - th * th * (.5f - th * th / 24.f), sn = th * (1.f - th * th * (1.f / 6.f - th * th / 120.f));
                wet[c][i] = wet[c][i] * cs + v[i] * sn * .53f;
            }
        }
    }

    float fs = 44100;
    Ring mem[2], pre[2], sl[2];
    std::vector<float> ap[2][4];
    int apAt[2][4] = {};
    float sinc[kPhases + 1][kSinc] = {};
    Plan cur, next;
    int fadeAt = -1, preD = 0, preNext = 0, preFade = -1;
    bool started = false, open = false, armed = true, apFull = false;
    float engG = -1, dryA = 0, wetA = 0, lvlA = 1, chopA = 1, chopB = 1, lcMix = 0, lcHz = 0, mixDry = -1, mixWet = 0, lvl = 1, fbSm = 0, tailSm = 0;
    float fast = 0, slow = 0, duckEnv = 0, duckG = 1, phase = 0, chopG = 1, swell = 0, gate = 0, since = 0;
    float apWarm = 0, starve = 0, frz = 0, hold = .5f, dragPh = 0, stuckPh = 0, slurmNow = 0, toneNow = 0;
    int frzLoop = 0;
    float lp1[2] = {}, lp2[2] = {}, hi[2] = {}, lc1[2] = {}, lc2[2] = {}, dcx[2] = {}, dcy[2] = {};
    float lfo[6] = {}, slD[6] = {};
    uint32_t rnd = 1;
};

}  // namespace rp
