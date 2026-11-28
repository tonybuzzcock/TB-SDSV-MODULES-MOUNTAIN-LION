// sdsv_test.cpp
// Tests for the SDS-V module models, with numeric pass/fail, plus demo renders.
//   ./sdsv_test [render dir]
#include "../Source/DSP/SDSV.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <vector>
#include <string>
#include <algorithm>

using namespace sdsv;

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (! ok) ++failures;
}

static void writeWav (const std::string& path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
    FILE* f = std::fopen (path.c_str(), "wb");
    if (! f) return;
    const int n = (int) L.size();
    const int data = n * 4, riff = 36 + data, fmt = 16, br = sr * 4;
    const short pcm = 1, chn = 2, bits = 16, ba = 4;
    std::fwrite ("RIFF", 1, 4, f); std::fwrite (&riff, 4, 1, f); std::fwrite ("WAVEfmt ", 1, 8, f);
    std::fwrite (&fmt, 4, 1, f); std::fwrite (&pcm, 2, 1, f); std::fwrite (&chn, 2, 1, f);
    std::fwrite (&sr, 4, 1, f); std::fwrite (&br, 4, 1, f); std::fwrite (&ba, 2, 1, f); std::fwrite (&bits, 2, 1, f);
    std::fwrite ("data", 1, 4, f); std::fwrite (&data, 4, 1, f);
    for (int i = 0; i < n; ++i)
    {
        const float v[2] = { L[i], R[i] };
        for (int c = 0; c < 2; ++c)
        {
            float x = v[c] * 0.9f;
            x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
            const short s = (short) (x * 32767.0f);
            std::fwrite (&s, 2, 1, f);
        }
    }
    std::fclose (f);
    std::printf ("  wrote %s\n", path.c_str());
}

// Renders one module struck once, mono (L + R)
static std::vector<float> strike (int ch, float vel, double secs, double sr, ModuleSettings* s = 0, bool closed = false)
{
    Rack rack;
    rack.setSampleRate (sr);
    if (s) rack.settings (ch) = *s;
    for (int c = 0; c < kNumModules; ++c) rack.settings (c).pan = 0.5f;
    rack.hit (ch, vel, closed);
    const int n = (int) (secs * sr);
    std::vector<float> L (n), R (n), m (n);
    rack.render (&L[0], &R[0], n);
    for (int i = 0; i < n; ++i) m[i] = 0.5f * (L[i] + R[i]);
    return m;
}

static double peakOf (const std::vector<float>& x, size_t a = 0, size_t b = (size_t) -1)
{
    double p = 0.0;
    b = std::min (b, x.size());
    for (size_t i = a; i < b; ++i) p = std::max (p, (double) std::fabs (x[i]));
    return p;
}
static bool finiteAll (const std::vector<float>& x)
{
    for (size_t i = 0; i < x.size(); ++i) if (! (x[i] == x[i]) || std::fabs (x[i]) > 8.0f) return false;
    return true;
}
// time (s) until the level stays below `frac` of the peak
static double ringTime (const std::vector<float>& x, double sr, double frac)
{
    const double pk = peakOf (x);
    size_t last = 0;
    for (size_t i = 0; i < x.size(); ++i) if (std::fabs (x[i]) > pk * frac) last = i;
    return last / sr;
}
// average frequency from rising zero crossings in [t0, t1)
static double freqAt (const std::vector<float>& x, double sr, double t0, double t1)
{
    const size_t a = (size_t) (t0 * sr), b = std::min (x.size(), (size_t) (t1 * sr));
    int n = 0;
    size_t first = 0, last = 0;
    for (size_t i = a + 1; i < b; ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f) { if (! n) first = i; last = i; ++n; }
    return n > 1 ? (n - 1) * sr / (double) (last - first) : 0.0;
}

