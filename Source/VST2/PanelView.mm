// PanelView.mm
// The custom panel for TB SDSV Modules: an original drawing laid out like the
// user's photo of an SDS-V rack. Seven brushed-silver modules with black
// lettering (KICK, SNARE, HI HAT, TOM 1, TOM 2, TOM 3, CYMBAL), each with its
// trigger and factory(1) LEDs, four square program buttons, trimmer columns 3
// and 4 (an LED over each) and the column of six black knurled knobs with
// white caps; the master panel with SENS and VOL for CH1-CH7. No manufacturer
// artwork or logos: the user's TB electronic logo is on the strip.
//
// Standard TB behaviour: the program button in use lights up red, LEDs show
// which program is playing, the SWEEP switch lights on its engaged side.
// The strip holds PITCH and PAN for every module (internal trimmers on the
// real unit), the presets (SAVE, slots 1-8: silver empty, charcoal saved,
// lime in use, then type a name and press Return) and the lime readout.
// Clicking a module's trigger LED strikes it, to hear it without MIDI.
//
// Cocoa, manual retain/release, and only APIs that exist in Mac OS X 10.8.5.

#import <Cocoa/Cocoa.h>

#include "Editor.h"
#include "Layout.h"
#include "Params.h"
#include "Presets.h"
#include "TBLogo.h"

#include <cmath>
#include <cstdio>
#include <cstring>

using namespace tbsdsv;
using namespace tbsdsv::layout;

