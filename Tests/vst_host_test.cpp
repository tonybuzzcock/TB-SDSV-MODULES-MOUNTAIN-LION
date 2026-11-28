// vst_host_test.cpp
// A minimal VST 2.4 host that loads the built TB SDSV Modules binary through its
// real entry point and checks it the way Blue Cat PatchWork / Pro Tools would use it.
//   Linux:  ./vst_host_test ./TBSDSVModules.so
//   macOS:  ./vst_host_test "TB SDSV Modules.vst/Contents/MacOS/TBSDSVModules"

#include "../Source/VST2/vst2_abi.h"
#include "../Source/VST2/Params.h"
#include "../Source/DSP/SDSV.h"

#include <dlfcn.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>

using namespace tbsdsv;

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (! ok) ++failures;
}

static int automateCalls = 0, wantMidi = 0;
static VstIntPtr VST_CALL hostCallback (AEffect*, VstInt32 opcode, VstInt32, VstIntPtr, void*, float)
{
    switch (opcode)
    {
        case audioMasterVersion:   return 2400;
        case audioMasterAutomate:  ++automateCalls; return 0;
        case audioMasterWantMidi:  ++wantMidi; return 1;
        default:                   return 0;
    }
}

typedef AEffect* (*EntryProc) (audioMasterCallback);

static VstIntPtr call (AEffect* e, VstInt32 op, VstInt32 idx = 0, VstIntPtr val = 0, void* ptr = 0, float opt = 0.0f)
{
    return e->dispatcher (e, op, idx, val, ptr, opt);
}

struct Midi
{
    VstMidiEvent ev[64];
    struct { VstInt32 numEvents; VstIntPtr reserved; VstEvent* events[64]; } list;
    int n;
    Midi() : n (0) { std::memset (ev, 0, sizeof (ev)); list.numEvents = 0; list.reserved = 0; }
    void add (int delta, int st, int d1, int d2)
    {
        if (n >= 64) return;
        VstMidiEvent& m = ev[n];
        m.type = kVstMidiType; m.byteSize = sizeof (VstMidiEvent); m.deltaFrames = delta;
        m.midiData[0] = (char) st; m.midiData[1] = (char) d1; m.midiData[2] = (char) d2;
        list.events[n] = (VstEvent*) &ev[n];
        ++n;
    }
    void send (AEffect* e) { list.numEvents = n; call (e, effProcessEvents, 0, 0, &list); n = 0; }
};

static bool finite (const std::vector<float>& x, float lim = 4.0f)
{
    for (size_t i = 0; i < x.size(); ++i) if (! (x[i] == x[i]) || std::fabs (x[i]) > lim) return false;
    return true;
}
static double peak (const std::vector<float>& x, size_t from = 0, size_t to = (size_t) -1)
{
    double p = 0.0;
    to = std::min (to, x.size());
    for (size_t i = from; i < to; ++i) p = std::max (p, (double) std::fabs (x[i]));
    return p;
}
static void reset (AEffect* e, float sr = 44100.0f)
{
    call (e, effMainsChanged, 0, 0);
    call (e, effSetSampleRate, 0, 0, 0, sr);
    call (e, effMainsChanged, 0, 1);
}
// One note at offset 'delta' of the first block, then 'frames' rendered
static void hit (AEffect* e, std::vector<float>& L, std::vector<float>& R, int frames, int block, int delta, int key, int vel)
{
    L.assign (frames, 0.0f);
    R.assign (frames, 0.0f);
    for (int pos = 0; pos < frames; pos += block)
    {
        const int n = std::min (block, frames - pos);
        if (pos <= delta && delta < pos + n)
        {
            Midi m;
            m.add (delta - pos, 0x99, key, vel);
            m.send (e);
        }
        float* out[2] = { &L[pos], &R[pos] };
        e->processReplacing (e, 0, out, n);
    }
}
static size_t onsetOf (const std::vector<float>& x)
{
    for (size_t i = 0; i < x.size(); ++i) if (std::fabs (x[i]) > 1e-4f) return i;
    return x.size();
}

