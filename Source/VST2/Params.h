// Params.h
// Parameter table shared by the VST wrapper, the editor and the preset store.
//
// Seven modules in rack order (KICK, SNARE, HI HAT, TOM 1, TOM 2, TOM 3,
// CYMBAL), 24 parameters each, in the module's front-panel order:
//   PROGRAM (the four square buttons), the six front knobs (program 2),
//   trimmer column 3, trimmer column 4, then PITCH and PAN (the internal
//   trimmers, on the plugin strip), SENS and VOL (the master panel) and SWEEP
//   (Hi Hat and Cymbal only).
// New parameters go on the end, so saved sessions and presets keep working.

#ifndef TBSDSV_PARAMS_H
#define TBSDSV_PARAMS_H

#include "../DSP/SDSV.h"

#include <cstdio>
#include <cstring>

namespace tbsdsv
{

enum Local
{
    kLProg = 0,
    kLKnob0 = 1,          // + sdsv::Knob (front knobs, program 2)
    kLTrim3 = 7,          // + sdsv::Knob (trimmer column 3)
    kLTrim4 = 13,         // + sdsv::Knob (trimmer column 4)
    kLPitch = 19, kLPan, kLSens, kLVol, kLSweep,
    kPerModule
};

const int kNumParams = sdsv::kNumModules * kPerModule;

inline int paramIndex (int ch, int local) { return ch * kPerModule + local; }
inline int paramModule (int index) { return index >= 0 && index < kNumParams ? index / kPerModule : -1; }
inline int paramLocal (int index) { return index >= 0 && index < kNumParams ? index % kPerModule : -1; }

// Short module prefixes for host parameter names (8 characters in all)
const char* const kModShort[sdsv::kNumModules] = { "K", "S", "H", "T1", "T2", "T3", "C" };
const char* const kKnobShort[sdsv::kNumKnobs] = { "Noise", "Tone", "Bend", "Decay", "NTone", "Click" };
const char* const kKnobLong[sdsv::kNumKnobs] = { "NOISE", "TONE", "BEND", "DECAY", "NOISE TONE", "CLICK DRUM" };

inline int progIndex (float v) { const int r = (int) (v * 3.0f + 0.5f); return r < 0 ? 0 : (r > 3 ? 3 : r); }
inline float progValue (int p) { return (float) p / 3.0f; }
inline bool isOn (float v) { return v >= 0.5f; }

// Host name, up to 8 characters
inline void paramName (int index, char* out)
{
    const int ch = paramModule (index), l = paramLocal (index);
    if (ch < 0) { out[0] = 0; return; }
    char suffix[8];
    if (l == kLProg) std::strcpy (suffix, "Prog");
    else if (l < kLTrim3) std::strcpy (suffix, kKnobShort[l - kLKnob0]);
    else if (l < kLPitch)
    {
        const int col = l < kLTrim4 ? 3 : 4;
        const int k = l - (col == 3 ? kLTrim3 : kLTrim4);
        static const char* const tr[sdsv::kNumKnobs] = { "Noi", "Ton", "Bnd", "Dcy", "NTn", "Clk" };
        std::snprintf (suffix, sizeof (suffix), "%d%s", col, tr[k]);
    }
    else
    {
        static const char* const ex[5] = { "Pitch", "Pan", "Sens", "Vol", "Sweep" };
        std::strcpy (suffix, ex[l - kLPitch]);
    }
    char buf[24];
    std::snprintf (buf, sizeof (buf), "%s %s", kModShort[ch], suffix);
    buf[8] = 0;
    std::strcpy (out, buf);
}

// Name in the panel readout ("TOM 2  BEND", "SNARE  TRIM 3 DECAY")
inline void readoutName (int index, char* out, int size)
{
    const int ch = paramModule (index), l = paramLocal (index);
    if (ch < 0) { out[0] = 0; return; }
    const char* m = sdsv::moduleName (ch);
    if (l == kLProg) std::snprintf (out, (size_t) size, "%s  PROGRAM", m);
    else if (l < kLTrim3) std::snprintf (out, (size_t) size, "%s  %s", m, kKnobLong[l - kLKnob0]);
    else if (l < kLPitch)
    {
        const int col = l < kLTrim4 ? 3 : 4;
        const int k = l - (col == 3 ? kLTrim3 : kLTrim4);
        std::snprintf (out, (size_t) size, "%s  TRIM %d %s", m, col, kKnobLong[k]);
    }
    else
    {
        static const char* const ex[5] = { "PITCH", "PAN", "SENS", "VOL", "SWEEP" };
        std::snprintf (out, (size_t) size, "%s  %s", m, ex[l - kLPitch]);
    }
}

inline float defaultValue (int index)
{
    const int ch = paramModule (index), l = paramLocal (index);
    if (ch < 0) return 0.0f;
    sdsv::ModuleSettings s;
    sdsv::defaultSettings (ch, s);
    if (l == kLProg) return progValue (s.program);
    if (l < kLTrim3) return s.prog[sdsv::kProgKnobs][l - kLKnob0];
    if (l < kLTrim4) return s.prog[sdsv::kProg3][l - kLTrim3];
    if (l < kLPitch) return s.prog[sdsv::kProg4][l - kLTrim4];
    switch (l)
    {
        case kLPitch: return s.pitch;
        case kLPan:   return s.pan;
        case kLSens:  return s.sens;
        case kLVol:   return s.vol;
        default:      return s.sweepUp ? 1.0f : 0.0f;
    }
}

// Applies one parameter value to the module's settings
inline void applyToSettings (int index, float v, sdsv::ModuleSettings& s)
{
    const int l = paramLocal (index);
    if (l < 0) return;
    if (l == kLProg) s.program = progIndex (v);
    else if (l < kLTrim3) s.prog[sdsv::kProgKnobs][l - kLKnob0] = v;
    else if (l < kLTrim4) s.prog[sdsv::kProg3][l - kLTrim3] = v;
    else if (l < kLPitch) s.prog[sdsv::kProg4][l - kLTrim4] = v;
    else if (l == kLPitch) s.pitch = v;
    else if (l == kLPan) s.pan = v;
    else if (l == kLSens) s.sens = v;
    else if (l == kLVol) s.vol = v;
    else s.sweepUp = isOn (v);
}

// Display text, up to 8 characters
inline void formatParam (int index, float v, char* out)
{
    char buf[32];
    const int ch = paramModule (index), l = paramLocal (index);
    if (l == kLProg) std::snprintf (buf, sizeof (buf), "%d", progIndex (v) + 1);
    else if (l == kLSweep) std::strcpy (buf, isOn (v) ? "UP" : "DOWN");
    else if (l == kLPan)
    {
        const int p = (int) ((v - 0.5f) * 200.0f + (v >= 0.5f ? 0.5f : -0.5f));
        if (p == 0) std::strcpy (buf, "C");
        else std::snprintf (buf, sizeof (buf), "%s%d", p < 0 ? "L" : "R", p < 0 ? -p : p);
    }
    else if (l == kLPitch)
    {
        const double hz = sdsv::pitchHz (ch, v);
        std::snprintf (buf, sizeof (buf), hz < 99.95 ? "%.1fHz" : "%.0fHz", hz);    // decided on the rounded value
    }
    else if (l == kLKnob0 + sdsv::kDecay || l == kLTrim3 + sdsv::kDecay || l == kLTrim4 + sdsv::kDecay)
    {
        const double s = sdsv::decaySeconds (ch, v);
        if (s < 0.9995) std::snprintf (buf, sizeof (buf), "%.0fms", s * 1000.0);
        else std::snprintf (buf, sizeof (buf), "%.2fs", s);
    }
    else std::snprintf (buf, sizeof (buf), "%.1f", v * 10.0f);
    buf[8] = 0;
    std::strcpy (out, buf);
}

} // namespace tbsdsv

#endif