namespace
{

enum CtlType { kCtlKnob, kCtlTrim, kCtlMaster, kCtlSmall, kCtlProg, kCtlSweep, kCtlTrig };

struct Ctl
{
    int param;          // -1 for the trigger LEDs
    int type;
    CGFloat cx, cy;     // centre (buttons: rect centre)
    int ch;             // module
    int value;          // program buttons: program index
};

enum { kMaxCtls = 256 };
Ctl gCtls[kMaxCtls];
int gNumCtls = 0;

void addCtl (int param, int type, CGFloat cx, CGFloat cy, int ch, int value = 0)
{
    if (gNumCtls >= kMaxCtls) return;
    Ctl& c = gCtls[gNumCtls++];
    c.param = param; c.type = type; c.cx = cx; c.cy = cy; c.ch = ch; c.value = value;
}

// program button p of module ch: 0 factory (top left), 1 = 2 (top right), 2 = 3, 3 = 4
inline NSRect progRect (int ch, int p)
{
    return NSMakeRect (modX (ch) + kBtnX[p & 1], kRackY + kBtnY[p >> 1], kBtnSize, kBtnSize);
}
inline NSRect sweepRect (int ch)
{
    return NSMakeRect (modX (ch) + kSweepRect[0], kRackY + kSweepRect[1], kSweepRect[2], kSweepRect[3]);
}
inline NSRect R4 (const double* r) { return NSMakeRect (r[0], r[1], r[2], r[3]); }
inline NSRect slotRect (int k) { return NSMakeRect (kSlotX0 + k * kSlotPitch, kSlotY, kSlotW, kSlotH); }

void buildCtls()
{
    if (gNumCtls > 0) return;
    for (int ch = 0; ch < sdsv::kNumModules; ++ch)
    {
        const CGFloat x = (CGFloat) modX (ch), y = (CGFloat) kRackY;
        for (int k = 0; k < sdsv::kNumKnobs; ++k)
            addCtl (paramIndex (ch, kLKnob0 + k), kCtlKnob, x + kKnobX, y + kKnobY0 + k * kKnobPitch, ch);
        for (int col = 0; col < 2; ++col)
            for (int k = 0; k < sdsv::kNumKnobs; ++k)
                addCtl (paramIndex (ch, (col ? kLTrim4 : kLTrim3) + k), kCtlTrim, x + kTrimX[col], y + kTrimY0 + k * kTrimPitch, ch);
        for (int p = 0; p < 4; ++p)
        {
            const NSRect r = progRect (ch, p);
            addCtl (paramIndex (ch, kLProg), kCtlProg, NSMidX (r), NSMidY (r), ch, p);
        }
        if (sdsv::isDigital (ch))
        {
            const NSRect r = sweepRect (ch);
            addCtl (paramIndex (ch, kLSweep), kCtlSweep, NSMidX (r), NSMidY (r), ch);
        }
        addCtl (-1, kCtlTrig, x + kTrigLed[0], y + kTrigLed[1], ch);
        // master panel
        const CGFloat my = (CGFloat) (kRackY + kMRowY0 + ch * kMRowPitch);
        addCtl (paramIndex (ch, kLSens), kCtlMaster, (CGFloat) (kMasterX + kMSensDX), my, ch);
        addCtl (paramIndex (ch, kLVol), kCtlMaster, (CGFloat) (kMasterX + kMVolDX), my, ch);
        // strip
        addCtl (paramIndex (ch, kLPitch), kCtlSmall, (CGFloat) (kPitchX0 + ch * kSmallPitch), (CGFloat) kSmallY, ch);
        addCtl (paramIndex (ch, kLPan), kCtlSmall, (CGFloat) (kPanX0 + ch * kSmallPitch), (CGFloat) kSmallY, ch);
    }
}

inline CGFloat valueAngle (CGFloat v) { return (CGFloat) ((-150.0 + 300.0 * v) * M_PI / 180.0); }
inline NSPoint polar (CGFloat cx, CGFloat cy, CGFloat r, CGFloat a) { return NSMakePoint (cx + r * std::sin (a), cy - r * std::cos (a)); }

NSColor* rgb (int r, int g, int b) { return [NSColor colorWithCalibratedRed: r / 255.0 green: g / 255.0 blue: b / 255.0 alpha: 1.0]; }
NSColor* rgba (int r, int g, int b, CGFloat a) { return [NSColor colorWithCalibratedRed: r / 255.0 green: g / 255.0 blue: b / 255.0 alpha: a]; }

// The modules' lettering: a light, round sans, lower case like the unit
NSFont* faceFont (CGFloat size)
{
    NSFont* f = [NSFont fontWithName: @"Futura-Medium" size: size];
    if (! f) f = [NSFont fontWithName: @"Helvetica" size: size];
    return f ? f : [NSFont systemFontOfSize: size];
}
NSFont* boldFont (CGFloat size)
{
    NSFont* f = [NSFont fontWithName: @"Helvetica-Bold" size: size];
    return f ? f : [NSFont boldSystemFontOfSize: size];
}

// align: 0 left, 0.5 centre, 1 right
void drawText (const char* s, NSFont* font, NSColor* color, CGFloat x, CGFloat cy, CGFloat align = 0.5, CGFloat kern = 0.0)
{
    NSString* str = [NSString stringWithUTF8String: s ? s : ""];
    if (! str) return;
    NSDictionary* a = [NSDictionary dictionaryWithObjectsAndKeys: font, NSFontAttributeName, color, NSForegroundColorAttributeName,
                                                                   [NSNumber numberWithDouble: kern], NSKernAttributeName, nil];
    const NSSize sz = [str sizeWithAttributes: a];
    [str drawAtPoint: NSMakePoint (x - (sz.width - kern) * align, cy - sz.height * 0.5) withAttributes: a];
}
CGFloat textWidth (const char* s, NSFont* f)
{
    NSString* str = [NSString stringWithUTF8String: s ? s : ""];
    return [str sizeWithAttributes: [NSDictionary dictionaryWithObject: f forKey: NSFontAttributeName]].width;
}

void line (CGFloat x0, CGFloat y0, CGFloat x1, CGFloat y1, CGFloat w)
{
    NSBezierPath* p = [NSBezierPath bezierPath];
    [p moveToPoint: NSMakePoint (x0, y0)];
    [p lineToPoint: NSMakePoint (x1, y1)];
    [p setLineWidth: w];
    [p stroke];
}

void setGlow (NSColor* c, CGFloat blur)
{
    NSShadow* g = [[[NSShadow alloc] init] autorelease];
    [g setShadowOffset: NSMakeSize (0.0, 0.0)];
    [g setShadowBlurRadius: blur];
    [g setShadowColor: c];
    [g set];
}

// A round red LED; level 0..1 (0 = dark)
void drawLed (CGFloat cx, CGFloat cy, CGFloat r, CGFloat level)
{
    if (level < 0.0) level = 0.0;
    if (level > 1.0) level = 1.0;
    NSBezierPath* bezel = [NSBezierPath bezierPathWithOvalInRect: NSMakeRect (cx - r - 1.5, cy - r - 1.5, 2 * r + 3, 2 * r + 3)];
    [rgb (70, 70, 72) set];
    [bezel fill];
    NSBezierPath* p = [NSBezierPath bezierPathWithOvalInRect: NSMakeRect (cx - r, cy - r, 2 * r, 2 * r)];
    if (level > 0.02)
    {
        [NSGraphicsContext saveGraphicsState];
        setGlow (rgba (255, 40, 20, 0.9 * level), 4.0 + 8.0 * level);
        [rgb (150 + (int) (105 * level), 20, 10) set];
        [p fill];
        [NSGraphicsContext restoreGraphicsState];
        NSGradient* g = [[[NSGradient alloc] initWithColorsAndLocations:
                            rgb (255, 200 - (int) (60 * (1 - level)), 170 - (int) (80 * (1 - level))), 0.0,
                            rgb (150 + (int) (105 * level), 30, 16), 0.6, rgb (90, 8, 4), 1.0, nil] autorelease];
        [g drawInBezierPath: p relativeCenterPosition: NSMakePoint (-0.3, 0.35)];
    }
    else
    {
        NSGradient* g = [[[NSGradient alloc] initWithColorsAndLocations:
                            rgb (150, 60, 52), 0.0, rgb (88, 20, 16), 0.55, rgb (42, 8, 6), 1.0, nil] autorelease];
        [g drawInBezierPath: p relativeCenterPosition: NSMakePoint (-0.3, 0.35)];
    }
}

// Black knurled knob with a white cap and a black line (as on the modules)
void drawKnob (NSPoint c, CGFloat r, CGFloat v)
{
    const CGFloat a = valueAngle (v);
    NSBezierPath* skirt = [NSBezierPath bezierPath];
    const int ridges = 28;
    for (int k = 0; k <= ridges * 4; ++k)
    {
        const CGFloat t = (CGFloat) (2.0 * M_PI * k / (ridges * 4));
        const CGFloat rr = r * (1.0 - 0.06 * (0.5 - 0.5 * std::cos (ridges * t)));
        const NSPoint p = polar (c.x, c.y, rr, t + a);
        if (k == 0) [skirt moveToPoint: p]; else [skirt lineToPoint: p];
    }
    [skirt closePath];
    [NSGraphicsContext saveGraphicsState];
    NSShadow* sh = [[[NSShadow alloc] init] autorelease];
    [sh setShadowOffset: NSMakeSize (2.0, -3.5)];
    [sh setShadowBlurRadius: 5.0];
    [sh setShadowColor: [NSColor colorWithCalibratedWhite: 0.0 alpha: 0.55]];
    [sh set];
    [rgb (14, 14, 15) set];
    [skirt fill];
    [NSGraphicsContext restoreGraphicsState];
    NSGradient* sk = [[[NSGradient alloc] initWithColorsAndLocations: rgb (74, 74, 76), 0.0, rgb (22, 22, 23), 0.6, rgb (6, 6, 7), 1.0, nil] autorelease];
    [sk drawInBezierPath: skirt relativeCenterPosition: NSMakePoint (-0.35, 0.5)];
    [[NSColor colorWithCalibratedWhite: 0.0 alpha: 0.6] set];
    for (int k = 0; k < ridges; ++k)
    {
        const CGFloat t = (CGFloat) (2.0 * M_PI * k / ridges) + a;
        line (polar (c.x, c.y, r * 0.70, t).x, polar (c.x, c.y, r * 0.70, t).y, polar (c.x, c.y, r * 0.96, t).x, polar (c.x, c.y, r * 0.96, t).y, 0.8);
    }
    // white cap
    const CGFloat rc = r * 0.58;
    NSBezierPath* cap = [NSBezierPath bezierPathWithOvalInRect: NSMakeRect (c.x - rc, c.y - rc, 2 * rc, 2 * rc)];
    NSGradient* cg = [[[NSGradient alloc] initWithColorsAndLocations:
                         rgb (255, 255, 253), 0.0, rgb (236, 236, 232), 0.55, rgb (180, 180, 176), 1.0, nil] autorelease];
    [cg drawInBezierPath: cap relativeCenterPosition: NSMakePoint (-0.3, 0.4)];
    [rgb (60, 60, 60) set];
    [cap setLineWidth: 0.8];
    [cap stroke];
    // black line across the cap
    [rgb (10, 10, 10) set];
    NSBezierPath* p = [NSBezierPath bezierPath];
    [p moveToPoint: polar (c.x, c.y, rc * 0.05, a)];
    [p lineToPoint: polar (c.x, c.y, rc * 0.95, a)];
    [p setLineWidth: 2.4];
    [p setLineCapStyle: NSRoundLineCapStyle];
    [p stroke];
}

// Screwdriver trimmer: a brass-grey slotted head that turns
void drawTrim (NSPoint c, CGFloat r, CGFloat v)
{
    NSBezierPath* rim = [NSBezierPath bezierPathWithOvalInRect: NSMakeRect (c.x - r - 1.5, c.y - r - 1.5, 2 * r + 3, 2 * r + 3)];
    [rgb (60, 60, 62) set];
    [rim fill];
    NSBezierPath* head = [NSBezierPath bezierPathWithOvalInRect: NSMakeRect (c.x - r, c.y - r, 2 * r, 2 * r)];
    NSGradient* g = [[[NSGradient alloc] initWithColorsAndLocations:
                        rgb (214, 206, 180), 0.0, rgb (160, 150, 120), 0.55, rgb (98, 90, 70), 1.0, nil] autorelease];
    [g drawInBezierPath: head relativeCenterPosition: NSMakePoint (-0.3, 0.4)];
    const CGFloat a = valueAngle (v);
    [rgb (36, 32, 26) set];
    NSBezierPath* s = [NSBezierPath bezierPath];
    [s moveToPoint: polar (c.x, c.y, r * 0.95, a)];
    [s lineToPoint: polar (c.x, c.y, r * 0.95, a + (CGFloat) M_PI)];
    [s setLineWidth: 2.0];
    [s stroke];
}

// Square black program button; lit red when it's the module's program
void drawProgButton (NSRect r, bool lit)
{
    NSBezierPath* well = [NSBezierPath bezierPathWithRoundedRect: NSInsetRect (r, -2.0, -2.0) xRadius: 3 yRadius: 3];
    [rgb (40, 40, 42) set];
    [well fill];
    NSBezierPath* p = [NSBezierPath bezierPathWithRoundedRect: r xRadius: 2.5 yRadius: 2.5];
    if (lit)
    {
        [NSGraphicsContext saveGraphicsState];
        setGlow (rgb (255, 50, 30), 12.0);
        [rgb (220, 40, 26) set];
        [p fill];
        [NSGraphicsContext restoreGraphicsState];
        NSGradient* g = [[[NSGradient alloc] initWithColorsAndLocations:
                            rgb (255, 150, 120), 0.0, rgb (232, 46, 30), 0.45, rgb (150, 18, 10), 1.0, nil] autorelease];
        [g drawInBezierPath: p angle: -90.0];
    }
    else
    {
        NSGradient* g = [[[NSGradient alloc] initWithColorsAndLocations:
                            rgb (58, 58, 60), 0.0, rgb (24, 24, 25), 0.5, rgb (10, 10, 11), 1.0, nil] autorelease];
        [g drawInBezierPath: p angle: -90.0];
    }
    [rgb (0, 0, 0) set];
    [p setLineWidth: 1.0];
    [p stroke];
}

// Brushed aluminium panel
void drawBrushed (NSRect r, unsigned seed)
{
    NSGradient* base = [[[NSGradient alloc] initWithColorsAndLocations:
                           rgb (226, 227, 228), 0.0, rgb (206, 207, 209), 0.5, rgb (190, 191, 193), 1.0, nil] autorelease];
    [base drawInRect: r angle: -90.0];
    for (int k = 0; k < (int) (r.size.width * 1.4); ++k)
    {
        seed = seed * 1664525u + 1013904223u;
        const CGFloat x = r.origin.x + (seed >> 8) / 16777216.0 * r.size.width;
        seed = seed * 1664525u + 1013904223u;
        const double q = (seed >> 8) / 16777216.0;
        [(q < 0.5 ? rgba (255, 255, 255, 0.10 + 0.18 * q) : rgba (90, 92, 96, 0.04 + 0.08 * (q - 0.5)))  set];
        line (x, r.origin.y, x, NSMaxY (r), 0.6);
    }
}

void drawScrew (CGFloat cx, CGFloat cy)
{
    NSBezierPath* p = [NSBezierPath bezierPathWithOvalInRect: NSMakeRect (cx - 5, cy - 5, 10, 10)];
    NSGradient* g = [[[NSGradient alloc] initWithStartingColor: rgb (232, 232, 230) endingColor: rgb (120, 120, 122)] autorelease];
    [g drawInBezierPath: p relativeCenterPosition: NSMakePoint (-0.3, 0.4)];
    [rgb (70, 70, 72) set];
    [p setLineWidth: 0.8];
    [p stroke];
    line (cx - 3.5, cy - 1.5, cx + 3.5, cy + 1.5, 1.4);
    line (cx - 1.5, cy + 3.5, cx + 1.5, cy - 3.5, 1.4);
}

const char* const kTrimLabels[6] = { "noise", "tone", "bend", "decay", "bal", "bal" };
const char* const kKnobLabels[6] = { "noise", "tone", "bend", "decay", "noise tone", "click drum" };
const char* const kChLabels[7] = { "CH1", "CH2", "CH3", "CH4", "CH5", "CH6", "CH7" };

} // namespace

