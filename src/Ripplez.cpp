// Ripplez - up to 64 taps packed into a set length, chopped before and smeared after. The sound is made in rp_engine.h;
// this file is the front panel: parameters, programs and the clock.
//
// in -> predelay, Tone -> Chopper -> taps (Taps, Length, Spread, Taper, Width, Feedback) -> Slurm -> Mix -> Level
//
// MIT, (c) 2026 GreasyCratez.
#include "mpc_plugin.h"
#include "gc_preset_report.h"
#include "rp_engine.h"

#include <cstdio>
#include <initializer_list>
#include <utility>

namespace {
// Order and ids are permanent once released.
enum P { pLevel, pMix, pTaps, pLength, pFeedback, pSpread, pTaper, pEngage, pFreeze, pTone, pSlurm, pPredelay, pChop, pSpeed, pSens, pWidth, pSync,
         pLowCut, pDuck, pKillDry, pTails,
         bShuffle, bStuck, bDrag, bJam, bMissing, bInvert, bStarve, bBend, kCount };
struct Note { float beats; const char* name; };
const Note kLen[] = {{.25f, "1/16"}, {1.f / 3, "1/8T"}, {.375f, "1/16."}, {.5f, "1/8"}, {2.f / 3, "1/4T"}, {.75f, "1/8."}, {1, "1/4"}, {4.f / 3, "1/2T"},
                     {1.5f, "1/4."}, {2, "1/2"}, {3, "1/2."}, {4, "1 Bar"}, {6, "1.5 Bars"}, {8, "2 Bars"}, {12, "3 Bars"}, {16, "4 Bars"}};
const Note kPre[] = {{0, "Off"}, {.125f, "1/32"}, {1.f / 6, "1/16T"}, {.25f, "1/16"}, {1.f / 3, "1/8T"}, {.375f, "1/16."}, {.5f, "1/8"}, {.75f, "1/8."},
                     {1, "1/4"}, {1.5f, "1/4."}, {2, "1/2"}};
const Note kSpd[] = {{16, "4 Bars"}, {8, "2 Bars"}, {4, "1 Bar"}, {2, "1/2"}, {1.5f, "1/4."}, {1, "1/4"}, {.75f, "1/8."}, {2.f / 3, "1/4T"}, {.5f, "1/8"},
                     {1.f / 3, "1/8T"}, {.25f, "1/16"}, {.125f, "1/32"}};
template <int N> const Note& pick(const Note (&t)[N], float pos) { return t[std::min(N - 1, std::max(0, int(pos * N)))]; }
inline float lengthPos(float ms) { return std::log(rp::clampf(ms, 10, 10000) / 10.f) / std::log(1000.f); }
inline float preMs(float v) { return 1000.f * (v * .01f) * (v * .01f); }
inline float speedHz(float v) { return .1f * std::pow(400.f, rp::clampf(v * .01f, 0, 1)); }          // 0.1 .. 40 Hz
inline float riseS(float v) { return .005f * std::pow(600.f, rp::clampf(v * .01f, 0, 1)); }           // Swell: 5 ms .. 3 s
inline float relS(float v) { return .005f * std::pow(400.f, rp::clampf(v * .01f, 0, 1)); }            // Trigger: 5 ms .. 2 s
inline float lowCutHz(float v) { return v < .5f ? 0.f : 20.f * std::pow(40.f, v * .01f); }            // 20 .. 800 Hz
}

class Ripplez : public mpc::Plugin
{
    static mpc::PluginInfo infoForHost()
    {
        mpc::PluginInfo i;
        i.name = "Ripplez"; i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('R', 'p', 'l', 'z');
        i.version = 1000; i.isInstrument = false;
        i.numInputs = i.numOutputs = 2; i.tailSamples = 44100 * 10;
        return i;
    }

public:
    rp::Engine engine;                     // public: the tests look at what it did
    float bpm = 120;