int main (int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : ".";
    const double sr = 44100.0;

    std::printf ("Rack order\n");
    check (std::strcmp (moduleName (0), "KICK") == 0 && std::strcmp (moduleName (1), "SNARE") == 0
           && std::strcmp (moduleName (2), "HI HAT") == 0 && std::strcmp (moduleName (3), "TOM 1") == 0
           && std::strcmp (moduleName (4), "TOM 2") == 0 && std::strcmp (moduleName (5), "TOM 3") == 0
           && std::strcmp (moduleName (6), "CYMBAL") == 0, "KICK, SNARE, HI HAT, TOM 1, TOM 2, TOM 3, CYMBAL");
    check (isDigital (2) && isDigital (6) && ! isDigital (0) && ! isDigital (3), "Hi Hat and Cymbal are the digital modules");

    std::printf ("\nEvery module sounds, stays finite and dies away\n");
    for (int ch = 0; ch < kNumModules; ++ch)
    {
        const std::vector<float> m = strike (ch, 1.0f, 7.0, sr);
        char what[96];
        std::snprintf (what, sizeof (what), "%s: peak %.2f, -40 dB after %.2f s", moduleName (ch), peakOf (m), ringTime (m, sr, 0.01));
        check (finiteAll (m) && peakOf (m) > 0.15 && peakOf (m) < 3.0 && peakOf (m, (size_t) (6.5 * sr)) < 1e-3, what);
    }

    std::printf ("\nKick and toms: pitch bends down after the hit\n");
    for (int ch = 0; ch < kNumModules; ++ch)
    {
        if (isDigital (ch) || ch == 1) continue;
        ModuleSettings s; defaultSettings (ch, s);
        for (int i = 0; i < kNumKnobs; ++i) s.prog[kProgKnobs][i] = factoryProgram (ch)[i];
        s.prog[kProgKnobs][kNoise] = 0.0f; s.prog[kProgKnobs][kClick] = 0.0f; s.program = kProgKnobs;
        const std::vector<float> m = strike (ch, 1.0f, 1.0, sr, &s);
        const double f0 = freqAt (m, sr, 0.002, 0.03), f1 = freqAt (m, sr, 0.25, 0.45);
        char what[96];
        std::snprintf (what, sizeof (what), "%s: %.0f Hz at the hit, %.0f Hz later", moduleName (ch), f0, f1);
        check (f0 > f1 * 1.15 && f1 > 0.0, what);
    }

    std::printf ("\nToms are tuned high to low\n");
    {
        double f[3];
        for (int t = 0; t < 3; ++t)
        {
            ModuleSettings s; defaultSettings (kTom1 + t, s);
            s.prog[kProgKnobs][kBend] = 0.0f; s.prog[kProgKnobs][kNoise] = 0.0f; s.prog[kProgKnobs][kClick] = 0.0f;
            s.program = kProgKnobs;
            f[t] = freqAt (strike (kTom1 + t, 1.0f, 0.6, sr, &s), sr, 0.05, 0.4);
        }
        char what[96];
        std::snprintf (what, sizeof (what), "TOM 1 %.0f Hz > TOM 2 %.0f Hz > TOM 3 %.0f Hz", f[0], f[1], f[2]);
        check (f[0] > f[1] && f[1] > f[2], what);
    }

    std::printf ("\nControls\n");
    {
        ModuleSettings a; defaultSettings (kTom2, a); a.program = kProgKnobs;
        ModuleSettings b = a;
        a.prog[kProgKnobs][kDecay] = 0.2f; b.prog[kProgKnobs][kDecay] = 0.9f;
        check (ringTime (strike (kTom2, 1.0f, 4.0, sr, &b), sr, 0.01) > 2.0 * ringTime (strike (kTom2, 1.0f, 4.0, sr, &a), sr, 0.01),
               "DECAY lengthens the sound");
        ModuleSettings p; defaultSettings (kKick, p); p.program = kProgKnobs;
        p.prog[kProgKnobs][kBend] = 0.0f; p.prog[kProgKnobs][kNoise] = 0.0f; p.prog[kProgKnobs][kClick] = 0.0f;
        ModuleSettings q = p; q.pitch = 0.9f;
        check (freqAt (strike (kKick, 1.0f, 0.5, sr, &q), sr, 0.05, 0.3) > 1.5 * freqAt (strike (kKick, 1.0f, 0.5, sr, &p), sr, 0.05, 0.3),
               "PITCH trimmer raises the pitch");
        ModuleSettings lo = p, hi = p; lo.vol = 0.3f; hi.vol = 0.9f;
        check (peakOf (strike (kKick, 1.0f, 0.5, sr, &hi)) > 3.0 * peakOf (strike (kKick, 1.0f, 0.5, sr, &lo)), "VOL sets the level");
        check (peakOf (strike (kKick, 1.0f, 0.5, sr, &p)) > 1.8 * peakOf (strike (kKick, 0.2f, 0.5, sr, &p)), "a harder hit is louder");
        ModuleSettings sl = p, sh = p; sl.sens = 0.1f; sh.sens = 1.0f;
        check (peakOf (strike (kKick, 0.4f, 0.5, sr, &sh)) > 1.3 * peakOf (strike (kKick, 0.4f, 0.5, sr, &sl)), "SENS: the same hit plays louder");
        ModuleSettings c0 = p, c1 = p; c1.prog[kProgKnobs][kClick] = 1.0f;
        check (peakOf (strike (kKick, 1.0f, 0.5, sr, &c1), 0, 200) > 1.3 * peakOf (strike (kKick, 1.0f, 0.5, sr, &c0), 0, 200),
               "CLICK DRUM adds an attack transient");
        // programs: 4 different sounds
        ModuleSettings pr; defaultSettings (kSnareCh, pr);
        double r[4];
        for (int k = 0; k < 4; ++k) { pr.program = k; r[k] = ringTime (strike (kSnareCh, 1.0f, 3.0, sr, &pr), sr, 0.01); }
        check (std::fabs (r[2] - r[3]) > 0.05 && std::fabs (r[0] - r[2]) > 0.02, "the four program buttons choose different settings");
        // factory program ignores the knobs
        ModuleSettings f1; defaultSettings (kSnareCh, f1); f1.program = kProgFactory;
        ModuleSettings f2 = f1; f2.prog[kProgKnobs][kDecay] = 0.0f; f2.prog[kProgFactory][kDecay] = 0.0f;
        const std::vector<float> x1 = strike (kSnareCh, 1.0f, 0.5, sr, &f1), x2 = strike (kSnareCh, 1.0f, 0.5, sr, &f2);
        bool same = true;
        for (size_t i = 0; i < x1.size(); ++i) if (x1[i] != x2[i]) same = false;
        check (same, "factory (1) plays the internal trimmers, whatever the knobs say");
    }

    std::printf ("\nDigital modules (the article's looping EPROM)\n");
    {
        ModuleSettings s; defaultSettings (kCymbalCh, s); s.program = kProgKnobs;
        s.prog[kProgKnobs][kDecay] = 1.0f; s.prog[kProgKnobs][kBend] = 0.0f;
        const std::vector<float> m = strike (kCymbalCh, 1.0f, 7.0, sr, &s);
        char what[96];
        std::snprintf (what, sizeof (what), "CYMBAL long decay: %.1f s to -40 dB", ringTime (m, sr, 0.01));
        check (ringTime (m, sr, 0.01) > 2.5, what);
        // the loop runs all the time: two hits a while apart start at different points of the wave
        Rack rack; rack.setSampleRate (sr);
        std::vector<float> L (4000), R (4000), a (4000), b (4000);
        rack.hit (kCymbalCh, 1.0f); rack.render (&L[0], &R[0], 4000); a = L;
        std::vector<float> gap (12345), g2 (12345);
        rack.render (&gap[0], &g2[0], 12345);
        rack.hit (kCymbalCh, 1.0f); rack.render (&L[0], &R[0], 4000); b = L;
        double d = 0.0;
        for (int i = 0; i < 4000; ++i) d += std::fabs (a[i] - b[i]);
        check (d > 1.0, "the counters are not reset by a hit (free-running loop)");
        // sweep up / down
        ModuleSettings u = s; u.prog[kProgKnobs][kBend] = 1.0f; u.prog[kProgKnobs][kNoise] = 0.0f; u.sweepUp = true;
        ModuleSettings dn = u; dn.sweepUp = false;
        const std::vector<float> mu = strike (kCymbalCh, 1.0f, 2.0, sr, &u), md = strike (kCymbalCh, 1.0f, 2.0, sr, &dn);
        double cu0 = 0, cu1 = 0, cd0 = 0, cd1 = 0;          // zero-crossing density early and late
        for (size_t i = 1; i < 8000; ++i) { cu0 += (mu[i] >= 0) != (mu[i - 1] >= 0); cd0 += (md[i] >= 0) != (md[i - 1] >= 0); }
        for (size_t i = 40001; i < 48000; ++i) { cu1 += (mu[i] >= 0) != (mu[i - 1] >= 0); cd1 += (md[i] >= 0) != (md[i - 1] >= 0); }
        // (the VCF closing lowers both; the sweep shows as up starting lower and ending higher than down)
        std::snprintf (what, sizeof (what), "SWEEP: up %.0f -> %.0f, down %.0f -> %.0f crossings", cu0, cu1, cd0, cd1);
        check (cu0 < cd0 && cu1 > cd1 * 1.1 && cu1 / cu0 > 1.3 * cd1 / cd0, what);
        // closed hi hat is short, open is long; pedal chokes an open hat
        const double tClosed = ringTime (strike (kHiHatCh, 1.0f, 3.0, sr, 0, true), sr, 0.01);
        const double tOpen = ringTime (strike (kHiHatCh, 1.0f, 3.0, sr, 0, false), sr, 0.01);
        std::snprintf (what, sizeof (what), "HI HAT closed %.0f ms, open %.0f ms", tClosed * 1000.0, tOpen * 1000.0);
        check (tClosed < 0.25 && tOpen > 2.0 * tClosed, what);
        Rack hr; hr.setSampleRate (sr);
        std::vector<float> hl (44100), hrr (44100);
        hr.hit (kHiHatCh, 1.0f, false);
        hr.render (&hl[0], &hrr[0], 4410);
        hr.midiNote (44, 100);       // pedal
        hr.render (&hl[4410], &hrr[4410], 44100 - 4410);
        check (peakOf (hl, 22050) < 0.02 * peakOf (hl, 0, 4410) + 1e-6, "the pedal (note 44) chokes an open hat");
    }

    std::printf ("\nMIDI note map (General MIDI drums)\n");
    {
        int ch; bool cl, pd;
        bool ok = Rack::noteToModule (36, ch, cl, pd) && ch == kKick;
        ok = ok && Rack::noteToModule (38, ch, cl, pd) && ch == kSnareCh;
        ok = ok && Rack::noteToModule (42, ch, cl, pd) && ch == kHiHatCh && cl;
        ok = ok && Rack::noteToModule (46, ch, cl, pd) && ch == kHiHatCh && ! cl;
        ok = ok && Rack::noteToModule (48, ch, cl, pd) && ch == kTom1;
        ok = ok && Rack::noteToModule (45, ch, cl, pd) && ch == kTom2;
        ok = ok && Rack::noteToModule (41, ch, cl, pd) && ch == kTom3;
        ok = ok && Rack::noteToModule (49, ch, cl, pd) && ch == kCymbalCh;
        ok = ok && ! Rack::noteToModule (60, ch, cl, pd);
        check (ok, "36 kick, 38 snare, 42/46 hats, 48/45/41 toms, 49 cymbal, others ignored");
        bool round = true;
        for (int c = 0; c < kNumModules; ++c)
            round = round && Rack::noteToModule (Rack::moduleNote (c), ch, cl, pd) && ch == c;
        check (round, "export notes map back to the same modules");
    }

    std::printf ("\nStereo, sample rates, stability\n");
    {
        Rack rack; rack.setSampleRate (sr);
        rack.hit (kTom1, 1.0f);
        std::vector<float> L (20000), R (20000);
        rack.render (&L[0], &R[0], 20000);
        check (peakOf (L) > 1.3 * peakOf (R), "TOM 1 sits left of centre (PAN trimmer)");
        const double rates[5] = { 8000.0, 22050.0, 48000.0, 96000.0, 192000.0 };
        bool ok = true;
        for (int k = 0; k < 5; ++k)
            for (int ch = 0; ch < kNumModules; ++ch)
            {
                const std::vector<float> m = strike (ch, 1.0f, 1.0, rates[k]);
                if (! finiteAll (m) || peakOf (m) < 0.05) ok = false;
            }
        check (ok, "every module at 8, 22.05, 48, 96 and 192 kHz");
        // random settings and hits
        unsigned r = 7;
        bool ok2 = true;
        Rack z; z.setSampleRate (44100.0);
        std::vector<float> zl (512), zr (512);
        for (int it = 0; it < 4000; ++it)
        {
            r = r * 1664525u + 1013904223u;
            const int ch = (r >> 8) % kNumModules;
            ModuleSettings& s = z.settings (ch);
            for (int p = 1; p < 4; ++p) for (int k = 0; k < kNumKnobs; ++k) { r = r * 1664525u + 1013904223u; s.prog[p][k] = (r >> 8) / 16777216.0f; }
            r = r * 1664525u + 1013904223u; s.program = (r >> 8) % 4;
            r = r * 1664525u + 1013904223u; s.pitch = (r >> 8) / 16777216.0f;
            r = r * 1664525u + 1013904223u; s.sweepUp = (r >> 9) & 1;
            r = r * 1664525u + 1013904223u; z.hit (ch, (r >> 8) / 16777216.0f, (r & 1) != 0);
            z.render (&zl[0], &zr[0], 1 + (int) ((r >> 4) % 512));
            if (! finiteAll (zl) || ! finiteAll (zr)) ok2 = false;
        }
        check (ok2, "4000 random settings and hits stay finite");
        // CPU
        Rack cpu; cpu.setSampleRate (44100.0);
        std::vector<float> cl (44100), cr (44100);
        const std::clock_t t0 = std::clock();
        for (int sec = 0; sec < 5; ++sec)
        {
            for (int ch = 0; ch < kNumModules; ++ch) cpu.hit (ch, 1.0f);
            cpu.render (&cl[0], &cr[0], 44100);
        }
        const double used = (double) (std::clock() - t0) / CLOCKS_PER_SEC / 5.0;
        char what[96];
        std::snprintf (what, sizeof (what), "all seven modules ringing: %.1f%% of one core", used * 100.0);
        check (used < 0.25, what);
    }

    std::printf ("\nDemo renders\n");
    {
        // every module: factory, then soft / medium / hard
        Rack rack; rack.setSampleRate (sr);
        std::vector<float> L, R;
        for (int ch = 0; ch < kNumModules; ++ch)
        {
            const float vels[4] = { 1.0f, 0.3f, 0.6f, 1.0f };
            for (int h = 0; h < 4; ++h)
            {
                rack.hit (ch, vels[h], false);
                const int n = (int) ((isDigital (ch) ? 1.6 : 0.7) * sr);
                std::vector<float> l (n), r (n);
                rack.render (&l[0], &r[0], n);
                L.insert (L.end(), l.begin(), l.end());
                R.insert (R.end(), r.begin(), r.end());
            }
        }
        writeWav (dir + "/sdsv_modules.wav", L, R, (int) sr);

        // a groove at 112 bpm, with a tom fill and a cymbal sweep
        Rack g; g.setSampleRate (sr);
        g.settings (kCymbalCh).program = kProgKnobs;
        g.settings (kCymbalCh).prog[kProgKnobs][kBend] = 0.8f;
        g.settings (kCymbalCh).sweepUp = true;
        const double step = 60.0 / 112.0 / 4.0;
        const char* K = "x.....x...x.....x.....x...x..x..";
        const char* S = "....x.......x.......x.......x...";
        const char* H = "x.x.x.x.x.x.x.xox.x.x.x.x.x.x.x.";
        const int steps = 96;
        L.assign ((size_t) ((steps * step + 4.0) * sr), 0.0f);
        R = L;
        for (int i = 0; i < steps; ++i)
        {
            const int j = i % 32;
            const size_t at = (size_t) (i * step * sr);
            if (i < 88)
            {
                if (K[j] == 'x') g.hit (kKick, 1.0f);
                if (S[j] == 'x') g.hit (kSnareCh, 0.9f);
                if (H[j] == 'x') g.hit (kHiHatCh, (j % 4) ? 0.45f : 0.75f, true);
                if (H[j] == 'o') g.hit (kHiHatCh, 0.75f, false);
            }
            if (i >= 88) g.hit (kTom1 + (i - 88) / 3 % 3, 1.0f);
            if (i == 0 || i == 64) g.hit (kCymbalCh, 0.9f);
            size_t len = (size_t) (step * sr);
            if (i == steps - 1) { g.hit (kCymbalCh, 1.0f); g.hit (kKick, 1.0f); len = L.size() - at; }
            g.render (&L[at], &R[at], (int) std::min (len, L.size() - at));
        }
        writeWav (dir + "/sdsv_groove.wav", L, R, (int) sr);
    }

    std::printf ("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL DSP CHECKS PASSED", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