//==============================================================================
@interface TBSDSVModulesPanelView : NSView <NSTextFieldDelegate>
{
    EditorHost* host;
    float shown[kNumParams];
    float meters[sdsv::kNumModules];
    NSTimer* timer;
    int dragCtl;
    CGFloat dragStartY, dragStartValue;
    int readoutParam;
    bool saveMode;
    int activePreset;
    bool presetUsed[kNumPresetSlots];
    char status[96];
    NSImage* backdrop;
    NSTextField* nameField;
    NSTextField* retiredField;
    int namingSlot;
}
- (id) initWithFrame: (NSRect) frame host: (EditorHost*) h;
- (void) shutdown;
@end

@implementation TBSDSVModulesPanelView

- (id) initWithFrame: (NSRect) frame host: (EditorHost*) h
{
    self = [super initWithFrame: frame];
    if (self)
    {
        buildCtls();
        host = h;
        for (int i = 0; i < kNumParams; ++i) shown[i] = host->getParam (i);
        for (int c = 0; c < sdsv::kNumModules; ++c) meters[c] = 0.0f;
        dragCtl = -1;
        readoutParam = -1;
        saveMode = false;
        activePreset = -1;
        std::snprintf (status, sizeof (status), "TB SDSV MODULES   CLICK A TRIGGER LED TO HEAR A MODULE");
        backdrop = nil;
        nameField = nil;
        retiredField = nil;
        namingSlot = -1;
        host->refreshPresets();
        for (int k = 0; k < kNumPresetSlots; ++k) presetUsed[k] = host->presetExists (k);
        timer = [[NSTimer timerWithTimeInterval: 1.0 / 20.0 target: self selector: @selector (tick:) userInfo: nil repeats: YES] retain];
        [[NSRunLoop currentRunLoop] addTimer: timer forMode: NSDefaultRunLoopMode];
        [[NSRunLoop currentRunLoop] addTimer: timer forMode: NSEventTrackingRunLoopMode];
    }
    return self;
}

