// SDSV.cpp
#include "SDSV.h"

#include <cmath>
#include <cstring>

namespace sdsv
{

namespace
{
const ModuleType kTypes[kNumModules] = { kBass, kSnare, kHiHat, kTom, kTom, kTom, kCymbal };
const char* const kNames[kNumModules] = { "KICK", "SNARE", "HI HAT", "TOM 1", "TOM 2", "TOM 3", "CYMBAL" };

// Stock pitch of each module's internal trimmer: VCO Hz for the analogue
// modules, the loop's 555 clock scale for the digital ones (1 = 40 kHz).
const double kBaseHz[kNumModules] = { 58.0, 185.0, 1.0, 215.0, 160.0, 118.0, 0.72 };

// Stereo image trimmers, as set up in the rack (toms spread left to right)
const float kPan[kNumModules] = { 0.5f, 0.5f, 0.62f, 0.32f, 0.5f, 0.68f, 0.4f };

// Factory program (the internal trimmers):  noise  tone   bend   decay  ntone  click
const float kFactory[kNumModules][kNumKnobs] = {
    { 0.10f, 0.95f, 0.45f, 0.62f, 0.25f, 0.55f },    // KICK: the deep SDS-V "doom"
    { 0.70f, 0.60f, 0.30f, 0.55f, 0.70f, 0.45f },    // SNARE
    { 0.45f, 0.85f, 0.00f, 0.68f, 0.85f, 0.20f },    // HI HAT (digital)
    { 0.15f, 0.90f, 0.60f, 0.68f, 0.40f, 0.50f },    // TOM 1
    { 0.15f, 0.90f, 0.60f, 0.71f, 0.40f, 0.50f },    // TOM 2
    { 0.15f, 0.90f, 0.60f, 0.74f, 0.40f, 0.50f },    // TOM 3
    { 0.40f, 0.85f, 0.35f, 0.75f, 0.80f, 0.15f }     // CYMBAL (digital)
};

// Decay ranges (seconds to -60 dB) per module type
void decayRange (ModuleType t, double& lo, double& hi)
{
    switch (t)
    {
        case kBass:   lo = 0.10; hi = 2.0; break;
        case kSnare:  lo = 0.06; hi = 1.2; break;
        case kTom:    lo = 0.08; hi = 2.5; break;
        case kHiHat:  lo = 0.03; hi = 2.0; break;
        default:      lo = 0.10; hi = 5.0; break;    // cymbal: up to ~5 s, as on the SDS-V
    }
}

inline float clamp01 (float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }
inline int clampCh (int c) { return c < 0 ? 0 : (c >= kNumModules ? kNumModules - 1 : c); }

// per-sample multiplier that falls to 1/1000 (-60 dB) in `seconds`
inline float fallMul (double seconds, double sr)
{
    if (seconds < 1.0e-4) seconds = 1.0e-4;
    return (float) std::exp (std::log (0.001) / (seconds * sr));
}

// Stable (topology-preserving) state-variable filter step
inline void svf (float x, float g, float R, float& s1, float& s2, float& lp, float& bp, float& hp)
{
    hp = (x - (2.0f * R + g) * s1 - s2) / (1.0f + 2.0f * R * g + g * g);
    bp = g * hp + s1; s1 = g * hp + bp;
    lp = g * bp + s2; s2 = g * bp + lp;
}
inline float svfG (double fc, double sr)
{
    double r = fc / sr;
    if (r > 0.45) r = 0.45;                 // every filter stays below 0.45 fs
    if (r < 1.0e-5) r = 1.0e-5;
    return (float) std::tan (M_PI * r);
}

// ---- the digital modules' EPROM ---------------------------------------------
// 4096 bytes (a 2732), 8-bit signed. Built to the article's description: a short
// slice of a "recorded" metallic cymbal (inharmonic square partials plus bright
// noise, high-passed), read forward then backward so the loop joins smoothly.
enum { kRomSize = 4096 };
signed char gRom[kRomSize];
bool gRomBuilt = false;

void buildRom()
{
    if (gRomBuilt) return;
    static float t[kRomSize];
    const double fr[8] = { 1.000, 1.483, 1.932, 2.546, 2.630, 3.897, 5.113, 6.708 };
    const double base = 31.0;                       // cycles of the lowest partial across the table
    unsigned int r = 1234567u;
    float lp = 0.0f, hpPrev = 0.0f, hp = 0.0f, pk = 1.0e-6f;
    for (int i = 0; i < kRomSize; ++i)
    {
        double x = 0.0;
        for (int k = 0; k < 8; ++k)
        {
            const double ph = std::fmod (base * fr[k] * i / kRomSize + 0.13 * k, 1.0);
            x += (ph < 0.5 ? 1.0 : -1.0) / (1.0 + 0.35 * k);
        }
        r = r * 1664525u + 1013904223u;
        const float n = (float) ((r >> 9) & 0xFFFF) / 32768.0f - 1.0f;
        lp += 0.55f * (n - lp);
        const float v = (float) (x * 0.22) + 0.55f * (n - lp);
        hp = 0.97f * (hp + v - hpPrev);
        hpPrev = v;
        t[i] = hp;
        const float a = hp < 0.0f ? -hp : hp;
        if (a > pk) pk = a;
    }
    for (int i = 0; i < kRomSize; ++i)
    {
        const float qf = 127.0f * t[i] / pk;
        const long q = (long) (qf < 0.0f ? qf - 0.5f : qf + 0.5f);
        gRom[i] = (signed char) (q > 127 ? 127 : (q < -127 ? -127 : q));
    }
    gRomBuilt = true;
}
} // namespace

ModuleType moduleType (int ch) { return kTypes[clampCh (ch)]; }
const char* moduleName (int ch) { return kNames[clampCh (ch)]; }
const float* factoryProgram (int ch) { return kFactory[clampCh (ch)]; }

void defaultSettings (int ch, ModuleSettings& s)
{
    const int c = clampCh (ch);
    for (int p = 0; p < kNumProgs; ++p)
        for (int i = 0; i < kNumKnobs; ++i) s.prog[p][i] = kFactory[c][i];
    // the two trimmer columns start as useful variations of the factory sound
    s.prog[kProg3][kBend]  = clamp01 (kFactory[c][kBend] + 0.25f);     // more bend
    s.prog[kProg3][kDecay] = clamp01 (kFactory[c][kDecay] + 0.15f);    // longer
    s.prog[kProg4][kNoise] = clamp01 (kFactory[c][kNoise] + 0.25f);    // noisier
    s.prog[kProg4][kDecay] = clamp01 (kFactory[c][kDecay] - 0.15f);    // tighter
    s.program = kProgFactory;
    s.pitch = 0.5f;
    s.pan = kPan[c];
    s.sens = 0.7f;
    s.vol = 0.75f;
    s.sweepUp = false;
}

double decaySeconds (int ch, float v)
{
    double lo, hi;
    decayRange (moduleType (ch), lo, hi);
    return lo * std::pow (hi / lo, (double) clamp01 (v));
}

double pitchHz (int ch, float pitch)
{
    const double f = kBaseHz[clampCh (ch)] * std::pow (2.0, (clamp01 (pitch) - 0.5) * 2.0);   // +-1 octave
    return isDigital (ch) ? 40000.0 * f / kRomSize : f;     // digital: forward loop rate
}

//==============================================================================
Module::Module()
    : ch (0), type (kBass), sr (44100.0), vel (0), amp (0), ampMul (1), bendEnv (0), bendMul (1), bendDepth (0),
      filtEnv (0), filtMul (1), clickEnv (0), clickMul (1), baseHz (100.0), phase (0), romPos (0), romDir (1),
      rng (22222u), n1 (0), n2 (0), f1 (0), f2 (0), clickPrev (0), clickHP (0), dcX (0), dcY (0), lvl (0)
{
    for (int i = 0; i < kNumKnobs; ++i) k[i] = 0.0f;
}

void Module::init (int c, double sampleRate)
{
    ch = clampCh (c);
    type = moduleType (ch);
    sr = sampleRate > 1000.0 ? sampleRate : 44100.0;
    rng = 22222u + 7919u * (unsigned int) ch;
    buildRom();
    reset();
}

void Module::reset()
{
    amp = clickEnv = 0.0f;
    phase = 0.0;
    romPos = 0.0;
    romDir = 1;
    n1 = n2 = f1 = f2 = clickPrev = clickHP = dcX = dcY = lvl = 0.0f;
}

float Module::noise()
{
    rng = rng * 1664525u + 1013904223u;
    return (float) ((rng >> 9) & 0xFFFF) / 32768.0f - 1.0f;
}

void Module::trigger (float velocity, const ModuleSettings& s, bool closed, float semis, float decayScale)
{
    int p = s.program < 0 ? 0 : (s.program > 3 ? 3 : s.program);
    const float* src = p == kProgFactory ? kFactory[ch] : s.prog[p];
    for (int i = 0; i < kNumKnobs; ++i) k[i] = clamp01 (src[i]);

    // SENS: how hard the pad has to be hit. Low = everything plays soft.
    const float sensGain = 0.35f + 1.3f * clamp01 (s.sens);
    vel = clamp01 (clamp01 (velocity) * sensGain);
    const float dyn = 0.15f + 0.85f * vel;
    const bool digital = type == kHiHat || type == kCymbal;

    baseHz = kBaseHz[ch] * std::pow (2.0, (clamp01 (s.pitch) - 0.5) * 2.0 + semis / 12.0);
    double decay = decaySeconds (ch, k[kDecay]);
    if (decayScale < 0.999f) decay *= 0.03 + 0.97 * (decayScale < 0.0f ? 0.0 : decayScale * decayScale);
    if (type == kHiHat && closed)
    {
        const double cl = 0.06 + 0.10 * k[kDecay];
        if (decay > cl) decay = cl;
    }

    // BEND: a harder hit bends further, as the SDS-V feeds pad strength to it
    if (digital)
    {
        bendDepth = k[kBend] * 1.6f * (0.4f + 0.6f * vel);     // octaves of 555 sweep
        bendMul = fallMul (decay * 0.9, sr);
    }
    else
    {
        bendDepth = k[kBend] * 2.2f * (0.35f + 0.65f * vel);   // octaves above the pitch
        bendMul = fallMul (decay * 0.55, sr);
    }
    bendEnv = 1.0f;
    amp = dyn;
    ampMul = fallMul (decay, sr);
    filtEnv = 1.0f;
    filtMul = fallMul (decay * 0.7, sr);
    clickEnv = k[kClick] * (0.3f + 0.7f * vel);
    clickMul = fallMul (0.004, sr);
    if (! digital) phase = 0.25;    // the VCO restarts on the trigger: same attack every hit
    // digital: the loop runs all the time, so the counters are NOT reset
}

void Module::choke()
{
    if (type == kHiHat)
    {
        const float m = fallMul (0.02, sr);
        if (ampMul > m) ampMul = m;
    }
}

void Module::render (float* out, int n, const ModuleSettings& s)
{
    if (! active())
    {
        lvl *= 0.9f;
        return;
    }
    const bool digital = type == kHiHat || type == kCymbal;
    const float toneLvl = k[kTone];
    const float noiseLvl = k[kNoise];
    const float nG = svfG (400.0 * std::pow (30.0, (double) k[kNoiseTone]), sr);    // 400 Hz .. 12 kHz
    const float outVol = clamp01 (s.vol) * clamp01 (s.vol) * 1.4f;
    const bool up = s.sweepUp;
    const double invSr = 1.0 / sr;
    float peak = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        // ---- tone source
        float t;
        if (! digital)
        {
            const double hz = baseHz * std::pow (2.0, (double) (bendDepth * bendEnv));
            phase += hz * invSr;
            if (phase >= 1.0) phase -= std::floor (phase);
            const float tri = (float) (phase < 0.5 ? 4.0 * phase - 1.0 : 3.0 - 4.0 * phase);
            t = 1.5f * tri - 0.5f * tri * tri * tri;            // rounded triangle, near a sine
        }
        else
        {
            const float sweep = up ? bendDepth * (1.0f - bendEnv) : bendDepth * bendEnv;
            const double rate = 40000.0 * baseHz * std::pow (2.0, (double) sweep);
            romPos += romDir * rate * invSr;
            while (romPos >= kRomSize || romPos < 0.0)
            {
                if (romPos >= kRomSize) { romPos = 2.0 * kRomSize - romPos - 1.0e-6; romDir = -1; }
                else { romPos = -romPos; romDir = 1; }
            }
            int ip = (int) romPos;
            if (ip >= kRomSize) ip = kRomSize - 1;
            t = gRom[ip] / 128.0f;                                // 8-bit DAC, held between clocks
        }

        // ---- noise through NOISE TONE
        float nl, nb, nh;
        svf (noise(), nG, 0.6f, n1, n2, nl, nb, nh);
        const float nOut = (type == kSnare || digital) ? 0.45f * nl + 0.9f * nb + 0.2f * nh : 0.8f * nl + 0.5f * nb;
        const float mix = toneLvl * t + noiseLvl * nOut * 1.3f;

        // ---- VCF: opens on the hit, closes with the envelope
        const double fc = digital ? 1500.0 + 15000.0 * filtEnv
                                  : (type == kBass ? 180.0 : 350.0) + 9000.0 * filtEnv * filtEnv * (0.4 + 0.6 * vel);
        float fl, fb, fh;
        svf (mix, svfG (fc, sr), 0.55f, f1, f2, fl, fb, fh);
        float v = digital ? 0.5f * fl + 0.6f * fb + 0.25f * fh : fl;

        // ---- VCA
        v *= amp;

        // ---- CLICK DRUM: a short sharp tick from the pad impact
        const float c = (noise() * 0.35f + 1.0f) * clickEnv;
        const float chp = c - clickPrev;
        clickPrev = c;
        clickHP = 0.6f * clickHP + chp;
        v += 1.6f * clickEnv + 0.8f * clickHP;

        // DC block, output
        const float y = v - dcX + 0.997f * dcY;
        dcX = v;
        dcY = y;
        const float o = y * outVol;
        out[i] += o;
        const float a = o < 0.0f ? -o : o;
        if (a > peak) peak = a;

        amp *= ampMul;
        bendEnv *= bendMul;
        filtEnv *= filtMul;
        clickEnv *= clickMul;
    }
    if (! (dcY == dcY)) { reset(); return; }            // NaN guard
    lvl = peak > lvl * 0.8f ? peak : lvl * 0.8f;
}

