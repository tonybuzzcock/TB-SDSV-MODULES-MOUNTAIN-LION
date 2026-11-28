// SDSVVST.cpp
// VST 2.4 instrument wrapper for TB SDSV Modules (the Simmons SDS-V drum modules).
//
// - MIDI in, General MIDI drum map, any channel:
//     KICK 35 36   SNARE 37-40   HI HAT 42 closed, 44 pedal, 46 open
//     TOM 1 48 50   TOM 2 45 47   TOM 3 41 43   CYMBAL 49 51 52 53 55 57 59
//   The velocity is how hard the pad is hit (with each module's SENS), and it
//   drives the bend like a real pad. Note Offs are ignored. Notes play at their
//   exact sample within the block.
// - Parameters: 24 per module in rack order (see Params.h).
// - No audio inputs; stereo out, each module placed by its PAN trimmer.
// - On the Mac, a custom panel (PanelView.mm); elsewhere the host shows
//   generic controls. No latency.
// - Plain C++98; the editor uses only Cocoa APIs present in Mac OS X 10.8.5.

#include "vst2_abi.h"
#include "Params.h"
#include "Editor.h"
#include "Presets.h"
#include "../DSP/SDSV.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#if defined(__SSE__) || defined(__x86_64__) || defined(_M_X64)
  #include <xmmintrin.h>
  #define TBSD_HAVE_SSE 1
#endif

namespace
{

const VstInt32 kUniqueID    = VST_FOURCC ('T', 'B', 's', 'V');
const VstInt32 kVersion     = 1000;       // 1.0.0
const VstInt32 kNumOutputs  = 2;
const char* const kPluginName = "TB SDSV Modules";

using namespace tbsdsv;

void copyString (char* dst, const char* src, size_t maxLen)
{
    std::strncpy (dst, src, maxLen);
    dst[maxLen] = 0;
}

class SDSVVST : public EditorHost
{
public:
    explicit SDSVVST (audioMasterCallback hostCallback)
        : host (hostCallback), sampleRate (44100.0), editor (0), numEvents (0), pendingAudition (0)
    {
        std::memset (&effect, 0, sizeof (effect));
        effect.magic = kEffectMagic;
        effect.dispatcher = &dispatcherProc;
        effect.process = &processAccumulateProc;
        effect.setParameter = &setParameterProc;
        effect.getParameter = &getParameterProc;
        effect.processReplacing = &processReplacingProc;
        effect.processDoubleReplacing = 0;
        effect.numPrograms = 1;
        effect.numParams = kNumParams;
        effect.numInputs = 0;
        effect.numOutputs = kNumOutputs;
        effect.flags = effFlagsCanReplacing | effFlagsIsSynth;
#if defined(__APPLE__)
        effect.flags |= effFlagsHasEditor;
#endif
        effect.initialDelay = 0;
        effect.ioRatio = 1.0f;
        effect.object = this;
        effect.uniqueID = kUniqueID;
        effect.version = kVersion;

        for (int i = 0; i < kNumParams; ++i)
        {
            params[i] = defaultValue (i);
            applyParam (i);
        }
        copyString (programName, "Default", kVstMaxProgNameLen);
        rack.setSampleRate (sampleRate);
    }

    ~SDSVVST()
    {
#if defined(__APPLE__)
        if (editor) editorClose (editor);
#endif
    }

    AEffect* getAEffect() { return &effect; }

    //==========================================================================
    // EditorHost
    float getParam (int index) const { return (index >= 0 && index < kNumParams) ? params[index] : 0.0f; }
    void getParamDisplay (int index, char* text) const
    {
        if (index >= 0 && index < kNumParams) formatParam (index, params[index], text);
        else text[0] = 0;
    }
    void guiBeginEdit (int index) { if (host) host (&effect, audioMasterBeginEdit, index, 0, 0, 0.0f); }
    void guiEndEdit (int index)   { if (host) host (&effect, audioMasterEndEdit, index, 0, 0, 0.0f); }
    void guiSetParam (int index, float value)
    {
        setParameter (index, value);
        if (host && index >= 0 && index < kNumParams)
            host (&effect, audioMasterAutomate, index, 0, 0, params[index]);
    }
    float moduleMeter (int ch) const { return rack.meter (ch); }
    void auditionModule (int ch) { pendingAudition = ch + 1; }