    Ripplez() : mpc::Plugin(infoForHost())
    {
        addParam(mpc::floatParam("level", "Level", -24, 12, 0, "", 1));             // harmless when the host nudges it
        addParam(mpc::intParam("mix", "Mix", 0, 100, 45, ""));
        addParam(mpc::intParam("taps", "Taps", 1, 64, 16, ""));
        addParam(mpc::logParam("length", "Length", 10, 10000, 700, "", 0));          // ms, or a note value
        addParam(mpc::intParam("feedback", "Feedback", 0, 100, 20, ""));
        addParam(mpc::intParam("spread", "Spread", -100, 100, -20, ""));
        addParam(mpc::intParam("taper", "Taper", -100, 100, 35, ""));
        addParam(mpc::boolParam("engage", "Engage", true));
        addParam(mpc::boolParam("freeze", "Freeze", false));
        addParam(mpc::intParam("tone", "Tone", -100, 100, 0, ""));                   // - darker, + brighter taps
        addParam(mpc::intParam("slurm", "Slurm", 0, 100, 25, ""));
        addParam(mpc::floatParam("predelay", "Predelay", 0, 100, 0, "", 1));         // ms, or a note value
        addParam(mpc::choiceParam("chop", "Chop", {"Off", "Triangle", "Saw", "Ramp", "Square", "Random", "Swell", "Trigger"}, 0));
        addParam(mpc::floatParam("speed", "Speed", 0, 100, 55, "", 1));              // LFO speed, rise or release
        addParam(mpc::intParam("sens", "Sens", 0, 9, 5, ""));                        // Swell and Trigger
        addParam(mpc::intParam("width", "Width", -100, 100, 60, ""));
        addParam(mpc::choiceParam("sync", "Sync", {"Free", "Sync"}, 0));
        addParam(mpc::intParam("low_cut", "Low Cut", 0, 100, 0, ""));
        addParam(mpc::intParam("duck", "Duck", 0, 100, 0, ""));
        addParam(mpc::boolParam("kill_dry", "Kill Dry", false));
        addParam(mpc::boolParam("tails", "Tails", false));
        addParam(mpc::intParam("b_shuffle", "Shuffle", 0, 100, 0, ""));
        addParam(mpc::intParam("b_stuck", "Stuck Chop", 0, 100, 0, ""));
        addParam(mpc::intParam("b_drag", "Drag", 0, 100, 0, ""));
        addParam(mpc::intParam("b_jam", "Jam", 0, 100, 0, ""));
        addParam(mpc::intParam("b_missing", "Missing", 0, 100, 0, ""));
        addParam(mpc::intParam("b_invert", "Invert", 0, 100, 0, ""));
        addParam(mpc::intParam("b_starve", "Starve", 0, 100, 0, ""));
        addParam(mpc::boolParam("b_bend", "Bend", false));
        programs();
    }

    void prepare(double rate, int) override { engine.prepare(float(rate > 0 ? rate : 44100)); }
    // reset() is deliberately not overridden: the framework calls it after every preset pick, and emptying the memory there
    // would click. prepare() starts from empty.

    bool formatValue(int i, float v, std::string& out) override
    {
        char s[32];
        const int n = int(std::floor(v + .5f));
        const bool synced = getInt(pSync) == 1;
        switch (i)
        {
        case pLevel: std::snprintf(s, sizeof s, v > .04f ? "+%.1f dB" : v < -.04f ? "%.1f dB" : "0.0 dB", double(v)); break;
        case pTaps: std::snprintf(s, sizeof s, "%d", n); break;
        case pSens: std::snprintf(s, sizeof s, "%d", n); break;
        case pLength:
            if (synced) std::snprintf(s, sizeof s, "%s", pick(kLen, lengthPos(v)).name);
            else if (v < 1000) std::snprintf(s, sizeof s, "%.0f ms", double(v));
            else std::snprintf(s, sizeof s, "%.2f s", double(v / 1000));
            break;
        case pPredelay:
            if (synced) std::snprintf(s, sizeof s, "%s", pick(kPre, v * .01f).name);
            else std::snprintf(s, sizeof s, "%.0f ms", double(preMs(v)));
            break;
        case pSpeed: {
            const int chop = getInt(pChop);
            if (chop == rp::kSwell || chop == rp::kTrigger) {
                const float t = chop == rp::kSwell ? riseS(v) : relS(v);
                if (t < 1) std::snprintf(s, sizeof s, "%.0f ms", double(t * 1000)); else std::snprintf(s, sizeof s, "%.2f s", double(t));
            }
            else if (synced) std::snprintf(s, sizeof s, "%s", pick(kSpd, v * .01f).name);
            else std::snprintf(s, sizeof s, speedHz(v) < 10 ? "%.2f Hz" : "%.1f Hz", double(speedHz(v)));
            break; }
        case pSpread: case pTaper:
            if (n == 0) std::snprintf(s, sizeof s, i == pSpread ? "Even" : "Flat");
            else if (i == pSpread) std::snprintf(s, sizeof s, n < 0 ? "Slows %d" : "Speeds %d", std::abs(n));
            else std::snprintf(s, sizeof s, n < 0 ? "Fade In %d" : "Fade Out %d", std::abs(n));
            break;
        case pTone: if (n == 0) std::snprintf(s, sizeof s, "Flat"); else std::snprintf(s, sizeof s, n < 0 ? "Dark %d" : "Bright %d", std::abs(n)); break;
        case pWidth: if (n == 0) std::snprintf(s, sizeof s, "Centre"); else std::snprintf(s, sizeof s, n < 0 ? "R first %d" : "L first %d", std::abs(n)); break;
        case pLowCut: if (n == 0) std::snprintf(s, sizeof s, "Off"); else std::snprintf(s, sizeof s, "%.0f Hz", double(lowCutHz(v))); break;
        case pEngage: case pFreeze: case pChop: case pSync: case pKillDry: case pTails: case bBend: return false;
        default: std::snprintf(s, sizeof s, "%d %%", n);
        }
        out = s;
        return true;
    }

