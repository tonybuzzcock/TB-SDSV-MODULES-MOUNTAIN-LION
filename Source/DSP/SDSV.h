// SDSV.h
// TB SDSV Modules: the Simmons SDS-V drum modules, as a rack of seven, in the
// user's order: KICK, SNARE, HI HAT, TOM 1, TOM 2, TOM 3, CYMBAL (CH1..CH7 on
// the master panel). Shared by the VST instrument and the stand-alone app.
// Plain C++98, <cmath>/<cstring> only, no allocation after construction.
//
// Analogue modules (Kick, Snare, Toms), after the SDS-V front panel: a VCO
// (triangle rounded towards a sine) whose pitch starts high and BENDs down, a
// noise source through a simple filter (NOISE TONE), NOISE and TONE levels, a
// CLICK DRUM transient from the pad impact, a VCF that opens on the hit and
// closes with the envelope, and a VCA with an exponential DECAY. The pitch of
// each module is an internal trimmer on the real unit (PITCH here).
//
// Digital modules (Hi Hat, Cymbal), after the Simmonsmuseum article "SDSV
// cymbal goes SDS7": no triangle oscillator but a 4K x 8 EPROM (2732) holding a
// metallic waveform, read by CD4516 counters clocked by a 555, with a 4013
// flipping the direction so it loops forward/backward. The loop runs all the
// time; it is not started by the trigger, only gated by the VCF and VCA, so
// decays up to about 5 s are possible. The BEND sweeps the 555 clock, up or
// down by the SWEEP switch. The real EPROM data isn't published, so the table
// is built to the article's description (see cymbalRom()).
//
// Each module has four programs, like its four square buttons:
//   1 factory (internal trimmers), 2 the front knobs, 3 and 4 the two trimmer
//   columns on the front (noise, tone, bend, decay, bal, bal).

#ifndef TBSDSV_SDSV_H
#define TBSDSV_SDSV_H

namespace sdsv
{

enum { kNumModules = 7 };
enum ModuleType { kBass = 0, kSnare, kTom, kHiHat, kCymbal };
enum { kKick = 0, kSnareCh = 1, kHiHatCh = 2, kTom1 = 3, kTom2 = 4, kTom3 = 5, kCymbalCh = 6 };

// The six controls of a program (front knobs, or a trimmer column)
enum Knob { kNoise = 0, kTone, kBend, kDecay, kNoiseTone, kClick, kNumKnobs };
enum { kProgFactory = 0, kProgKnobs = 1, kProg3 = 2, kProg4 = 3, kNumProgs = 4 };

ModuleType moduleType (int ch);
const char* moduleName (int ch);          // "KICK", "SNARE", "HI HAT", "TOM 1"...
inline bool isDigital (int ch) { const ModuleType t = moduleType (ch); return t == kHiHat || t == kCymbal; }

struct ModuleSettings
{
    float prog[kNumProgs][kNumKnobs];   // 0..1; [kProgFactory] is fixed (internal trimmers)
    int program;                        // 0..3
    float pitch;                        // internal pitch trimmer 0..1, 0.5 = stock
    float pan;                          // stereo image trimmer 0..1, 0.5 = centre
    float sens;                         // master panel SENS 0..1
    float vol;                          // master panel VOL 0..1
    bool sweepUp;                       // digital modules: SWEEP switch
};

// Factory values for a module (program 1 and the starting knobs and trims)
void defaultSettings (int ch, ModuleSettings& s);
const float* factoryProgram (int ch);     // kNumKnobs values

// Readable values (for readouts)
double decaySeconds (int ch, float v);
double pitchHz (int ch, float pitch);     // analogue: VCO Hz; digital: loop rate in Hz

class Module
{
public:
    Module();
    void init (int ch, double sampleRate);
    void reset();
    // velocity 0..1 (how hard the pad is hit); closed: hi-hat pedal down.
    // semis / decayScale: the drum machine mixer's TUNE and DECAY (0 / 1 = as set)
    void trigger (float velocity, const ModuleSettings& s, bool closed, float semis = 0.0f, float decayScale = 1.0f);
    void choke();                                       // hi-hat pedal closing on a sounding hat
    // Adds the module's mono output into out (n samples)
    void render (float* out, int n, const ModuleSettings& s);
    bool active() const { return amp > 1.0e-5f || clickEnv > 1.0e-5f; }
    float meter() const { return lvl; }                 // 0..~1, for the trigger LED

private:
    int ch;
    ModuleType type;
    double sr;
    float k[kNumKnobs];
    float vel, amp, ampMul, bendEnv, bendMul, bendDepth, filtEnv, filtMul, clickEnv, clickMul;
    double baseHz;
    double phase;
    double romPos;
    int romDir;
    unsigned int rng;
    float n1, n2, f1, f2;           // noise filter and VCF states
    float clickPrev, clickHP, dcX, dcY;
    float lvl;
    float noise();
};

// The rack: seven modules, stereo out with each module's pan.
class Rack
{
public:
    Rack();
    void setSampleRate (double sr);
    double sampleRate() const { return fs; }
    void reset();
    ModuleSettings& settings (int ch) { return set[clampCh (ch)]; }
    const ModuleSettings& settings (int ch) const { return set[clampCh (ch)]; }

    // Strike a module; velocity 0..1. For the hi hat, closed = pedal down.
    // semis / decayScale: extra tuning and a shorter decay (the drum machine's mixer).
    void hit (int ch, float velocity, bool closed = false, float semis = 0.0f, float decayScale = 1.0f);
    void hatPedal();                       // pedal closes: chokes an open hat
    // MIDI note -> module (General MIDI drum map); returns false if unused.
    // closed tells whether a hi-hat note is the closed one; pedal = note 44.
    static bool noteToModule (int note, int& ch, bool& closed, bool& pedal);
    static int moduleNote (int ch, bool open = false);  // for MIDI export
    void midiNote (int note, int velocity);

    // Renders n samples, overwriting L and R. gains (optional): per-module
    // extra gain (the app's mixer), 0 = muted; pans (optional) override pan.
    void render (float* L, float* R, int n, const float* gains = 0, const float* pans = 0);
    // Adds one module's mono output into out (n samples)
    void renderModule (int ch, float* out, int n);
    bool moduleActive (int ch) const { return mod[clampCh (ch)].active(); }
    float meter (int ch) const { return mod[clampCh (ch)].meter(); }
    bool silent() const;

private:
    static int clampCh (int c) { return c < 0 ? 0 : (c >= kNumModules ? kNumModules - 1 : c); }
    double fs;
    ModuleSettings set[kNumModules];
    Module mod[kNumModules];
    enum { kBlock = 256 };
    float buf[kBlock];
};

} // namespace sdsv

#endif