- (void) shutdown
{
    [NSObject cancelPreviousPerformRequestsWithTarget: self];
    namingSlot = -1;
    [self dropRetired];
    if (nameField)
    {
        [nameField setDelegate: nil];
        [nameField setTarget: nil];
        [nameField removeFromSuperview];
        [nameField release];
        nameField = nil;
    }
    if (timer) { [timer invalidate]; [timer release]; timer = nil; }
    if (backdrop) { [backdrop release]; backdrop = nil; }
    host = 0;
}

- (void) dealloc
{
    [self shutdown];
    [super dealloc];
}

- (BOOL) isFlipped { return YES; }
- (BOOL) isOpaque { return YES; }
- (BOOL) acceptsFirstMouse: (NSEvent*) e { (void) e; return YES; }

- (void) tick: (NSTimer*) t
{
    (void) t;
    if (! host) return;
    bool changed = false;
    for (int i = 0; i < kNumParams; ++i)
    {
        const float v = host->getParam (i);
        if (v != shown[i]) { shown[i] = v; changed = true; }
    }
    for (int c = 0; c < sdsv::kNumModules; ++c)
    {
        float m = host->moduleMeter (c) * 2.5f;
        if (m > 1.0f) m = 1.0f;
        if (m < 0.03f) m = 0.0f;
        if (std::fabs (m - meters[c]) > 0.02f) { meters[c] = m; changed = true; }
    }
    if (changed) [self setNeedsDisplay: YES];
}

//------------------------------------------------------------------------------
// Drawing