//==============================================================================
Rack::Rack() : fs (44100.0)
{
    for (int c = 0; c < kNumModules; ++c)
    {
        defaultSettings (c, set[c]);
        mod[c].init (c, fs);
    }
}

void Rack::setSampleRate (double sr)
{
    fs = (sr > 1000.0 && sr < 1.0e6) ? sr : 44100.0;
    for (int c = 0; c < kNumModules; ++c) mod[c].init (c, fs);
}

void Rack::reset()
{
    for (int c = 0; c < kNumModules; ++c) mod[c].reset();
}

void Rack::hit (int ch, float velocity, bool closed, float semis, float decayScale)
{
    if (ch < 0 || ch >= kNumModules) return;
    mod[ch].trigger (velocity, set[ch], closed, semis, decayScale);
}

void Rack::renderModule (int ch, float* out, int n)
{
    if (ch < 0 || ch >= kNumModules) return;
    mod[ch].render (out, n, set[ch]);
}

void Rack::hatPedal() { mod[kHiHatCh].choke(); }

bool Rack::noteToModule (int note, int& ch, bool& closed, bool& pedal)
{
    closed = false;
    pedal = false;
    switch (note)
    {
        case 35: case 36:                       ch = kKick; return true;
        case 37: case 38: case 39: case 40:     ch = kSnareCh; return true;
        case 42:                                ch = kHiHatCh; closed = true; return true;
        case 44:                                ch = kHiHatCh; closed = true; pedal = true; return true;
        case 46:                                ch = kHiHatCh; return true;
        case 48: case 50:                       ch = kTom1; return true;
        case 45: case 47:                       ch = kTom2; return true;
        case 41: case 43:                       ch = kTom3; return true;
        case 49: case 51: case 52: case 53: case 55: case 57: case 59:
                                                ch = kCymbalCh; return true;
        default:                                return false;
    }
}