    void refreshPresets() { presets.load(); }
    bool presetExists (int slot) const { return presets.has (slot); }
    bool savePreset (int slot)
    {
        presets.load();                 // keep slots saved by other instances
        presets.put (slot, params);
        return presets.save();
    }
    void presetName (int slot, char* text, int size) const
    {
        if (! text || size <= 0) return;
        const std::string n = presets.name (slot);
        std::strncpy (text, n.c_str(), (size_t) size - 1);
        text[size - 1] = 0;
    }
    bool renamePreset (int slot, const char* name)
    {
        presets.load();
        if (! presets.has (slot)) return false;
        presets.setName (slot, name ? name : "");
        return presets.save();
    }
    bool loadPreset (int slot)
    {
        float v[kNumParams];
        if (! presets.get (slot, v)) return false;
        for (int i = 0; i < kNumParams; ++i)
        {
            guiBeginEdit (i);
            guiSetParam (i, v[i]);
            guiEndEdit (i);
        }
        return true;
    }

private:
    //==========================================================================
    static SDSVVST* self (AEffect* e) { return static_cast<SDSVVST*> (e->object); }

    static VstIntPtr VST_CALL dispatcherProc (AEffect* e, VstInt32 opcode, VstInt32 index,
                                              VstIntPtr value, void* ptr, float opt)
    {
        SDSVVST* p = self (e);
        if (opcode == effClose)
        {
            delete p;
            return 1;
        }
        return p->dispatch (opcode, index, value, ptr, opt);
    }
    static void VST_CALL setParameterProc (AEffect* e, VstInt32 index, float value) { self (e)->setParameter (index, value); }
    static float VST_CALL getParameterProc (AEffect* e, VstInt32 index)
    {
        SDSVVST* p = self (e);
        return (index >= 0 && index < kNumParams) ? p->params[index] : 0.0f;
    }
    static void VST_CALL processReplacingProc (AEffect* e, float** in, float** out, VstInt32 n)  { self (e)->process (in, out, n, false); }
    static void VST_CALL processAccumulateProc (AEffect* e, float** in, float** out, VstInt32 n) { self (e)->process (in, out, n, true); }

    //==========================================================================
    VstIntPtr dispatch (VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt)
    {
        switch (opcode)
        {
            case effOpen:
                if (host) host (&effect, audioMasterWantMidi, 0, 1, 0, 0.0f);
                return 0;
            case effSetProgram:        return 0;
            case effGetProgram:        return 0;
            case effSetProgramName:
                if (ptr) copyString (programName, (const char*) ptr, kVstMaxProgNameLen);
                return 0;
            case effGetProgramName:
                if (ptr) copyString ((char*) ptr, programName, kVstMaxProgNameLen);
                return 0;
            case effGetProgramNameIndexed:
                if (ptr && index == 0) { copyString ((char*) ptr, programName, kVstMaxProgNameLen); return 1; }
                return 0;

            case effGetParamLabel:
                if (ptr) ((char*) ptr)[0] = 0;
                return 0;
            case effGetParamDisplay:
                if (ptr && index >= 0 && index < kNumParams) formatParam (index, params[index], (char*) ptr);
                return 0;
            case effGetParamName:
                if (ptr && index >= 0 && index < kNumParams) paramName (index, (char*) ptr);
                return 0;
            case effCanBeAutomated:
                return (index >= 0 && index < kNumParams) ? 1 : 0;

            case effSetSampleRate:
                if (opt > 0.0f) sampleRate = opt;
                return 0;
            case effSetBlockSize:
                return 0;
            case effMainsChanged:
                if (value)
                {
                    rack.setSampleRate (sampleRate);
                    numEvents = 0;
                    if (host) host (&effect, audioMasterWantMidi, 0, 1, 0, 0.0f);
                }
                return 0;

            case effProcessEvents:
                if (ptr) queueEvents ((const VstEvents*) ptr);
                return 1;

#if defined(__APPLE__)
            case effEditGetRect:
                if (ptr)
                {
                    editRect.top = 0; editRect.left = 0;
                    editRect.bottom = (short) kEditorHeight; editRect.right = (short) kEditorWidth;
                    *(ERect**) ptr = &editRect;
                    return 1;
                }
                return 0;
            case effEditOpen:
                if (editor) { editorClose (editor); editor = 0; }
                if (ptr) editor = editorOpen (ptr, this);
                return editor ? 1 : 0;
            case effEditClose:
                if (editor) { editorClose (editor); editor = 0; }
                return 0;
            case effEditIdle:
                return 0;
#endif
            case effGetPlugCategory:   return kPlugCategSynth;
            case effGetEffectName:
                if (ptr) copyString ((char*) ptr, kPluginName, kVstMaxEffectNameLen);
                return 1;
            case effGetProductString:
                if (ptr) copyString ((char*) ptr, kPluginName, kVstMaxProductStrLen);
                return 1;
            case effGetVendorString:
                if (ptr) copyString ((char*) ptr, "TB", kVstMaxVendorStrLen);
                return 1;
            case effGetVendorVersion:  return kVersion;
            case effGetVstVersion:     return 2400;

            case effCanDo:
                if (ptr)
                {
                    const char* s = (const char*) ptr;
                    if (! std::strcmp (s, "receiveVstEvents") || ! std::strcmp (s, "receiveVstMidiEvent")) return 1;
                    if (! std::strcmp (s, "sendVstEvents") || ! std::strcmp (s, "sendVstMidiEvent")) return -1;
                }
                return 0;

            case effGetTailSize:       return (VstIntPtr) (sampleRate * 5.5);   // longest CYMBAL decay
            case effStartProcess:      return 0;
            case effStopProcess:       return 0;
            default:                   return 0;
        }
    }