    rp::Settings settings(const mpc::ProcessContext& ctx)
    {
        float t[kCount];
        for (int i = 0; i < kCount; i++) t[i] = get(i);
        const bool tempo = ctx.transport.valid && ctx.transport.tempoValid && ctx.transport.bpm >= 20 && ctx.transport.bpm <= 400;
        bpm = tempo ? float(ctx.transport.bpm) : 120.f;
        const float beat = 60.f / bpm;

        rp::Settings s;
        s.level = std::pow(10.f, t[pLevel] * .05f);
        s.mix = t[pMix] * .01f;
        s.taps = int(t[pTaps] + .5f);
        s.chop = int(t[pChop] + .5f);
        const bool sync = t[pSync] > .5f;
        s.length = sync ? std::min(10.f, pick(kLen, lengthPos(t[pLength])).beats * beat) : t[pLength] * .001f;
        s.predelay = sync ? std::min(1.f, pick(kPre, t[pPredelay] * .01f).beats * beat) : preMs(t[pPredelay]) * .001f;
        s.speed = speedHz(t[pSpeed]);
        if (sync)
        {
            const float beats = pick(kSpd, t[pSpeed] * .01f).beats;
            s.speed = bpm / 60.f / beats;
            if (tempo && ctx.transport.playing && ctx.transport.ppqValid && ctx.transport.ppqPos >= 0) s.gridPhase = ctx.transport.ppqPos / beats;
        }
        s.rise = s.chop == rp::kSwell ? riseS(t[pSpeed]) : relS(t[pSpeed]);
        s.sens = int(t[pSens] + .5f);
        s.feedback = t[pFeedback] * .01f; s.spread = t[pSpread] * .01f; s.taper = t[pTaper] * .01f; s.width = t[pWidth] * .01f;
        s.tone = t[pTone] * .01f; s.slurm = t[pSlurm] * .01f; s.lowCut = lowCutHz(t[pLowCut]); s.duck = t[pDuck] * .01f;
        s.engage = t[pEngage] > .5f; s.freeze = t[pFreeze] > .5f; s.killDry = t[pKillDry] > .5f; s.tails = t[pTails] > .5f;
        if (t[bBend] > .5f)
        {
            s.bShuffle = t[bShuffle] * .01f; s.bStuck = t[bStuck] * .01f; s.bDrag = t[bDrag] * .01f; s.bJam = t[bJam] * .01f;
            s.bMissing = t[bMissing] * .01f; s.bInvert = t[bInvert] * .01f; s.bStarve = t[bStarve] * .01f;
        }
        return s;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        if (n <= 0 || ctx.numOutputs < 1 || !ctx.outputs) return;
        rp::Settings s = settings(ctx);

        // In-place buffers are fine: every chunk is copied before anything is written.
        const float* in[2] = {nullptr, nullptr};
        for (int c = 0; c < 2; c++) if (ctx.inputs && ctx.numInputs > 0) in[c] = ctx.inputs[std::min(c, ctx.numInputs - 1)];
        float zero[rp::kChunk], spare[rp::kChunk];
        const double grid = s.gridPhase;
        for (int at = 0; at < n;)
        {
            const int m = std::min(n - at, rp::kChunk);
            if (!in[0] || !in[1]) std::fill(zero, zero + m, 0.f);
            if (grid >= 0) s.gridPhase = grid + at / ctx.sampleRate * s.speed;
            engine.process(s, in[0] ? in[0] + at : zero, in[1] ? in[1] + at : zero, ctx.outputs[0] + at,
                           ctx.numOutputs > 1 && ctx.outputs[1] ? ctx.outputs[1] + at : spare, m);
            at += m;
        }
    }

private:
    using Set = std::initializer_list<std::pair<int, float>>;
    void prog(const char* name, Set set)
    {
        //            level mix taps len fb spr tap  eng frz tone slur pre chop spd sens width sync lc duck kill tails  bends
        std::vector<float> v = {0, 45, 16, 700, 20, -20, 35, 1, 0, 0, 25, 0, 0, 55, 5, 60, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        for (auto& p : set) v[(size_t)p.first] = p.second;
        addProgram(name, v);
    }
    static float len(int i) { return 10.f * std::pow(1000.f, (float(i) + .5f) / 16.f); }        // Length knob for a note value
    static float spd(int i) { return 100.f * (float(i) + .5f) / 12.f; }
    void programs()
    {
        using namespace rp;
        prog("Init", {});
        // rhythm
        prog("Skipping Stones", {{pTaps, 9}, {pLength, 1400}, {pSpread, 60}, {pTaper, 55}, {pSlurm, 10}, {pFeedback, 10}, {pWidth, 80}});
        prog("Slowing Down", {{pTaps, 11}, {pLength, 1600}, {pSpread, -75}, {pTaper, 40}, {pSlurm, 0}});
        prog("Four On Pond", {{pLevel, -2.5f}, {pSync, 1}, {pLength, len(11)}, {pTaps, 4}, {pSpread, 0}, {pTaper, 25}, {pFeedback, 30}, {pSlurm, 10}});
        prog("Dotted Skates", {{pLevel, -1.0f}, {pSync, 1}, {pLength, len(10)}, {pTaps, 4}, {pSpread, 0}, {pTaper, 40}, {pFeedback, 35}, {pWidth, -90}, {pTone, -20}});
        prog("Sixteen Steps", {{pLevel, -2.0f}, {pSync, 1}, {pLength, len(11)}, {pTaps, 16}, {pSpread, 0}, {pTaper, 20}, {pSlurm, 0}, {pMix, 40}});
        prog("Short Slap", {{pTaps, 2}, {pLength, 120}, {pSpread, 0}, {pTaper, 40}, {pFeedback, 0}, {pSlurm, 15}});
        prog("Wide Gallop", {{pLevel, -1.5f}, {pTaps, 6}, {pLength, 750}, {pSpread, 30}, {pTaper, 0}, {pWidth, 100}, {pFeedback, 25}});
        // swells and reverses
        prog("Rising Water", {{pTaps, 48}, {pLength, 900}, {pTaper, -75}, {pSpread, 0}, {pSlurm, 55}, {pMix, 55}});
        prog("Backwards Bank", {{pLevel, -1.0f}, {pTaps, 32}, {pLength, 700}, {pTaper, -100}, {pSpread, 40}, {pSlurm, 30}, {pFeedback, 0}, {pMix, 65}});
        prog("Bowed Guitar", {{pLevel, 1.0f}, {pChop, kSwell}, {pSpeed, 62}, {pSens, 6}, {pTaps, 40}, {pLength, 1100}, {pSlurm, 60}, {pTaper, 20}, {pMix, 70}});
        prog("Swell Pad", {{pLevel, 1.0f}, {pChop, kSwell}, {pSpeed, 75}, {pSens, 7}, {pTaps, 64}, {pLength, 2500}, {pFeedback, 45}, {pSlurm, 80}, {pTone, -25}, {pMix, 60}});
        // rooms and smears
        prog("Mist Over Pond", {{pTaps, 64}, {pLength, 1800}, {pSpread, -55}, {pTaper, 70}, {pSlurm, 85}, {pFeedback, 35}, {pPredelay, 17}, {pTone, -20}});
        prog("Small Boathouse", {{pLevel, -0.5f}, {pTaps, 40}, {pLength, 240}, {pSpread, -30}, {pTaper, 65}, {pSlurm, 60}, {pFeedback, 15}, {pMix, 35}});
        prog("Big Lake", {{pTaps, 64}, {pLength, 3500}, {pSpread, -20}, {pTaper, 55}, {pSlurm, 100}, {pFeedback, 50}, {pTone, -35}, {pMix, 45}, {pTails, 1}});
        prog("Gated Jetty", {{pTaps, 56}, {pLength, 350}, {pSpread, 0}, {pTaper, 0}, {pSlurm, 45}, {pFeedback, 0}, {pMix, 50}});
        prog("Pipe Comb", {{pTaps, 24}, {pLength, 24}, {pSpread, 0}, {pTaper, 30}, {pFeedback, 65}, {pSlurm, 0}, {pMix, 50}});
        prog("Metal Culvert", {{pTaps, 7}, {pLength, 45}, {pSpread, 25}, {pTaper, 0}, {pFeedback, 80}, {pSlurm, 15}, {pTone, 30}, {pMix, 40}});
        // chopped
        prog("Tremolo Ripples", {{pChop, kTri}, {pSpeed, 67}, {pTaps, 6}, {pLength, 500}, {pSlurm, 20}, {pMix, 55}});
        prog("Saw Teeth", {{pChop, kSaw}, {pSync, 1}, {pSpeed, spd(8)}, {pLength, len(9)}, {pTaps, 8}, {pSpread, 0}, {pMix, 55}});
        prog("Ramp Throbs", {{pChop, kRamp}, {pSync, 1}, {pSpeed, spd(5)}, {pLength, len(10)}, {pTaps, 12}, {pFeedback, 30}, {pTaper, 25}});
        prog("Square Dance", {{pLevel, -2.0f}, {pChop, kSquare}, {pSync, 1}, {pSpeed, spd(10)}, {pLength, len(8)}, {pTaps, 3}, {pSpread, 0}, {pFeedback, 40}, {pSlurm, 0}});
        prog("Rain On Tin", {{pChop, kRandom}, {pSpeed, 78}, {pTaps, 24}, {pLength, 900}, {pTone, 45}, {pWidth, 100}, {pSlurm, 10}});
        prog("Gate Splash", {{pChop, kTrigger}, {pSpeed, 40}, {pSens, 4}, {pTaps, 32}, {pLength, 450}, {pTaper, 45}, {pSlurm, 35}, {pMix, 55}});
        // that stay out of the way
        prog("Behind The Beat", {{pSync, 1}, {pLength, len(9)}, {pPredelay, 30}, {pTaps, 5}, {pDuck, 70}, {pFeedback, 35}, {pMix, 45}});
        prog("Vocal Tail", {{pTaps, 32}, {pLength, 1200}, {pTaper, 60}, {pDuck, 60}, {pLowCut, 45}, {pSlurm, 50}, {pTone, -15}});
        prog("Bright Spray", {{pTaps, 20}, {pLength, 320}, {pSpread, 70}, {pTaper, -30}, {pTone, 65}, {pWidth, -100}, {pSlurm, 20}});
        prog("Endless Shore", {{pTaps, 48}, {pLength, 4000}, {pFeedback, 88}, {pSlurm, 75}, {pTone, -30}, {pTaper, 0}, {pSpread, 0}, {pLowCut, 30}});
        // bent
        prog("Bent: Loose Stones", {{pLevel, -0.5f}, {bBend, 1}, {bShuffle, 80}, {bMissing, 45}, {pTaps, 24}, {pLength, 800}, {pSpread, 30}, {pTaper, 60}});
        prog("Bent: Stuck Skater", {{bBend, 1}, {bStuck, 85}, {bDrag, 30}, {pTaps, 12}, {pLength, 600}, {pFeedback, 35}});
        prog("Bent: Jammed Sluice", {{bBend, 1}, {bJam, 90}, {bInvert, 40}, {pTaps, 6}, {pLength, 300}, {pFeedback, 40}, {pMix, 50}});
        prog("Bent: Low Battery", {{pLevel, -3.0f}, {bBend, 1}, {bStarve, 65}, {bDrag, 70}, {bInvert, 100}, {pTaps, 20}, {pLength, 500}, {pFeedback, 45}, {pSlurm, 0}});
    }
};
#ifndef RIPPLEZ_NO_ENTRY
GC_PLUGIN_ENTRY(Ripplez)
#endif