- (NSImage*) backdropImage
{
    if (backdrop) return backdrop;
    backdrop = [[NSImage alloc] initWithSize: NSMakeSize (kEditorWidth, kEditorHeight)];
    [backdrop lockFocusFlipped: YES];

    // rack frame
    [rgb (26, 26, 28) set];
    NSRectFill (NSMakeRect (0, 0, kEditorWidth, kEditorHeight));

    NSColor* ink = rgb (16, 16, 18);
    for (int ch = 0; ch < sdsv::kNumModules; ++ch)
    {
        const CGFloat x = (CGFloat) modX (ch), y = (CGFloat) kRackY;
        const NSRect m = NSMakeRect (x + 1.0, y, kModW - 2.0, kModH);
        drawBrushed (m, 1234u + 77u * (unsigned) ch);
        [rgb (120, 121, 124) set];
        NSFrameRectWithWidth (m, 1.0);
        drawScrew (x + 10.0, y + 8.0);
        drawScrew (x + kModW - 12.0, y + kModH - 9.0);

        // name, upper case like the unit's module names
        drawText (sdsv::moduleName (ch), faceFont (17.0), ink, x + kNameX, y + kNameY + 4.0, 0.0, 0.6);
        drawText ("trigger", faceFont (12.0), ink, x + kTrigLed[0] + 10.0, y + kTrigLed[1], 0.0);
        drawText ("factory(1)", faceFont (12.0), ink, x + kFactLed[0] + 10.0, y + kFactLed[1], 0.0);

        // the "2" over the knob column, with its bracket
        drawText ("2", boldFont (12.0), ink, x + kProg2Led[0] + 11.0, y + kProg2Led[1] - 1.0, 0.0);
        [ink set];
        line (x + kProg2Led[0] - 7.0, y + kProg2Led[1], x + kKnobX - kKnobR - 8.0, y + kProg2Led[1], 1.4);
        if (sdsv::isDigital (ch))      // the SWEEP switch sits where the bracket comes down
            drawText ("sweep", faceFont (10.0), ink, x + kSweepRect[0] + kSweepRect[2] * 0.5, y + kSweepRect[1] + kSweepRect[3] + 8.0);
        else
            line (x + kKnobX - kKnobR - 8.0, y + kProg2Led[1], x + kKnobX - kKnobR - 8.0, y + kKnobY0 - 6.0, 1.4);

        // knob labels
        for (int k = 0; k < 6; ++k)
            drawText (kKnobLabels[k], faceFont (11.5), ink, x + kKnobX, y + kKnobY0 + k * kKnobPitch + kKnobR + 10.0);
        // trimmer labels between the columns, and the column numbers
        for (int k = 0; k < 6; ++k)
            drawText (kTrimLabels[k], faceFont (11.5), ink, x + kTrimLabelX, y + kTrimY0 + k * kTrimPitch);
        drawText ("3", faceFont (13.0), ink, x + kTrimX[0], y + kColNumY);
        drawText ("4", faceFont (13.0), ink, x + kTrimX[1], y + kColNumY);
    }

    // master panel
    {
        const CGFloat x = (CGFloat) kMasterX, y = (CGFloat) kRackY;
        const NSRect m = NSMakeRect (x + 1.0, y, kMasterW - 2.0, kModH);
        drawBrushed (m, 999u);
        [rgb (120, 121, 124) set];
        NSFrameRectWithWidth (m, 1.0);
        drawScrew (x + 10.0, y + 8.0);
        drawScrew (x + kMasterW - 12.0, y + kModH - 9.0);
        drawText ("sens", faceFont (14.0), ink, x + kMSensDX, y + 34.0);
        drawText ("vol", faceFont (14.0), ink, x + kMVolDX, y + 34.0);
        for (int c = 0; c < sdsv::kNumModules; ++c)
        {
            const CGFloat ry = (CGFloat) (y + kMRowY0 + c * kMRowPitch);
            drawText (kChLabels[c], faceFont (13.0), ink, x + kMLabelDX, ry - 7.0);
            char nm[16];
            std::snprintf (nm, sizeof (nm), "%s", sdsv::moduleName (c));
            for (char* p = nm; *p; ++p) if (*p >= 'A' && *p <= 'Z') *p = (char) (*p - 'A' + 'a');
            drawText (nm, faceFont (9.5), rgb (70, 70, 74), x + kMLabelDX, ry + 8.0);
        }
        drawText ("power on", faceFont (11.0), ink, x + kPowerLed[0] + 12.0, y + kPowerLed[1], 0.0);
    }

    // strip
    const NSRect strip = NSMakeRect (0, kStripY, kEditorWidth, kEditorHeight - kStripY);
    NSGradient* sg = [[[NSGradient alloc] initWithColorsAndLocations: rgb (200, 201, 203), 0.0, rgb (176, 177, 180), 1.0, nil] autorelease];
    [sg drawInRect: strip angle: -90.0];
    [rgb (60, 60, 64) set];
    line (0, kStripY + 0.5, kEditorWidth, kStripY + 0.5, 1.0);
    tblogo::drawTBLogo (R4 (kLogoBox));
    NSColor* sink = [NSColor blackColor];
    const char* const shortNames[7] = { "K", "S", "H", "T1", "T2", "T3", "C" };
    for (int g = 0; g < 2; ++g)
    {
        const CGFloat x0 = (CGFloat) (g == 0 ? kPitchX0 : kPanX0);
        const CGFloat xm = x0 + 3.0 * kSmallPitch;
        drawText (g == 0 ? "PITCH" : "PAN", boldFont (12.0), sink, xm, kStripY + 18.0);
        [rgb (90, 90, 94) set];
        line (x0 - 14.0, kStripY + 18.0, xm - 28.0, kStripY + 18.0, 1.0);
        line (xm + 28.0, kStripY + 18.0, x0 + 6.0 * kSmallPitch + 14.0, kStripY + 18.0, 1.0);
        for (int c = 0; c < 7; ++c)
            drawText (shortNames[c], boldFont (11.0), sink, x0 + c * kSmallPitch, kSmallY + kSmallR + 13.0);
    }
    [rgb (90, 90, 94) set];
    line (754.0, kStripY + 12.0, 754.0, kEditorHeight - 12.0, 1.0);

    [backdrop unlockFocus];
    return backdrop;
}

// Preset key: 0 silver (empty), 1 charcoal (saved), 2 lime (in use); SAVE lit red when armed
- (void) drawKey: (NSRect) r state: (int) state label: (const char*) label
{
    NSBezierPath* p = [NSBezierPath bezierPathWithRoundedRect: NSInsetRect (r, 0.5, 0.5) xRadius: 4.0 yRadius: 4.0];
    NSColor* top; NSColor* bot; NSColor* ink;
    if (state == 2)      { top = rgb (210, 255, 120); bot = rgb (140, 214, 40); ink = [NSColor blackColor]; }
    else if (state == 1) { top = rgb (84, 84, 88);   bot = rgb (46, 46, 50);  ink = [NSColor whiteColor]; }
    else if (state == 3) { top = rgb (255, 140, 120); bot = rgb (210, 36, 24); ink = [NSColor whiteColor]; }
    else                 { top = rgb (240, 240, 238); bot = rgb (186, 186, 184); ink = [NSColor blackColor]; }
    if (state == 2 || state == 3)
    {
        [NSGraphicsContext saveGraphicsState];
        setGlow (state == 2 ? rgb (170, 255, 60) : rgb (255, 50, 30), 10.0);
        [bot set];
        [p fill];
        [NSGraphicsContext restoreGraphicsState];
    }
    NSGradient* g = [[[NSGradient alloc] initWithStartingColor: top endingColor: bot] autorelease];
    [g drawInBezierPath: p angle: 90.0];
    [rgb (40, 40, 42) set];
    [p setLineWidth: 1.0];
    [p stroke];
    drawText (label, boldFont (14.0), ink, NSMidX (r), NSMidY (r));
}

