// editor_test.mm
// Opens the plugin's panel offscreen in a borderless window, drives every kind
// of control with synthetic mouse events, checks the parameters and the host
// notifications, and writes screenshots. macOS only.
//   ./editor_test "TB SDSV Modules.vst/Contents/MacOS/TBSDSVModules" <png dir>

#import <Cocoa/Cocoa.h>

#include "../Source/VST2/vst2_abi.h"
#include "../Source/VST2/Params.h"
#include "../Source/VST2/Editor.h"
#include "../Source/VST2/Layout.h"

#include <dlfcn.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

using namespace tbsdsv;
using namespace tbsdsv::layout;

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (! ok) ++failures;
}

static int automateCalls = 0, beginCalls = 0, endCalls = 0;
static VstIntPtr VST_CALL hostCallback (AEffect*, VstInt32 opcode, VstInt32, VstIntPtr, void*, float)
{
    switch (opcode)
    {
        case audioMasterVersion:   return 2400;
        case audioMasterAutomate:  ++automateCalls; return 0;
        case audioMasterBeginEdit: ++beginCalls; return 1;
        case audioMasterEndEdit:   ++endCalls; return 1;
        case audioMasterWantMidi:  return 1;
        default:                   return 0;
    }
}

typedef AEffect* (*EntryProc) (audioMasterCallback);
static VstIntPtr call (AEffect* e, VstInt32 op, VstInt32 idx = 0, VstIntPtr val = 0, void* ptr = 0, float opt = 0.0f)
{
    return e->dispatcher (e, op, idx, val, ptr, opt);
}

static NSData* renderPNG (NSView* v, const std::string& path)
{
    const NSRect b = [v bounds];
    NSBitmapImageRep* rep = [v bitmapImageRepForCachingDisplayInRect: b];
    [v cacheDisplayInRect: b toBitmapImageRep: rep];
    NSData* png = [rep representationUsingType: NSPNGFileType properties: [NSDictionary dictionary]];
    [png writeToFile: [NSString stringWithUTF8String: path.c_str()] atomically: YES];
    std::printf ("  wrote %s (%lu bytes)\n", path.c_str(), (unsigned long) [png length]);
    return png;
}

static void mouse (NSWindow* w, NSView* v, NSEventType type, NSPoint panelPt, int clicks = 1)
{
    const NSPoint wp = [v convertPoint: panelPt toView: nil];
    NSEvent* e = [NSEvent mouseEventWithType: type location: wp modifierFlags: 0 timestamp: 0
                                windowNumber: [w windowNumber] context: nil eventNumber: 0
                                  clickCount: clicks pressure: 1.0f];
    if (type == NSLeftMouseDown) [v mouseDown: e];
    else if (type == NSLeftMouseDragged) [v mouseDragged: e];
    else [v mouseUp: e];
}
static void click (NSWindow* w, NSView* v, NSPoint p) { mouse (w, v, NSLeftMouseDown, p); mouse (w, v, NSLeftMouseUp, p); }
static void drag (NSWindow* w, NSView* v, NSPoint p, CGFloat dy)
{
    mouse (w, v, NSLeftMouseDown, p);
    mouse (w, v, NSLeftMouseDragged, NSMakePoint (p.x, p.y + dy * 0.5));
    mouse (w, v, NSLeftMouseDragged, NSMakePoint (p.x, p.y + dy));
    mouse (w, v, NSLeftMouseUp, NSMakePoint (p.x, p.y + dy));
}
static void pump (double secs) { [[NSRunLoop currentRunLoop] runUntilDate: [NSDate dateWithTimeIntervalSinceNow: secs]]; }
static NSPoint slotPt (int k) { return NSMakePoint (kSlotX0 + k * kSlotPitch + kSlotW * 0.5, kSlotY + kSlotH * 0.5); }
static NSPoint progPt (int ch, int p) { return NSMakePoint (modX (ch) + kBtnX[p & 1] + kBtnSize * 0.5, kRackY + kBtnY[p >> 1] + kBtnSize * 0.5); }