int main (int argc, char** argv)
{
    if (argc < 2) { std::printf ("usage: %s <plugin binary>\n", argv[0]); return 2; }
    setenv ("TBSDSV_PRESET_FILE", "/tmp/tbsdsv_host_test_presets.txt", 1);
    std::printf ("Loading %s\n", argv[1]);
    void* lib = dlopen (argv[1], RTLD_NOW | RTLD_LOCAL);
    if (! lib) { std::printf ("dlopen failed: %s\n", dlerror()); return 1; }
    EntryProc entry = (EntryProc) dlsym (lib, "VSTPluginMain");
    check (entry != 0, "exports VSTPluginMain");
#if defined(__APPLE__)
    check (dlsym (lib, "main_macho") != 0, "exports main_macho (older Mac hosts)");
#endif
    if (! entry) return 1;
    AEffect* e = entry (hostCallback);
    check (e != 0, "entry point returns an effect");
    if (! e) return 1;

    std::printf ("\nIdentity\n");
    call (e, effOpen);
    check (e->magic == kEffectMagic, "magic");
    check ((e->flags & effFlagsIsSynth) != 0, "is an instrument");
    check (e->numInputs == 0 && e->numOutputs == 2, "no inputs, stereo out");
    check (e->numParams == kNumParams && kNumParams == 168, "168 parameters (24 per module)");
    check (e->initialDelay == 0, "no latency");
    char buf[256] = { 0 };
    call (e, effGetEffectName, 0, 0, buf);
    check (std::strcmp (buf, "TB SDSV Modules") == 0, "name 'TB SDSV Modules'");
    check (call (e, effGetPlugCategory) == kPlugCategSynth, "category: synth");
    check (call (e, effCanDo, 0, 0, (void*) "receiveVstMidiEvent") == 1, "receives MIDI");
    check (wantMidi > 0, "asks the host for MIDI");
    check (e->uniqueID == VST_FOURCC ('T', 'B', 's', 'V'), "unique ID TBsV");

    std::printf ("\nParameters\n");
    {
        bool namesOk = true, uniq = true, defsOk = true, dispOk = true;
        std::vector<std::string> seen;
        for (int i = 0; i < kNumParams; ++i)
        {
            char name[64] = { 0 }, disp[64] = { 0 };
            call (e, effGetParamName, i, 0, name);
            if (std::strlen (name) == 0 || std::strlen (name) > 8) namesOk = false;
            for (size_t k = 0; k < seen.size(); ++k) if (seen[k] == name) uniq = false;
            seen.push_back (name);
            if (e->getParameter (e, i) != defaultValue (i)) defsOk = false;
            call (e, effGetParamDisplay, i, 0, disp);
            if (std::strlen (disp) == 0 || std::strlen (disp) > 8) dispOk = false;
        }
        check (namesOk, "every name 1-8 characters");
        check (uniq, "names are unique");
        check (defsOk, "defaults as on the panel (factory program 1)");
        check (dispOk, "every display 1-8 characters");
        char n0[16], nT[16];
        call (e, effGetParamName, paramIndex (sdsv::kTom2, kLTrim4 + sdsv::kNoiseTone), 0, n0);
        call (e, effGetParamName, paramIndex (sdsv::kCymbalCh, kLSweep), 0, nT);
        std::printf ("    e.g. '%s', '%s'\n", n0, nT);
        const int p = paramIndex (sdsv::kKick, kLKnob0 + sdsv::kDecay);
        e->setParameter (e, p, 7.0f);
        check (e->getParameter (e, p) == 1.0f, "values clamped to 0..1");
        e->setParameter (e, p, std::sqrt (-1.0f));
        check (e->getParameter (e, p) == 1.0f, "NaN ignored");
        e->setParameter (e, p, defaultValue (p));
    }

    std::printf ("\nMIDI drum map reaches the right module\n");
    reset (e);
    {
        // Each GM note against the module rendered on its own (only that module up)
        const int notes[7] = { 36, 38, 42, 48, 45, 41, 49 };
        bool ok = true;
        for (int m = 0; m < 7; ++m)
        {
            for (int c = 0; c < 7; ++c) e->setParameter (e, paramIndex (c, kLVol), c == m ? 0.75f : 0.0f);
            std::vector<float> L, R;
            reset (e);
            hit (e, L, R, 22050, 512, 100, notes[m], 120);
            if (peak (L) + peak (R) < 0.05) ok = false;
            // with this module's VOL down, the note is silent
            e->setParameter (e, paramIndex (m, kLVol), 0.0f);
            reset (e);
            hit (e, L, R, 22050, 512, 100, notes[m], 120);
            if (peak (L) + peak (R) > 1e-6) ok = false;
        }
        for (int c = 0; c < 7; ++c) e->setParameter (e, paramIndex (c, kLVol), defaultValue (paramIndex (c, kLVol)));
        check (ok, "36 KICK, 38 SNARE, 42 HI HAT, 48 TOM 1, 45 TOM 2, 41 TOM 3, 49 CYMBAL");
        std::vector<float> L, R;
        reset (e);
        hit (e, L, R, 8192, 512, 100, 60, 120);
        check (peak (L) + peak (R) < 1e-6, "notes off the drum map are ignored");
    }

    std::printf ("\nTiming, velocity, matches the DSP core\n");
    {
        std::vector<float> L, R;
        reset (e);
        hit (e, L, R, 8192, 512, 777, 36, 127);
        check (onsetOf (L) == 777, "a note sounds at its exact sample offset");
        const double loud = peak (L);
        reset (e);
        hit (e, L, R, 8192, 512, 777, 36, 30);
        check (peak (L) < 0.7 * loud, "velocity: a soft note is quieter");

        // sample-for-sample against the Rack with the same settings
        reset (e);
        hit (e, L, R, 30000, 333, 0, 45, 100);
        sdsv::Rack rack;
        rack.setSampleRate (44100.0);
        for (int i = 0; i < kNumParams; ++i) applyToSettings (i, e->getParameter (e, i), rack.settings (paramModule (i)));
        rack.midiNote (45, 100);
        std::vector<float> l2 (30000), r2 (30000);
        rack.render (&l2[0], &r2[0], 30000);
        double d = 0.0;
        for (int i = 0; i < 30000; ++i) d = std::max (d, (double) std::fabs (L[i] - l2[i]) + std::fabs (R[i] - r2[i]));
        check (d < 1e-5, "plugin output matches the DSP core sample for sample");
        reset (e);
        hit (e, L, R, 20000, 512, 0, 48, 120);
        check (peak (L) > 1.3 * peak (R), "TOM 1 sits left, placed by its PAN trimmer");
    }

    std::printf ("\nBlocks, rates, accumulate, silence\n");
    {
        bool ok = true;
        const int blocks[5] = { 1, 17, 64, 1000, 4096 };
        for (int b = 0; b < 5; ++b)
        {
            std::vector<float> L, R;
            reset (e);
            hit (e, L, R, 20000, blocks[b], 50, 38, 110);
            if (! finite (L) || peak (L) < 0.05) ok = false;
        }
        check (ok, "odd block sizes");
        const float rates[4] = { 22050.0f, 48000.0f, 96000.0f, 192000.0f };
        ok = true;
        for (int k = 0; k < 4; ++k)
        {
            std::vector<float> L, R;
            reset (e, rates[k]);
            hit (e, L, R, 40000, 512, 50, 49, 110);
            if (! finite (L) || peak (L) < 0.02) ok = false;
        }
        check (ok, "22.05, 48, 96 and 192 kHz");
        reset (e);
        std::vector<float> L (1024, 0.25f), R (1024, 0.25f);
        float* out[2] = { &L[0], &R[0] };
        e->process (e, 0, out, 1024);
        check (std::fabs (L[500] - 0.25f) < 1e-6f, "processAccumulate adds to the output");
        Midi m;
        for (int i = 0; i < 7; ++i) m.add (i * 10, 0x90, 36 + i * 2, 127);
        m.send (e);
        std::vector<float> a (44100 * 7), b (44100 * 7);
        for (int pos = 0; pos < 44100 * 7; pos += 512)
        {
            float* o[2] = { &a[pos], &b[pos] };
            e->processReplacing (e, 0, o, std::min (512, 44100 * 7 - pos));
        }
        check (finite (a) && peak (a, 44100 * 6) < 1e-4, "silence settles after the longest decay");
    }

    std::printf ("\nAutomation of every parameter while playing\n");
    {
        reset (e);
        bool ok = true;
        unsigned r = 99;
        std::vector<float> L (256), R (256);
        for (int blk = 0; blk < 600; ++blk)
        {
            for (int k = 0; k < 6; ++k)
            {
                r = r * 1664525u + 1013904223u;
                e->setParameter (e, (int) ((r >> 8) % kNumParams), (r >> 4) / 268435456.0f);
            }
            if (blk % 3 == 0) { Midi m; r = r * 1664525u + 1013904223u; m.add ((r >> 8) % 256, 0x90, 35 + (r >> 4) % 25, 1 + (r >> 12) % 127); m.send (e); }
            float* o[2] = { &L[0], &R[0] };
            e->processReplacing (e, 0, o, 256);
            if (! finite (L, 6.0f) || ! finite (R, 6.0f)) ok = false;
        }
        check (ok, "random automation and notes stay finite");
        for (int i = 0; i < kNumParams; ++i) e->setParameter (e, i, defaultValue (i));
    }

    call (e, effMainsChanged, 0, 0);
    call (e, effClose);
    dlclose (lib);
    std::printf ("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL HOST CHECKS PASSED", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