- (void) readoutText: (char*) text size: (size_t) size
{
    text[0] = 0;
    if (status[0]) { std::snprintf (text, size, "%s", status); return; }
    if (readoutParam < 0 || ! host) return;
    char disp[16] = { 0 }, nm[64];
    host->getParamDisplay (readoutParam, disp);
    readoutName (readoutParam, nm, (int) sizeof (nm));
    if (paramLocal (readoutParam) == kLProg)
        std::snprintf (text, size, "%s  %s", nm, progIndex (shown[readoutParam]) == 0 ? "1 FACTORY" :
                       (progIndex (shown[readoutParam]) == 1 ? "2 KNOBS" : (progIndex (shown[readoutParam]) == 2 ? "3 TRIMS" : "4 TRIMS")));
    else
        std::snprintf (text, size, "%s  %s", nm, disp);
}

- (void) drawReadout
{
    const NSRect box = R4 (kReadout);
    NSBezierPath* p = [NSBezierPath bezierPathWithRoundedRect: box xRadius: 4.0 yRadius: 4.0];
    [NSGraphicsContext saveGraphicsState];
    setGlow (rgba (170, 255, 60, 0.6), 8.0);
    [rgb (176, 236, 70) set];
    [p fill];
    [NSGraphicsContext restoreGraphicsState];
    NSGradient* g = [[[NSGradient alloc] initWithStartingColor: rgb (204, 255, 120) endingColor: rgb (160, 224, 52)] autorelease];
    [g drawInBezierPath: p angle: 90.0];
    [rgb (40, 60, 20) set];
    [p setLineWidth: 1.0];
    [p stroke];
    const CGFloat maxW = box.size.width - 20.0;
    if (nameField)
    {
        NSString* s = [nameField stringValue];
        const char* utf8 = [s UTF8String];
        char hint[64];
        std::snprintf (hint, sizeof (hint), "NAME PRESET %d, THEN RETURN", namingSlot + 1);
        const char* t = (utf8 && utf8[0]) ? utf8 : hint;
        CGFloat fs = 18.0;
        const CGFloat w = textWidth (t, boldFont (fs));
        if (w > maxW - 10.0) fs = fs * (maxW - 10.0) / w;
        drawText (t, boldFont (fs), (utf8 && utf8[0]) ? [NSColor blackColor] : rgb (70, 100, 40), NSMidX (box), NSMidY (box));
        if (utf8 && utf8[0])
        {
            [[NSColor blackColor] set];
            const CGFloat cx = NSMidX (box) + textWidth (t, boldFont (fs)) * 0.5 + 3.0;
            line (cx, NSMidY (box) - 11.0, cx, NSMidY (box) + 11.0, 1.5);
        }
        return;
    }
    char text[160];
    [self readoutText: text size: sizeof (text)];
    if (! text[0]) return;
    CGFloat fs = 18.0;
    const CGFloat w = textWidth (text, boldFont (fs));
    if (w > maxW) fs = fs * maxW / w;
    drawText (text, boldFont (fs), [NSColor blackColor], NSMidX (box), NSMidY (box));
}

- (void) drawSweep: (int) ch
{
    const NSRect r = sweepRect (ch);
    const bool up = isOn (shown[paramIndex (ch, kLSweep)]);
    NSBezierPath* slot = [NSBezierPath bezierPathWithRoundedRect: r xRadius: 3 yRadius: 3];
    [rgb (16, 16, 18) set];
    [slot fill];
    for (int half = 0; half < 2; ++half)
    {
        const NSRect h = NSMakeRect (r.origin.x + 2.0, r.origin.y + 2.0 + half * (r.size.height - 4.0) * 0.5,
                                     r.size.width - 4.0, (r.size.height - 4.0) * 0.5);
        const bool on = (half == 0) == up;
        NSBezierPath* hp = [NSBezierPath bezierPathWithRoundedRect: NSInsetRect (h, 0.5, 0.5) xRadius: 2 yRadius: 2];
        if (on)
        {
            [NSGraphicsContext saveGraphicsState];
            setGlow (rgb (255, 50, 30), 9.0);
            [rgb (226, 44, 28) set];
            [hp fill];
            [NSGraphicsContext restoreGraphicsState];
        }
        else
        {
            [rgb (54, 54, 58) set];
            [hp fill];
        }
        // arrow
        NSBezierPath* a = [NSBezierPath bezierPath];
        const CGFloat cx = NSMidX (h), cy = NSMidY (h);
        if (half == 0) { [a moveToPoint: NSMakePoint (cx, cy - 4.5)]; [a lineToPoint: NSMakePoint (cx - 5, cy + 3.5)]; [a lineToPoint: NSMakePoint (cx + 5, cy + 3.5)]; }
        else           { [a moveToPoint: NSMakePoint (cx, cy + 4.5)]; [a lineToPoint: NSMakePoint (cx - 5, cy - 3.5)]; [a lineToPoint: NSMakePoint (cx + 5, cy - 3.5)]; }
        [a closePath];
        [(on ? [NSColor whiteColor] : rgb (140, 140, 144)) set];
        [a fill];
    }
}