int Rack::moduleNote (int ch, bool open)
{
    static const int notes[kNumModules] = { 36, 38, 42, 48, 45, 41, 49 };
    if (ch == kHiHatCh && open) return 46;
    return notes[clampCh (ch)];
}

void Rack::midiNote (int note, int velocity)
{
    if (velocity <= 0) return;
    int ch = 0;
    bool closed = false, pedal = false;
    if (! noteToModule (note, ch, closed, pedal)) return;
    if (pedal) hatPedal();
    hit (ch, velocity / 127.0f, closed);
}

void Rack::render (float* L, float* R, int n, const float* gains, const float* pans)
{
    for (int i = 0; i < n; ++i) { L[i] = 0.0f; R[i] = 0.0f; }
    for (int c = 0; c < kNumModules; ++c)
    {
        const float g = gains ? gains[c] : 1.0f;
        float p = pans ? pans[c] : set[c].pan;
        p = clamp01 (p);
        const double ang = p * 0.5 * M_PI;
        const float gl = (float) (g * std::cos (ang) * 1.41421356);
        const float gr = (float) (g * std::sin (ang) * 1.41421356);
        int done = 0;
        while (done < n)
        {
            const int len = (n - done) < kBlock ? (n - done) : kBlock;
            std::memset (buf, 0, sizeof (float) * (size_t) len);
            mod[c].render (buf, len, set[c]);
            for (int i = 0; i < len; ++i)
            {
                L[done + i] += buf[i] * gl;
                R[done + i] += buf[i] * gr;
            }
            done += len;
        }
    }
}

bool Rack::silent() const
{
    for (int c = 0; c < kNumModules; ++c) if (mod[c].active()) return false;
    return true;
}

} // namespace sdsv