static bool fileHas (const std::string& path, const char* text)
{
    FILE* pf = std::fopen (path.c_str(), "r");
    if (! pf) return false;
    static char ln[8192];
    bool found = false;
    while (std::fgets (ln, sizeof (ln), pf)) if (std::strstr (ln, text)) found = true;
    std::fclose (pf);
    return found;
}
static NSTextField* nameBox (NSView* panel)
{
    NSTextField* field = nil;
    for (NSView* sv in [panel subviews]) if ([sv isKindOfClass: [NSTextField class]]) field = (NSTextField*) sv;
    return field;
}

int main (int argc, char** argv)
{
    if (argc < 3) { std::printf ("usage: %s <plugin binary> <png dir>\n", argv[0]); return 2; }
    setvbuf (stdout, 0, _IONBF, 0);
    NSAutoreleasePool* pool = [[NSAutoreleasePool alloc] init];
    [NSApplication sharedApplication];
    const std::string dir = argv[2];
    const std::string presetFile = dir + "/test_presets/Presets.txt";
    setenv ("TBSDSV_PRESET_FILE", presetFile.c_str(), 1);
    std::remove (presetFile.c_str());

    void* lib = dlopen (argv[1], RTLD_NOW | RTLD_LOCAL);
    if (! lib) { std::printf ("dlopen failed: %s\n", dlerror()); return 1; }
    EntryProc entry = (EntryProc) dlsym (lib, "VSTPluginMain");
    if (! entry) { std::printf ("no entry point\n"); return 1; }
    AEffect* e = entry (hostCallback);
    call (e, effOpen);
    call (e, effSetSampleRate, 0, 0, 0, 44100.0f);
    call (e, effMainsChanged, 0, 1);

    std::printf ("Editor\n");
    check ((e->flags & effFlagsHasEditor) != 0, "plugin reports a custom editor");
    ERect* r = 0;
    call (e, effEditGetRect, 0, 0, &r);
    check (r && r->right - r->left == kEditorWidth && r->bottom - r->top == kEditorHeight, "editor size as declared");
    NSWindow* win = [[NSWindow alloc] initWithContentRect: NSMakeRect (0, 0, kEditorWidth, kEditorHeight)
                                                styleMask: NSBorderlessWindowMask backing: NSBackingStoreBuffered defer: NO];
    NSView* parent = [win contentView];
    check (call (e, effEditOpen, 0, 0, parent) == 1, "effEditOpen succeeds");
    NSView* panel = [[parent subviews] count] ? [[parent subviews] objectAtIndex: 0] : nil;
    if (! panel) return 1;
    check (NSEqualSizes ([panel frame].size, NSMakeSize (kEditorWidth, kEditorHeight)), "panel has the declared size");
    NSData* pngDefault = renderPNG (panel, dir + "/panel_default.png");
    check ([pngDefault length] > 10000, "panel renders");

    std::printf ("\nModule knobs, trimmers, master and strip\n");
    {
        bool ok = true;
        automateCalls = beginCalls = endCalls = 0;
        int dragged = 0;
        for (int ch = 0; ch < 7; ++ch)
        {
            const CGFloat x = (CGFloat) modX (ch), y = (CGFloat) kRackY;
            for (int k = 0; k < 6; ++k)
            {
                const int p = paramIndex (ch, kLKnob0 + k);
                const float before = e->getParameter (e, p);
                drag (win, panel, NSMakePoint (x + kKnobX, y + kKnobY0 + k * kKnobPitch), before > 0.5f ? 40.0 : -40.0);
                if (std::fabs (e->getParameter (e, p) - before) < 0.1f) ok = false;
                ++dragged;
                for (int col = 0; col < 2; ++col)
                {
                    const int tp = paramIndex (ch, (col ? kLTrim4 : kLTrim3) + k);
                    const float tb = e->getParameter (e, tp);
                    drag (win, panel, NSMakePoint (x + kTrimX[col], y + kTrimY0 + k * kTrimPitch), tb > 0.5f ? 30.0 : -30.0);
                    if (std::fabs (e->getParameter (e, tp) - tb) < 0.1f) ok = false;
                    ++dragged;
                }
            }
            const int sens = paramIndex (ch, kLSens), vol = paramIndex (ch, kLVol);
            const float s0 = e->getParameter (e, sens), v0 = e->getParameter (e, vol);
            drag (win, panel, NSMakePoint (kMasterX + kMSensDX, kRackY + kMRowY0 + ch * kMRowPitch), 30.0);
            drag (win, panel, NSMakePoint (kMasterX + kMVolDX, kRackY + kMRowY0 + ch * kMRowPitch), -30.0);
            if (! (e->getParameter (e, sens) < s0 - 0.1f) || ! (e->getParameter (e, vol) > v0 + 0.1f)) ok = false;
            const int pit = paramIndex (ch, kLPitch), pan = paramIndex (ch, kLPan);
            const float p0 = e->getParameter (e, pit), q0 = e->getParameter (e, pan);
            drag (win, panel, NSMakePoint (kPitchX0 + ch * kSmallPitch, kSmallY), -30.0);
            drag (win, panel, NSMakePoint (kPanX0 + ch * kSmallPitch, kSmallY), 30.0);
            if (! (e->getParameter (e, pit) > p0 + 0.1f) || ! (e->getParameter (e, pan) < q0 - 0.1f)) ok = false;
            dragged += 4;
        }
        check (ok, "every knob, trimmer, SENS, VOL, PITCH and PAN turns when dragged");
        check (automateCalls > 0 && beginCalls >= dragged && endCalls >= dragged, "host told: begin, automate, end");
        renderPNG (panel, dir + "/panel_turned.png");
        // double-click resets
        const int p = paramIndex (3, kLKnob0 + sdsv::kBend);
        mouse (win, panel, NSLeftMouseDown, NSMakePoint (modX (3) + kKnobX, kRackY + kKnobY0 + 2 * kKnobPitch), 2);
        mouse (win, panel, NSLeftMouseUp, NSMakePoint (modX (3) + kKnobX, kRackY + kKnobY0 + 2 * kKnobPitch));
        check (std::fabs (e->getParameter (e, p) - defaultValue (p)) < 1e-6f, "double-click resets a knob");
        for (int i = 0; i < kNumParams; ++i) e->setParameter (e, i, defaultValue (i));
    }

    std::printf ("\nProgram buttons, SWEEP, trigger LEDs\n");
    {
        bool ok = true;
        for (int ch = 0; ch < 7; ++ch)
            for (int pr = 3; pr >= 0; --pr)
            {
                click (win, panel, progPt (ch, pr));
                if (progIndex (e->getParameter (e, paramIndex (ch, kLProg))) != pr) ok = false;
            }
        check (ok, "each of the four buttons selects its program on every module");
        click (win, panel, progPt (0, 1));
        click (win, panel, progPt (1, 2));
        click (win, panel, progPt (3, 3));
        const NSRect sw = NSMakeRect (modX (6) + kSweepRect[0], kRackY + kSweepRect[1], kSweepRect[2], kSweepRect[3]);
        click (win, panel, NSMakePoint (NSMidX (sw), sw.origin.y + 6.0));
        check (isOn (e->getParameter (e, paramIndex (6, kLSweep))), "CYMBAL SWEEP up");
        click (win, panel, NSMakePoint (NSMidX (sw), NSMaxY (sw) - 6.0));
        check (! isOn (e->getParameter (e, paramIndex (6, kLSweep))), "CYMBAL SWEEP down");
        click (win, panel, NSMakePoint (NSMidX (sw) - modX (6) + modX (2), sw.origin.y + 6.0));
        check (isOn (e->getParameter (e, paramIndex (2, kLSweep))), "HI HAT SWEEP up");
        // trigger LED click strikes the module (needs audio running)
        click (win, panel, NSMakePoint (modX (0) + kTrigLed[0], kRackY + kTrigLed[1]));
        float L[4096], R[4096];
        float* out[2] = { L, R };
        e->processReplacing (e, 0, out, 4096);
        double pk = 0.0;
        for (int i = 0; i < 4096; ++i) pk = std::max (pk, (double) std::fabs (L[i]));
        check (pk > 0.05, "clicking KICK's trigger LED strikes the kick");
        pump (0.15);
        renderPNG (panel, dir + "/panel_programs.png");
    }

    std::printf ("\nPresets\n");
    e->setParameter (e, paramIndex (1, kLKnob0 + sdsv::kDecay), 0.3f);
    e->setParameter (e, paramIndex (1, kLProg), progValue (1));
    pump (0.1);
    click (win, panel, NSMakePoint (kSaveRect[0] + kSaveRect[2] * 0.5, kSaveRect[1] + kSaveRect[3] * 0.5));
    renderPNG (panel, dir + "/panel_save_armed.png");
    click (win, panel, slotPt (2));
    FILE* pf = std::fopen (presetFile.c_str(), "r");
    check (pf != 0, "SAVE then a slot writes the preset file");
    if (pf) std::fclose (pf);
    NSTextField* field = nameBox (panel);
    check (field != nil, "saving opens the name entry in the readout");
    if (field)
    {
        [field setStringValue: @"Spirits drum fill"];
        [(id) panel controlTextDidChange: nil];
        pump (0.1);
        renderPNG (panel, dir + "/panel_naming.png");
        [field sendAction: [field action] to: [field target]];
        pump (0.2);
    }
    check (fileHas (presetFile, "name 3: Spirits drum fill"), "Return saves the name with the preset");
    check (nameBox (panel) == nil, "and the name entry goes away");
    e->setParameter (e, paramIndex (1, kLKnob0 + sdsv::kDecay), 0.9f);
    e->setParameter (e, paramIndex (1, kLProg), progValue (0));
    pump (0.1);
    automateCalls = 0;
    click (win, panel, slotPt (2));
    check (std::fabs (e->getParameter (e, paramIndex (1, kLKnob0 + sdsv::kDecay)) - 0.3f) < 1e-5f
           && progIndex (e->getParameter (e, paramIndex (1, kLProg))) == 1, "clicking the slot recalls the saved settings");
    check (automateCalls >= kNumParams, "recall tells the host about every parameter");
    pump (0.1);
    renderPNG (panel, dir + "/panel_preset_loaded.png");
    click (win, panel, NSMakePoint (kReadout[0] + kReadout[2] * 0.5, kReadout[1] + kReadout[3] * 0.5));
    field = nameBox (panel);
    check (field != nil && [[field stringValue] isEqualToString: @"Spirits drum fill"], "clicking the readout opens the name to edit");
    if (field)
    {
        [field setStringValue: @"Something else"];
        [(id) panel control: field textView: nil doCommandBySelector: @selector (cancelOperation:)];
        pump (0.2);
    }
    check (fileHas (presetFile, "name 3: Spirits drum fill"), "Esc keeps the old name");
    const float before = e->getParameter (e, paramIndex (1, kLKnob0 + sdsv::kDecay));
    click (win, panel, slotPt (5));
    check (e->getParameter (e, paramIndex (1, kLKnob0 + sdsv::kDecay)) == before, "an empty slot changes nothing");

    std::printf ("\nHost automation shows on the panel\n");
    for (int i = 0; i < kNumParams; ++i) e->setParameter (e, i, defaultValue (i));
    pump (0.2);
    NSData* pngBefore = renderPNG (panel, dir + "/panel_before_host.png");
    e->setParameter (e, paramIndex (4, kLKnob0), 0.95f);
    e->setParameter (e, paramIndex (5, kLProg), progValue (2));
    pump (0.3);
    NSData* pngAfter = renderPNG (panel, dir + "/panel_changed.png");
    check (! [pngAfter isEqualToData: pngBefore], "panel redraws after host changes");

    // The showcase: a mix of programs, the named preset in use
    for (int i = 0; i < kNumParams; ++i) e->setParameter (e, i, defaultValue (i));
    click (win, panel, slotPt (2));
    e->setParameter (e, paramIndex (3, kLProg), progValue (1));
    e->setParameter (e, paramIndex (6, kLSweep), 1.0f);
    pump (0.3);
    renderPNG (panel, dir + "/panel_showcase.png");

    std::printf ("\nClose\n");
    call (e, effEditClose);
    check ([[parent subviews] count] == 0, "effEditClose removes the panel");
    check (call (e, effEditOpen, 0, 0, parent) == 1 && [[parent subviews] count] == 1, "reopens");
    call (e, effEditClose);
    call (e, effMainsChanged, 0, 0);
    call (e, effClose);
    [win release];
    [pool release];
    dlclose (lib);
    std::printf ("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL EDITOR CHECKS PASSED", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