- (void) drawRect: (NSRect) dirty
{
    (void) dirty;
    [[self backdropImage] drawInRect: [self bounds] fromRect: NSZeroRect operation: NSCompositeSourceOver
                            fraction: 1.0 respectFlipped: YES hints: nil];

    for (int ch = 0; ch < sdsv::kNumModules; ++ch)
    {
        const CGFloat x = (CGFloat) modX (ch), y = (CGFloat) kRackY;
        const int prog = progIndex (shown[paramIndex (ch, kLProg)]);
        drawLed (x + kTrigLed[0], y + kTrigLed[1], kLedR, meters[ch]);
        drawLed (x + kFactLed[0], y + kFactLed[1], kLedR, prog == 0 ? 1.0 : 0.0);
        drawLed (x + kProg2Led[0], y + kProg2Led[1], kLedR, prog == 1 ? 1.0 : 0.0);
        drawLed (x + kTrimX[0], y + kTrimLedY, kLedR, prog == 2 ? 1.0 : 0.0);
        drawLed (x + kTrimX[1], y + kTrimLedY, kLedR, prog == 3 ? 1.0 : 0.0);
        for (int p = 0; p < 4; ++p) drawProgButton (progRect (ch, p), p == prog);
        if (sdsv::isDigital (ch)) [self drawSweep: ch];
    }
    drawLed (kMasterX + kPowerLed[0], kRackY + kPowerLed[1], kLedR, 1.0);

    for (int i = 0; i < gNumCtls; ++i)
    {
        const Ctl& c = gCtls[i];
        const NSPoint p = NSMakePoint (c.cx, c.cy);
        switch (c.type)
        {
            case kCtlKnob:   drawKnob (p, kKnobR, shown[c.param]); break;
            case kCtlMaster: drawKnob (p, kMKnobR, shown[c.param]); break;
            case kCtlSmall:  drawKnob (p, kSmallR, shown[c.param]); break;
            case kCtlTrim:   drawTrim (p, kTrimR, shown[c.param]); break;
            default: break;
        }
    }

    // presets
    [self drawKey: R4 (kSaveRect) state: saveMode ? 3 : 0 label: "SAVE"];
    for (int k = 0; k < kNumPresetSlots; ++k)
    {
        char num[4];
        std::snprintf (num, sizeof (num), "%d", k + 1);
        [self drawKey: slotRect (k) state: k == activePreset ? 2 : (presetUsed[k] ? 1 : 0) label: num];
    }
    [self drawReadout];
}

//------------------------------------------------------------------------------
// Mouse

- (int) ctlAtPoint: (NSPoint) p
{
    for (int i = 0; i < gNumCtls; ++i)
    {
        const Ctl& c = gCtls[i];
        if (c.type == kCtlProg)
        {
            if (NSPointInRect (p, progRect (c.ch, c.value))) return i;
            continue;
        }
        if (c.type == kCtlSweep)
        {
            if (NSPointInRect (p, NSInsetRect (sweepRect (c.ch), -4.0, -4.0))) return i;
            continue;
        }
        const CGFloat dx = p.x - c.cx, dy = p.y - c.cy;
        CGFloat reach;
        switch (c.type)
        {
            case kCtlKnob:   reach = kKnobR + 4.0; break;
            case kCtlMaster: reach = kMKnobR + 4.0; break;
            case kCtlSmall:  reach = kSmallR + 4.0; break;
            case kCtlTrim:   reach = kTrimR + 5.0; break;
            default:         reach = 10.0; break;       // trigger LED
        }
        if (dx * dx + dy * dy < reach * reach) return i;
    }
    return -1;
}

- (void) setParam: (int) param value: (float) v
{
    if (! host || param < 0) return;
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    host->guiSetParam (param, v);
    shown[param] = host->getParam (param);
    readoutParam = param;
    [self setNeedsDisplay: YES];
}

- (void) showPreset: (int) slot verb: (const char*) verb
{
    char name[kMaxPresetName + 8] = { 0 };
    if (host) host->presetName (slot, name, (int) sizeof (name));
    if (name[0]) std::snprintf (status, sizeof (status), "%d  %s", slot + 1, name);
    else         std::snprintf (status, sizeof (status), "PRESET %d %s", slot + 1, verb);
    [self setNeedsDisplay: YES];
}

- (void) dropRetired
{
    if (! retiredField) return;
    [retiredField setDelegate: nil];
    [retiredField setTarget: nil];
    [retiredField removeFromSuperview];
    [retiredField release];
    retiredField = nil;
    if (! nameField && [self window]) [[self window] makeFirstResponder: self];
    [self setNeedsDisplay: YES];
}

- (void) startNaming: (int) slot
{
    if (! host || slot < 0) return;
    if (nameField) [self finishNaming: YES];
    namingSlot = slot;
    char name[kMaxPresetName + 8] = { 0 };
    host->presetName (slot, name, (int) sizeof (name));
    nameField = [[NSTextField alloc] initWithFrame: NSInsetRect (R4 (kReadout), 6.0, 10.0)];
    [nameField setBezeled: NO];
    [nameField setBordered: NO];
    [nameField setDrawsBackground: NO];
    [nameField setTextColor: [NSColor clearColor]];
    [nameField setFont: [NSFont boldSystemFontOfSize: 14.0]];
    [nameField setAlignment: NSCenterTextAlignment];
    [nameField setFocusRingType: NSFocusRingTypeNone];
    [nameField setStringValue: [NSString stringWithUTF8String: name]];
    [[nameField cell] setScrollable: YES];
    [nameField setTarget: self];
    [nameField setAction: @selector (nameEntered:)];
    [nameField setDelegate: self];
    [nameField setAlphaValue: 0.0];
    [self addSubview: nameField];
    status[0] = 0;
    readoutParam = -1;
    [[self window] makeFirstResponder: nameField];
    NSText* ed = [nameField currentEditor];
    if (ed && [ed isKindOfClass: [NSTextView class]])
    {
        NSTextView* tv = (NSTextView*) ed;
        [tv setInsertionPointColor: [NSColor clearColor]];
        [tv setSelectedRange: NSMakeRange ([[tv string] length], 0)];
    }
    [self setNeedsDisplay: YES];
}

- (void) finishNaming: (BOOL) keep
{
    const int slot = namingSlot;
    if (slot < 0) return;
    namingSlot = -1;
    if (keep && host && nameField)
    {
        const char* utf8 = [[nameField stringValue] UTF8String];
        host->renamePreset (slot, utf8 ? utf8 : "");
    }
    [self dropRetired];
    retiredField = nameField;
    nameField = nil;
    [retiredField setDelegate: nil];
    [retiredField setTarget: nil];
    [self showPreset: slot verb: "SAVED"];
    [self performSelector: @selector (dropRetired) withObject: nil afterDelay: 0.0];
}