    void setParameter (VstInt32 index, float value)
    {
        if (index < 0 || index >= kNumParams) return;
        if (! (value == value)) return;   // NaN guard
        if (value < 0.0f) value = 0.0f;
        if (value > 1.0f) value = 1.0f;
        params[index] = value;
        applyParam (index);
    }

    void applyParam (int index)
    {
        const int ch = paramModule (index);
        if (ch < 0) return;
        applyToSettings (index, params[index], rack.settings (ch));
    }

    //==========================================================================
    // MIDI: Note Ons are kept with their offsets and strike at the right sample
    enum { kMaxEvents = 1024 };
    struct Ev { int delta; int note; int vel; };

    void queueEvents (const VstEvents* ev)
    {
        for (int i = 0; i < ev->numEvents; ++i)
        {
            const VstEvent* e = ev->events[i];
            if (! e || e->type != kVstMidiType || numEvents >= kMaxEvents) continue;
            const VstMidiEvent* m = (const VstMidiEvent*) e;
            const unsigned char st = (unsigned char) m->midiData[0];
            const unsigned char d1 = (unsigned char) m->midiData[1];
            const unsigned char d2 = (unsigned char) m->midiData[2];
            if ((st & 0xF0) != 0x90 || (d2 & 0x7F) == 0) continue;     // Note On, any channel
            Ev& q = events[numEvents++];
            q.delta = m->deltaFrames < 0 ? 0 : m->deltaFrames;
            q.note = d1 & 0x7F;
            q.vel = d2 & 0x7F;
        }
        for (int i = 1; i < numEvents; ++i)
        {
            Ev x = events[i];
            int j = i - 1;
            while (j >= 0 && events[j].delta > x.delta) { events[j + 1] = events[j]; --j; }
            events[j + 1] = x;
        }
    }

    void process (float** in, float** out, VstInt32 n, bool accumulate)
    {
        (void) in;
        if (n <= 0 || ! out) return;
#if TBSD_HAVE_SSE
        const unsigned int oldCsr = _mm_getcsr();
        _mm_setcsr (oldCsr | 0x8040);   // flush denormals to zero
#endif
        const int aud = pendingAudition;
        if (aud > 0)
        {
            pendingAudition = 0;
            rack.hit (aud - 1, 0.85f, false);       // a click on a module's trigger LED
        }
        VstInt32 pos = 0;
        int e = 0;
        while (pos < n)
        {
            while (e < numEvents && events[e].delta <= pos) { rack.midiNote (events[e].note, events[e].vel); ++e; }
            VstInt32 end = n;
            if (e < numEvents && events[e].delta < n) end = events[e].delta;
            if (end > pos + kScratch) end = pos + kScratch;
            const int len = (int) (end - pos);
            rack.render (scrL, scrR, len);
            float* src[2] = { scrL, scrR };
            for (int c = 0; c < kNumOutputs; ++c)
            {
                if (! out[c]) continue;
                if (accumulate) for (int i = 0; i < len; ++i) out[c][pos + i] += src[c][i];
                else std::memcpy (out[c] + pos, src[c], sizeof (float) * (size_t) len);
            }
            pos = end;
        }
        for (; e < numEvents; ++e) rack.midiNote (events[e].note, events[e].vel);
        numEvents = 0;
#if TBSD_HAVE_SSE
        _mm_setcsr (oldCsr);
#endif
    }

    //==========================================================================
    enum { kScratch = 512 };

    AEffect effect;
    audioMasterCallback host;
    double sampleRate;
    float params[kNumParams];
    char programName[kVstMaxProgNameLen + 1];
    sdsv::Rack rack;
    void* editor;
    ERect editRect;
    PresetStore presets;
    Ev events[kMaxEvents];
    int numEvents;
    volatile int pendingAudition;
    float scrL[kScratch], scrR[kScratch];
};

} // namespace

//==============================================================================
VST_EXPORT AEffect* VSTPluginMain (audioMasterCallback host)
{
    if (! host) return 0;
    SDSVVST* plugin = new SDSVVST (host);
    return plugin->getAEffect();
}

#if defined(__APPLE__)
VST_EXPORT AEffect* main_macho (audioMasterCallback host)
{
    return VSTPluginMain (host);
}
#endif
