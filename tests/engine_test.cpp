// The engine and the plugin, measured. Every line that says "ok"/"FAIL" is a limit; the numbers go into docs/DESIGN.md.
#define RIPPLEZ_NO_ENTRY
#include "../src/Ripplez.cpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
using namespace rp;
static int fails = 0;
static void check(bool ok, const char* what) { std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++fails; }
static const float kSr = 44100;
static uint32_t rs = 7;
static float noise() { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return float(int32_t(rs)) * 4.6566129e-10f; }
using Src = std::function<float(int)>;
static Src sine(float hz, float a = .3f) { return [=](int i) { return a * float(std::sin(6.283185307179586 * double(hz) * i / double(kSr))); }; }
static Src hiss(float a = .2f) { return [=](int) { return a * noise(); }; }
static Src quiet() { return [](int) { return 0.f; }; }
// wet only, plain: what each test changes is all that changes
struct Rig {
    Engine e; Settings s; std::vector<float> l, r; int t = 0;
    Rig() { e.prepare(kSr); s.mix = 1; s.feedback = 0; s.width = 0; }
    void run(float sec, const Src& src, bool keepIt = true, int block = 64) {
        std::vector<float> a(kChunk), b(kChunk);
        for (int left = int(sec * kSr); left > 0;) {
            const int n = std::min(std::min(block, kChunk), left);
            for (int i = 0; i < n; i++) a[i] = b[i] = src(t++);
            e.process(s, a.data(), b.data(), a.data(), b.data(), n);
            if (keepIt) { l.insert(l.end(), a.begin(), a.begin() + n); r.insert(r.end(), b.begin(), b.begin() + n); }
            left -= n;
        }
    }
    void clear() { l.clear(); r.clear(); }
    // the response to one impulse
    void hit(float sec, float a = .5f) { run(.1f, quiet(), false); clear(); const int at = t; run(sec, [=](int i) { return i == at ? a : 0.f; }); }
};
static float rms(const std::vector<float>& v, size_t from = 0) { double s = 0; for (size_t i = from; i < v.size(); i++) s += double(v[i]) * v[i]; return float(std::sqrt(s / double(v.size() - from + 1e-9))); }
static float peak(const std::vector<float>& v) { float p = 0; for (float x : v) p = std::max(p, std::fabs(x)); return p; }
static float db(float x) { return 20 * std::log10(x + 1e-9f); }
// lone steps: the second difference against the median of its neighbourhood (handbook, "Click tests that can see clicks")
static int steps(const std::vector<float>& v) {
    std::vector<float> d(v.size(), 0.f);
    for (size_t i = 1; i + 1 < v.size(); i++) d[i] = std::fabs(v[i + 1] - 2 * v[i] + v[i - 1]);
    int k = 0;
    for (size_t i = 220; i + 220 < d.size(); i++) {
        if (d[i] <= .0006f) continue;
        std::vector<float> m(d.begin() + i - 220, d.begin() + i + 220);
        std::nth_element(m.begin(), m.begin() + 220, m.end());
        if (d[i] / (m[220] + 1e-6f) > 6) { if (getenv("DBG") && k < 4) std::printf("      at %zu: d2 %.5f ratio %.1f\n", i, d[i], d[i] / (m[220] + 1e-6f)); k++; i += 220; }
    }
    return k;
}
static float freq(const std::vector<float>& v, size_t a, size_t b) {
    double first = -1, last = -1; int n = 0;
    for (size_t i = a + 1; i < b; i++) if (v[i - 1] <= 0 && v[i] > 0) { const double x = i - 1 + v[i - 1] / (v[i - 1] - v[i]); if (first < 0) first = x; else n++; last = x; }
    return n > 0 ? float(n * double(kSr) / (last - first)) : 0;
}
static void fft(std::vector<double>& re, std::vector<double>& im) {
    const size_t n = re.size();
    for (size_t i = 1, j = 0; i < n; i++) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); } }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double a = -6.283185307179586 / double(len);
        for (size_t i = 0; i < n; i += len) for (size_t k = 0; k < len / 2; k++) {
            const double c = std::cos(a * double(k)), s = std::sin(a * double(k)), ur = re[i + k], ui = im[i + k];
            const double vr = re[i + k + len / 2] * c - im[i + k + len / 2] * s, vi = re[i + k + len / 2] * s + im[i + k + len / 2] * c;
            re[i + k] = ur + vr; im[i + k] = ui + vi; re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
        }
    }
}
// long-term power spectrum, Hann frames of 8192
static std::vector<double> power(const std::vector<float>& v, size_t from = 4096) {
    const size_t N = 8192; std::vector<double> p(N / 2, 0); int k = 0;
    for (size_t at = from; at + N <= v.size(); at += N / 2, k++) {
        std::vector<double> re(N), im(N, 0);
        for (size_t i = 0; i < N; i++) re[i] = v[at + i] * (.5 - .5 * std::cos(6.283185307179586 * double(i) / N));
        fft(re, im);
        for (size_t i = 0; i < N / 2; i++) p[i] += re[i] * re[i] + im[i] * im[i];
    }
    for (double& x : p) x /= std::max(1, k);
    return p;
}