- (void) nameEntered: (id) sender { (void) sender; [self finishNaming: YES]; }
- (void) controlTextDidChange: (NSNotification*) n { (void) n; [self setNeedsDisplay: YES]; }
- (void) controlTextDidEndEditing: (NSNotification*) n { (void) n; [self finishNaming: YES]; }
- (BOOL) control: (NSControl*) c textView: (NSTextView*) tv doCommandBySelector: (SEL) sel
{
    (void) c; (void) tv;
    if (sel == @selector (cancelOperation:)) { [self finishNaming: NO]; return YES; }
    return NO;
}

- (BOOL) presetClick: (NSPoint) p
{
    if (NSPointInRect (p, R4 (kSaveRect)))
    {
        saveMode = ! saveMode;
        std::snprintf (status, sizeof (status), "%s", saveMode ? "SAVE: CLICK A SLOT" : "");
        [self setNeedsDisplay: YES];
        return YES;
    }
    for (int k = 0; k < kNumPresetSlots; ++k)
    {
        if (! NSPointInRect (p, slotRect (k))) continue;
        if (saveMode)
        {
            const bool ok = host->savePreset (k);
            saveMode = false;
            host->refreshPresets();
            for (int j = 0; j < kNumPresetSlots; ++j) presetUsed[j] = host->presetExists (j);
            if (ok)
            {
                activePreset = k;
                std::snprintf (status, sizeof (status), "PRESET %d SAVED", k + 1);
                [self setNeedsDisplay: YES];
                [self startNaming: k];
                return YES;
            }
            std::snprintf (status, sizeof (status), "COULD NOT SAVE PRESET %d", k + 1);
        }
        else
        {
            host->refreshPresets();
            for (int j = 0; j < kNumPresetSlots; ++j) presetUsed[j] = host->presetExists (j);
            if (presetUsed[k] && host->loadPreset (k))
            {
                for (int j = 0; j < kNumParams; ++j) shown[j] = host->getParam (j);
                activePreset = k;
                [self showPreset: k verb: "LOADED"];
            }
            else
                std::snprintf (status, sizeof (status), "PRESET %d IS EMPTY", k + 1);
        }
        [self setNeedsDisplay: YES];
        return YES;
    }
    return NO;
}

- (void) mouseDown: (NSEvent*) e
{
    const NSPoint p = [self convertPoint: [e locationInWindow] fromView: nil];
    if (! host) return;
    if (nameField) [self finishNaming: YES];
    if (NSPointInRect (p, R4 (kReadout)) && activePreset >= 0)
    {
        [self startNaming: activePreset];
        return;
    }
    if ([self presetClick: p]) return;
    const int i = [self ctlAtPoint: p];
    if (i < 0) return;
    const Ctl& c = gCtls[i];
    status[0] = 0;

    if (c.type == kCtlTrig)
    {
        host->auditionModule (c.ch);
        std::snprintf (status, sizeof (status), "%s", sdsv::moduleName (c.ch));
        [self setNeedsDisplay: YES];
        return;
    }
    shown[c.param] = host->getParam (c.param);
    readoutParam = c.param;
    activePreset = -1;
    if (c.type == kCtlProg)
    {
        host->guiBeginEdit (c.param);
        [self setParam: c.param value: progValue (c.value)];
        host->guiEndEdit (c.param);
        return;
    }
    if (c.type == kCtlSweep)
    {
        const bool up = p.y < NSMidY (sweepRect (c.ch));
        host->guiBeginEdit (c.param);
        [self setParam: c.param value: up ? 1.0f : 0.0f];
        host->guiEndEdit (c.param);
        return;
    }
    host->guiBeginEdit (c.param);
    if ([e clickCount] == 2) [self setParam: c.param value: defaultValue (c.param)];
    dragCtl = i;
    dragStartY = p.y;
    dragStartValue = shown[c.param];
    [self setNeedsDisplay: YES];
}

- (void) mouseDragged: (NSEvent*) e
{
    if (dragCtl < 0 || ! host) return;
    const Ctl& c = gCtls[dragCtl];
    const NSPoint p = [self convertPoint: [e locationInWindow] fromView: nil];
    const bool fine = ([e modifierFlags] & NSShiftKeyMask) != 0;
    const CGFloat perPixel = fine ? 1.0 / 1000.0 : 1.0 / 200.0;
    [self setParam: c.param value: (float) (dragStartValue + (dragStartY - p.y) * perPixel)];
}

- (void) mouseUp: (NSEvent*) e
{
    (void) e;
    if (dragCtl >= 0 && host) host->guiEndEdit (gCtls[dragCtl].param);
    dragCtl = -1;
}

- (void) scrollWheel: (NSEvent*) e
{
    const NSPoint p = [self convertPoint: [e locationInWindow] fromView: nil];
    const int i = [self ctlAtPoint: p];
    if (i < 0 || ! host) return;
    const Ctl& c = gCtls[i];
    if (c.type != kCtlKnob && c.type != kCtlMaster && c.type != kCtlSmall && c.type != kCtlTrim) return;
    const CGFloat d = [e deltaY];
    if (d == 0.0) return;
    status[0] = 0;
    activePreset = -1;
    host->guiBeginEdit (c.param);
    [self setParam: c.param value: (float) (shown[c.param] + d * 0.01)];
    host->guiEndEdit (c.param);
}

@end

//==============================================================================
namespace tbsdsv
{

void* editorOpen (void* parentView, EditorHost* host)
{
    NSView* parent = (NSView*) parentView;
    if (! parent || ! host) return 0;
    NSAutoreleasePool* pool = [[NSAutoreleasePool alloc] init];
    TBSDSVModulesPanelView* v = [[TBSDSVModulesPanelView alloc]
                                    initWithFrame: NSMakeRect (0, 0, kEditorWidth, kEditorHeight) host: host];
    if (v) [parent addSubview: v];
    [pool release];
    return (void*) v;
}

void editorClose (void* handle)
{
    TBSDSVModulesPanelView* v = (TBSDSVModulesPanelView*) handle;
    if (! v) return;
    NSAutoreleasePool* pool = [[NSAutoreleasePool alloc] init];
    [v shutdown];
    [v removeFromSuperview];
    [v release];
    [pool release];
}

} // namespace tbsdsv