static std::vector<int> hits(const std::vector<float>& v, float over = 1e-4f) { std::vector<int> k; for (size_t i = 0; i < v.size(); i++) if (std::fabs(v[i]) > over) k.push_back(int(i)); return k; }
static float stereo(const Rig& g, size_t from = 0) { const float a = rms(g.l, from), b = rms(g.r, from); return std::sqrt((a * a + b * b) / 2); }

int main()
{
    char m[500];
    std::printf("tap times and levels\n");
    {
        Rig g; g.s.taps = 8; g.s.length = .8f; g.s.spread = 0; g.s.taper = 0; g.hit(1.f);
        const auto h = hits(g.l);
        float worst = 0; for (size_t k = 0; k < h.size() && k < 8; k++) worst = std::max(worst, std::fabs(h[k] * 1000 / kSr - 100.f * (k + 1)));
        std::snprintf(m, sizeof m, "8 taps in 800 ms, even: %zu echoes, worst %.3f ms off 100 ms steps", h.size(), worst);
        check(h.size() == 8 && worst < .05f, m);
        float lo = 1e9f, hi = 0; for (int at : h) { lo = std::min(lo, std::fabs(g.l[at])); hi = std::max(hi, std::fabs(g.l[at])); }
        std::snprintf(m, sizeof m, "Taper flat: levels within %.3f dB; each %.1f dB under the input (sum of power = 1)", db(hi / lo), db(hi / .5f));
        check(db(hi / lo) < .01f && std::fabs(db(hi / .5f) + 9.95f) < .1f, m);
    }
    for (int n : {1, 64}) {
        Rig g; g.s.taps = n; g.s.length = 4; g.hit(4.2f);
        const auto h = hits(g.l);
        std::snprintf(m, sizeof m, "%d taps in 4 s: %zu echoes, last at %.1f ms", n, h.size(), h.empty() ? 0.f : h.back() * 1000 / kSr);
        check(int(h.size()) == n && std::fabs(h.back() / kSr - 4.f) < .001f, m);
    }
    { Rig g; g.s.taps = 4; g.s.length = 10; g.hit(10.2f); const auto h = hits(g.l);
      std::snprintf(m, sizeof m, "10 s Length (our extension): last echo at %.3f s", h.empty() ? 0.f : h.back() / kSr); check(h.size() == 4 && std::fabs(h.back() / kSr - 10) < .001f, m); }
    std::printf("spread (gaps in ms, 8 taps in 1 s)\n");
    for (float sp : {-1.f, -.5f, -.25f, 0.f, .5f, 1.f}) {
        Rig g; g.s.taps = 8; g.s.length = 1; g.s.spread = sp; g.hit(1.1f);
        const auto h = hits(g.l, 1e-5f);
        std::printf("        %+4.0f:", sp * 100); int prev = 0; std::vector<float> gap; for (int at : h) { gap.push_back((at - prev) * 1000 / kSr); std::printf(" %6.1f", gap.back()); prev = at; } std::printf("\n");
        bool ok = h.size() == 8 && std::fabs(h.back() / kSr - 1) < .001f;
        for (size_t k = 1; k < gap.size(); k++) { if (sp < 0) ok = ok && gap[k] > gap[k - 1]; if (sp > 0) ok = ok && gap[k] < gap[k - 1]; }
        std::snprintf(m, sizeof m, "Spread %+.0f: all 8 inside the Length, gaps %s", sp * 100, sp < 0 ? "grow (slows down)" : sp > 0 ? "shrink (speeds up)" : "even"); check(ok, m);
    }
    {   // linear inside 50: the second difference of the times is constant; beyond: it grows
        auto t = [](float u, float s) { return spreadLaw(u, s); };
        float a = 0, b = 0; for (int k = 1; k < 7; k++) { auto dd = [&](float s) { return t((k + 1) / 8.f, s) - 2 * t(k / 8.f, s) + t((k - 1) / 8.f, s); };
            a = std::max(a, std::fabs(dd(-.5f) - 2 * .9f / 64)); b = std::max(b, dd(-1) / (dd(-1) > 0 ? .9f * 2 / 64 : 1)); }
        std::snprintf(m, sizeof m, "Spread -50: gaps grow by the same step (error %.1e); -100: the step itself grows up to %.1f x", a, b); check(a < 1e-6f && b > 2, m);
    }
    std::printf("taper (levels in dB from the loudest, 8 taps)\n");
    for (float tp : {-1.f, -.5f, 0.f, .5f, 1.f}) {
        Rig g; g.s.taps = 8; g.s.length = .8f; g.s.taper = tp; g.hit(.9f);
        const auto h = hits(g.l, 1e-6f); float top = 0; for (int at : h) top = std::max(top, std::fabs(g.l[at]));
        std::vector<float> lv; std::printf("        %+4.0f:", tp * 100); for (int at : h) { lv.push_back(db(std::fabs(g.l[at]) / top)); std::printf(" %6.1f", lv.back()); } std::printf("\n");
        bool ok = h.size() == 8; for (size_t k = 1; k < lv.size(); k++) { if (tp > 0) ok = ok && lv[k] < lv[k - 1]; if (tp < 0) ok = ok && lv[k] > lv[k - 1]; }
        std::snprintf(m, sizeof m, "Taper %+.0f %s", tp * 100, tp > 0 ? "fades down" : tp < 0 ? "fades up" : "is level"); check(ok, m);
    }
    std::printf("width\n");
    {
        for (float w : {0.f, 1.f, -1.f}) {
            Rig g; g.s.taps = 4; g.s.length = .4f; g.s.width = w; g.hit(.5f);
            const auto a = hits(g.l), b = hits(g.r);
            std::snprintf(m, sizeof m, "Width %+.0f: left echoes %zu (first at %.0f ms), right %zu (first at %.0f ms)", w * 100, a.size(), a.empty() ? 0.f : a[0] * 1000 / kSr, b.size(), b.empty() ? 0.f : b[0] * 1000 / kSr);
            check(w == 0 ? a.size() == 4 && b.size() == 4 && g.l == g.r : a.size() == 2 && b.size() == 2 && (w > 0 ? a[0] < b[0] : b[0] < a[0]), m);
        }
    }
    std::printf("predelay, feedback, freeze\n");
    {
        Rig g; g.s.taps = 1; g.s.length = .2f; g.s.predelay = .35f; g.hit(.8f);
        const auto h = hits(g.l); std::snprintf(m, sizeof m, "predelay 350 ms + 1 tap at 200 ms: echo at %.2f ms", h.empty() ? 0.f : h[0] * 1000 / kSr); check(h.size() == 1 && std::fabs(h[0] * 1000 / kSr - 550) < .1f, m);
        Rig f; f.s.taps = 1; f.s.length = .25f; f.s.feedback = .5f; f.hit(1.3f);
        auto top = [&](float at) { float v = 0; for (int i = int(at * kSr) - 4; i <= int(at * kSr) + 4; i++) v = std::max(v, std::fabs(f.l[size_t(i)])); return v; };
        const float r1 = db(top(.5f) / top(.25f)), r2 = db(top(.75f) / top(.5f));
        std::snprintf(m, sizeof m, "Feedback 50: a repeat every Length, %.2f and %.2f dB under the one before", r1, r2);
        check(std::fabs(r1 + 6.3f) < .4f && std::fabs(r2 + 6.3f) < .4f, m);
        Rig x; x.s.feedback = 1; x.s.taps = 64; x.s.length = .3f; x.s.slurm = 1; x.s.level = 4; x.run(40, hiss(.9f), false); x.run(1, hiss(.9f));
        std::snprintf(m, sizeof m, "Feedback 100, loud noise 40 s: peak %.2f", peak(x.l)); check(peak(x.l) < .9f, m);
        x.s.level = 1; x.clear(); x.run(60, quiet()); std::vector<float> end(x.l.end() - 44100, x.l.end());
        std::snprintf(m, sizeof m, "then silence: %.0f dB after 59 s (feedback tops out at 0.97)", db(peak(end))); check(db(peak(end)) < -40, m);
        Rig z; z.s.length = .5f; z.s.taps = 16; z.run(2, hiss(.2f), false); z.s.freeze = true; z.run(1, sine(220), false); z.run(2, sine(220));
        const float first = stereo(z); z.clear(); z.run(60, quiet(), false); z.run(2, quiet());
        std::snprintf(m, sizeof m, "Freeze: %.2f dB after a minute, new playing kept out", db(stereo(z) / first)); check(std::fabs(db(stereo(z) / first)) < .5f, m);
        Rig y; y.s.length = .37f; y.s.taps = 1; y.run(2, sine(220), false); y.s.freeze = true; y.run(4, sine(220));
        std::snprintf(m, sizeof m, "Freeze on a 220 Hz note: %d steps at the loop seam", steps(y.l)); check(steps(y.l) == 0, m);
    }
    std::printf("loudness (noise, wet only, dB against the input)\n");
    {
        Rig d; d.s.mix = 0; rs = 11; d.run(10, hiss()); const float ref = stereo(d);
        float lo = 99, hi = -99;
        for (int taps : {1, 2, 4, 8, 16, 32, 64}) for (float tp : {-1.f, -.5f, 0.f, .5f, 1.f}) {
            Rig g; g.s.taps = taps; g.s.length = .7f; g.s.taper = tp; g.s.width = .6f; rs = 11; g.run(3, hiss(), false); g.run(4, hiss());
            const float v = db(stereo(g) / ref); lo = std::min(lo, v); hi = std::max(hi, v);
        }
        std::snprintf(m, sizeof m, "1 to 64 taps, every Taper: %+.2f .. %+.2f dB", lo, hi); check(lo > -1.9f && hi < .1f, m);
        // Spread at its ends crowds the taps: measured with noise rolled off above 1 kHz (nearer to music) and with white
        for (int white = 0; white < 2; white++) {
            auto src = [white]() -> Src { auto y = std::make_shared<float>(0.f); return [white, y](int) { const float v = .2f * noise(); *y += .133f * (v - *y); return white ? v : 2.5f * *y; }; };
            Rig q; q.s.mix = 0; rs = 11; q.run(8, src()); lo = 99; hi = -99;
            for (float sp : {-1.f, -.5f, .5f, 1.f}) for (float len : {.02f, .1f, .7f, 4.f}) for (int taps : {4, 16, 64}) {
                Rig g; g.s.taps = taps; g.s.length = len; g.s.spread = sp; rs = 11; g.run(5, src(), false); g.run(4, src());
                const float v = db(stereo(g) / stereo(q)); lo = std::min(lo, v); hi = std::max(hi, v);
            }
            std::snprintf(m, sizeof m, "Spread -100..100, Length 20 ms to 4 s, 4..64 taps, %s noise: %+.2f .. %+.2f dB", white ? "white" : "rolled-off", lo, hi);
            if (white) std::printf("        %s\n", m); else check(lo > -4.4f && hi < 1.6f, m);
        }
        for (float hz : {55.f, 220.f}) {
            float worst = -99; Rig q; q.s.mix = 0; q.run(5, sine(hz)); const float r0 = stereo(q);
            for (int taps : {2, 8, 64}) for (float len : {.02f, .1f, .7f}) { Rig g; g.s.taps = taps; g.s.length = len; g.run(1, sine(hz), false); g.run(4, sine(hz)); worst = std::max(worst, db(stereo(g) / r0)); }
            std::printf("        a steady %.0f Hz note, the worst comb: %+.1f dB\n", hz, worst);
        }
        float worst = -99;
        for (float mix : {.1f, .25f, .45f, .5f, .75f}) { Rig g; g.s.mix = mix; g.s.slurm = .25f; g.s.width = .6f; g.s.feedback = .2f; rs = 11; g.run(3, hiss(), false); g.t = 0; rs = 12; g.run(5, hiss()); Rig q; q.s.mix = 0; rs = 12; q.run(5, hiss()); worst = std::max(worst, db(stereo(g) / stereo(q))); }
        std::snprintf(m, sizeof m, "any Mix: at most %+.2f dB over the input", worst); check(worst < 1.f, m);
        float out[2], in[2];
        for (int k = 0; k < 2; k++) { Rig g, q; q.s.mix = 0; g.s.mix = .5f; g.s.length = .5f; const float lv = k ? .03f : .3f; g.run(3, sine(330, lv), false); g.run(3, sine(330, lv)); q.run(3, sine(330, lv)); out[k] = db(stereo(g)); in[k] = db(stereo(q)); }
        std::snprintf(m, sizeof m, "20 dB quieter playing comes out %.2f dB quieter", out[0] - out[1]); check(std::fabs((out[0] - out[1]) - (in[0] - in[1])) < .5f, m);
    }
    std::printf("tone, low cut, duck\n");
    {
        auto level = [](float tone, float lc, float hz) { Rig g; g.s.tone = tone; g.s.lowCut = lc; g.run(1, sine(hz), false); g.run(1, sine(hz)); Rig d; d.run(1, sine(hz), false); d.run(1, sine(hz)); return db(rms(g.l) / rms(d.l)); };
        std::snprintf(m, sizeof m, "Tone -100: %+.1f dB at 100 Hz, %+.1f at 5 kHz", level(-1, 0, 100), level(-1, 0, 5000)); check(level(-1, 0, 5000) < -20 && level(-1, 0, 100) > -1, m);
        std::snprintf(m, sizeof m, "Tone +100: %+.1f dB at 100 Hz, %+.1f at 5 kHz", level(1, 0, 100), level(1, 0, 5000)); check(level(1, 0, 100) < -8 && level(1, 0, 5000) > 1, m);
        std::snprintf(m, sizeof m, "Low Cut 400 Hz: %+.1f dB at 80 Hz, %+.1f at 3 kHz", level(0, 400, 80), level(0, 400, 3000)); check(level(0, 400, 80) < -20 && level(0, 400, 3000) > -2.5f, m);
        Rig g; g.s.duck = 1; g.s.length = .5f; g.run(2, hiss(.4f)); const float loud = stereo(g, 44100); g.clear(); g.run(1.2f, quiet()); 
        std::vector<float> tail(g.l.begin() + 17640, g.l.begin() + 22050);
        std::snprintf(m, sizeof m, "Duck 100: %.1f dB while playing, %.1f dB 0.4 s after", db(loud), db(rms(tail))); check(rms(tail) > 4 * loud, m);
    }
    std::printf("the chopper (gain that reaches the taps)\n");
    {
        const char* names[] = {"off", "triangle", "saw", "ramp", "square", "random"};
        for (int c = kTri; c <= kRandom; c++) {
            Rig g; g.s.chop = c; g.s.speed = 4; g.s.taps = 1; g.s.length = .01f;
            std::vector<float> gain; g.run(.5f, quiet(), false);
            float biggest = 0, prev = g.e.look.chopGain;
            for (int i = 0; i < int(2 * kSr); i++) { g.run(1 / kSr + 1e-7f, quiet(), false, 1); biggest = std::max(biggest, std::fabs(g.e.look.chopGain - prev)); prev = g.e.look.chopGain; gain.push_back(prev); }
            int cycles = 0; for (size_t i = 1; i < gain.size(); i++) if (gain[i - 1] < .7f && gain[i] >= .7f) cycles++;
            float lo = 9, hi = 0; for (float v : gain) { lo = std::min(lo, v); hi = std::max(hi, v); }
            Rig k; k.s.chop = c; k.s.speed = 7; k.run(1.5f, sine(220, .1f), false); k.run(3, sine(220, .1f));
            std::snprintf(m, sizeof m, "%s at 4 Hz: gain %.2f..%.2f, %d openings in 2 s, fastest edge %.1f ms, %d steps on a sine", names[c], lo, hi, cycles,
                          (hi - lo) / (biggest + 1e-9f) * 1000 / kSr, steps(k.l));
            check(biggest <= 1.f / (.004f * kSr) + 1e-5f && (c == kRandom ? cycles > 0 : cycles >= 7 && cycles <= 9) && steps(k.l) == 0, m);
        }
        auto pattern = [](int i) { const int p = i % 22050; return p < 11025 ? .3f * float(std::sin(6.283185307 * 220 * p / 44100.0)) * std::min(1.f, p / 100.f) * std::min(1.f, (11025 - p) / 400.f) : 0.f; };
        Rig s; s.s.chop = kSwell; s.s.rise = .2f; s.s.sens = 5; s.s.taps = 1; s.s.length = .01f;
        s.run(2, pattern);
        std::vector<float> a(s.l.begin() + 44100 + 500, s.l.begin() + 44100 + 2700), b(s.l.begin() + 44100 + 8800, s.l.begin() + 44100 + 10500);
        std::snprintf(m, sizeof m, "Swell, 4 notes, rise 200 ms: opened %d times, start %.1f dB under the end", s.e.look.opens, db(rms(b) / rms(a))); check(s.e.look.opens == 4 && db(rms(b) / rms(a)) > 12, m);
        Rig t; t.s.chop = kTrigger; t.s.rise = .05f; t.s.sens = 5; t.run(2, pattern);
        std::snprintf(m, sizeof m, "Trigger, 4 notes: opened %d times", t.e.look.opens); check(t.e.look.opens == 4, m);
        // hovering right at the threshold must not chatter
        const float thr = std::pow(10.f, (-9.f - 4.5f * 5) * .05f);
        Rig h; h.s.chop = kTrigger; h.s.sens = 5; h.s.rise = .02f;
        h.run(4, [&](int i) { return thr * (1.f + .25f * noise()) * float(std::sin(6.283185307 * 110 * i / 44100.0)); }, false);
        std::snprintf(m, sizeof m, "Trigger on a level hovering at the threshold, 4 s: opened %d times", h.e.look.opens); check(h.e.look.opens <= 2, m);
        Rig h2; h2.s.chop = kSwell; h2.s.sens = 5; h2.run(4, [&](int i) { return 1.3f * thr * (1.f + .2f * noise()) * float(std::sin(6.283185307 * 110 * i / 44100.0)); }, false);
        std::snprintf(m, sizeof m, "Swell on the same: started %d times", h2.e.look.opens); check(h2.e.look.opens <= 2, m);
        for (int sens : {0, 9}) { Rig q; q.s.chop = kTrigger; q.s.sens = sens; q.run(1, sine(220, .03f)); std::printf("        Trigger, sensitivity %d, a -30 dB note: opened %d\n", sens, q.e.look.opens); }
    }
    std::printf("slurm\n");
    {
        Rig a, b; a.run(2, sine(440)); b.s.slurm = 0; b.run(2, sine(440)); check(a.l == b.l, "Slurm 0 is not there at all");
        for (float hz : {110.f, 1000.f, 5000.f, 12000.f, 15000.f}) {
            Rig g; g.s.slurm = 1; g.s.length = .1f; g.s.taps = 1; g.run(3, sine(hz), false); g.run(6, sine(hz));
            const auto p = power(g.l, 0); const int c = int(hz * 8192 / kSr + .5f); const int wide = std::max(6, int(c * .02f) + 3);
            double nr = 0, fr = 0; for (int i = 4; i < 4096; i++) (std::abs(i - c) <= wide ? nr : fr) += p[size_t(i)];
            std::snprintf(m, sizeof m, "%.0f Hz through full Slurm: everything more than 2 %% away is %.0f dB down", hz, 10 * std::log10(fr / nr + 1e-20)); check(10 * std::log10(fr / nr + 1e-20) < -50, m);
        }
        Rig d; rs = 4; d.run(8, hiss()); float lo = 99, hi = -99;
        for (float a2 : {.25f, .5f, 1.f}) { Rig g; g.s.slurm = a2; rs = 4; g.run(8, hiss()); const float v = db(stereo(g, 8192) / stereo(d, 8192)); lo = std::min(lo, v); hi = std::max(hi, v); }
        std::snprintf(m, sizeof m, "Slurm 25 / 50 / 100 on noise: %+.2f .. %+.2f dB", lo, hi); check(lo > -1.5f && hi < 1.5f, m);
        Rig g; g.s.slurm = 1; g.s.taps = 1; g.s.length = .2f; g.hit(.6f); std::vector<float> after(g.l.begin() + 9500, g.l.end()), all = g.l;
        std::snprintf(m, sizeof m, "full Slurm spreads one echo: %.1f %% of it arrives later than 215 ms", 100 * (rms(after) * rms(after) * after.size()) / (rms(all) * rms(all) * all.size())); check(rms(after) > 0, m);
    }
    std::printf("no clicks (lone steps on a 220 Hz sine)\n");
    {
        auto sweep = [&](const char* name, std::function<void(Settings&, int)> move, std::function<void(Settings&)> setup) {
            Rig g; g.s.mix = .5f; g.s.length = .3f; setup(g.s); g.run(1.5f, sine(220, .1f), false);
            for (int k = 0; k < 40; k++) { move(g.s, k); g.run(.06f, sine(220, .1f)); }
            const int n = steps(g.l) + steps(g.r); std::snprintf(m, sizeof m, "%s: %d", name, n); check(n == 0, m); };
        auto none = [](Settings&) {};
        sweep("Taps 1 to 64 while playing", [](Settings& s, int k) { s.taps = 1 + (k * 13) % 64; }, none);
        sweep("Length turned and jumped", [](Settings& s, int k) { s.length = k < 20 ? .1f + k * .02f : ((k & 1) ? 1.2f : .05f); }, none);
        sweep("Spread, Taper, Width", [](Settings& s, int k) { s.spread = -1 + k / 20.f; s.taper = 1 - k / 20.f; s.width = (k & 4) ? 1.f : -1.f; }, none);
        sweep("Predelay", [](Settings& s, int k) { s.predelay = k * .011f; }, none);
        sweep("Feedback, Tone, Level, Mix", [](Settings& s, int k) { s.feedback = k / 40.f; s.tone = (k - 20) / 20.f; s.level = .5f + k / 80.f; s.mix = k / 39.f; }, none);
        sweep("Slurm on and off", [](Settings& s, int k) { s.slurm = (k / 5) & 1 ? 1.f : 0.f; }, none);
        sweep("Chop type while playing", [](Settings& s, int k) { s.chop = (k / 3) % kChops; }, none);
        sweep("Low Cut, Duck, Kill Dry", [](Settings& s, int k) { s.lowCut = k > 20 ? 150.f : 0; s.duck = k / 39.f; s.killDry = (k / 9) & 1; }, none);
        sweep("Engage on and off", [](Settings& s, int k) { s.engage = (k / 3) & 1; }, none);
        sweep("Engage with Tails", [](Settings& s, int k) { s.engage = (k / 3) & 1; }, [](Settings& s) { s.tails = true; });
        sweep("Freeze on and off", [](Settings& s, int k) { s.freeze = (k / 7) & 1; }, none);
        Rig a; a.s.length = .3f; a.run(2, sine(1000), false); a.s.length = .31f; a.run(.1f, sine(1000));
        std::snprintf(m, sizeof m, "a Length change cross-fades, it does not bend: %.0f Hz during the change", freq(a.l, 0, a.l.size())); check(std::fabs(freq(a.l, 0, a.l.size()) - 1000) < 15, m);
    }
    std::printf("safety\n");
    {
        Rig g; g.s.engage = false; rs = 5; std::vector<float> in(4096); for (float& x : in) x = noise();
        g.run(.05f, quiet(), false); g.clear(); const int t0 = g.t; g.run(4096 / kSr, [&](int i) { return in[size_t(i - t0) % 4096]; });
        check(g.l == in && g.r == in, "not engaged: the output is the input, bit for bit");
        Rig d; d.s.mix = 0; rs = 5; d.run(4096 / kSr, hiss(.7f)); rs = 5; std::vector<float> want(d.l.size()); for (float& x : want) x = .7f * noise();
        check(d.l == want, "Mix 0: the dry sound, bit for bit (flat)");
        Rig y; y.run(1, [](int i) { return i % 1000 == 0 ? NAN : i % 1001 == 0 ? INFINITY : .2f; }); y.clear(); y.s.mix = .5f; y.run(2, sine(220));
        bool fine = true; for (float v : y.l) fine = fine && std::isfinite(v); check(fine && rms(y.l) > .05f, "NaN and infinity at the input do no lasting harm");
        Rig p, q; p.s.slurm = q.s.slurm = .5f; rs = 9; p.run(2, hiss(), true, 64); rs = 9; q.run(2, hiss(), true, 33);
        float df = 0; for (size_t i = 44100; i < std::min(p.l.size(), q.l.size()); i++) df = std::max(df, std::fabs(p.l[i] - q.l[i]));
        std::snprintf(m, sizeof m, "block 64 against 33: largest difference %.4f", df); check(df < .02f, m);
        for (float r : {48000.f, 96000.f}) { Engine e; e.prepare(r); Settings s; s.length = 10; s.predelay = 1; s.slurm = 1; float l[64] = {.3f}, rr[64] = {.3f}; for (int k = 0; k < 2000; k++) e.process(s, l, rr, l, rr, 64); }
        check(true, "48 and 96 kHz run with 10 s Length");
        Rig x; x.s.bShuffle = x.s.bStuck = x.s.bDrag = x.s.bJam = x.s.bMissing = x.s.bInvert = x.s.bStarve = 1; x.s.feedback = 1; x.s.taps = 64; x.s.level = 4; x.run(30, hiss(.9f));
        std::snprintf(m, sizeof m, "every bend full, loud noise 30 s: peak %.2f", peak(x.l)); check(peak(x.l) < .9f && peak(x.l) > 0, m);
    }
    std::printf("plugin\n");
    {
        Ripplez p; p.prepare(kSr, 128);
        std::snprintf(m, sizeof m, "%d programs, %d parameters", p.numPrograms(), p.numParams()); check(p.numPrograms() >= 24 && p.numParams() == kCount, m);
        mpc::ProcessContext c; c.sampleRate = kSr; c.transport.valid = c.transport.tempoValid = true; c.transport.bpm = 90;
        p.set(pSync, 1); p.set(pLength, 10.f * std::pow(1000.f, 11.5f / 16.f)); p.set(pPredelay, 55.f); p.set(pChop, 1); p.set(pSpeed, 46.f);
        const Settings s = p.settings(c);
        std::snprintf(m, sizeof m, "Sync at 90 BPM: Length 1 Bar = %.3f s, predelay 1/8 = %.1f ms, chop 1/4 = %.2f Hz", s.length, s.predelay * 1000, s.speed);
        check(std::fabs(s.length - 4 * 60 / 90.f) < 1e-3f && std::fabs(s.predelay - .5f * 60 / 90.f) < 1e-3f && std::fabs(s.speed - 1.5f) < 1e-3f, m);
        c.transport.bpm = 40; p.set(pLength, 10000.f); const Settings s2 = p.settings(c);
        std::snprintf(m, sizeof m, "4 Bars at 40 BPM is held to %.1f s", s2.length); check(s2.length == 10, m);
    }
    {
        auto same = [](int bend) { Ripplez a, b; a.prepare(kSr, 128); b.prepare(kSr, 128); if (bend) for (int i = bShuffle; i < bBend; i++) b.set(i, 100.f);
            std::vector<float> la(128), lb(128), ra(128), rb(128); mpc::ProcessContext c; c.sampleRate = kSr; c.numFrames = 128; c.numInputs = c.numOutputs = 2; bool eq = true; int t = 0; const Src src = sine(220);
            for (int k = 0; k < 800; k++) { for (int i = 0; i < 128; i++) la[i] = ra[i] = lb[i] = rb[i] = src(t++);
                const float* ia[] = {la.data(), ra.data()}; float* oa[] = {la.data(), ra.data()}; c.inputs = ia; c.outputs = oa; a.process(c);
                const float* ib[] = {lb.data(), rb.data()}; float* ob[] = {lb.data(), rb.data()}; c.inputs = ib; c.outputs = ob; b.process(c); eq = eq && la == lb && ra == rb; }
            return eq; };
        check(same(1), "Bend off: bit for bit the same with every bend knob up");
    }
    {
        Ripplez p; p.prepare(kSr, 128); p.internalResume(); std::vector<float> l, r; int t = 0;
        auto run = [&](float sec) { const Src src = sine(220); for (int k = 0; k < int(sec * kSr / 128); k++) { float a[128], b[128]; for (int i = 0; i < 128; i++) a[i] = b[i] = src(t++);
            float* io[] = {a, b}; p.internalProcess(io, io, 128); l.insert(l.end(), a, a + 128); r.insert(r.end(), b, b + 128); } };
        run(1);
        float worst = 0; std::string who; bool wasBent = false;
        auto d2 = [&](size_t from) { float w = 0; for (size_t i = from; i + 1 < l.size(); i++) w = std::max(w, std::max(std::fabs(l[i + 1] - 2 * l[i] + l[i - 1]), std::fabs(r[i + 1] - 2 * r[i] + r[i - 1]))); return w; };
        for (int k = 0; k < p.numPrograms() + 4; k++) {
            const int prog = k < p.numPrograms() ? k : 3;
            const bool bent = std::string(p.programName(prog)).rfind("Bent", 0) == 0;
            const size_t a = l.size(); p.setProgram(prog); run(.3f);
            if (getenv("DBG")) std::printf("        %s %.4f\n", p.programName(prog), d2(a));
            if (!bent && !wasBent && d2(a) > worst) { worst = d2(a); who = p.programName(prog); }
            wasBent = bent;
        }
        std::snprintf(m, sizeof m, "every preset in turn (bent ones and the switch out of them aside): largest corner %.4f (%s)", worst, who.c_str());
        check(worst < .02f, m);
    }
    {
        double best = 1e9;
        for (int rep = 0; rep < 5; rep++) {
            Rig g; g.s.taps = 64; g.s.length = 3; g.s.slurm = 1; g.s.width = 1; g.s.feedback = .6f; g.s.tone = .4f; g.s.lowCut = 100; g.s.chop = kTri;
            std::vector<float> a(64), b(64), ol(64), orr(64); rs = 3; for (float& x : a) x = .3f * noise(); b = a;
            const int blocks = 6890;
            const auto t0 = std::chrono::steady_clock::now();
            for (int k = 0; k < blocks; k++) { g.s.taps = (k / 400) & 1 ? 63 : 64; g.e.process(g.s, a.data(), b.data(), ol.data(), orr.data(), 64); }
            best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / (blocks * 64 / double(kSr)));
        }
        std::snprintf(m, sizeof m, "CPU, 64 stereo taps + Slurm + chopper: %.2f %% of one core (best of 5)", best * 100); check(best < .04, m);
    }
    std::printf("%d failures\n", fails);
    return fails ? 1 : 0;
}
