// Layout.h
// Panel geometry, shared by the panel (PanelView.mm) and the editor test, so the
// test always clicks where the controls are drawn. Points, y down from top left.
//
// Laid out like the user's photo of an SDS-V rack: seven silver modules side by
// side (KICK, SNARE, HI HAT, TOM 1, TOM 2, TOM 3, CYMBAL), each with its name,
// trigger and factory(1) LEDs, the four square program buttons, the two
// trimmer columns 3 and 4 (noise, tone, bend, decay, bal, bal) with an LED over
// each, and the column of six knobs (noise, tone, bend, decay, noise tone,
// click drum) with the program 2 LED over it. The master panel on the right
// has SENS and VOL for CH1-CH7. Underneath, the plugin strip: the TB logo,
// PITCH and PAN for every module (internal trimmers on the real unit), the
// presets and the readout.

#ifndef TBSDSV_LAYOUT_H
#define TBSDSV_LAYOUT_H

namespace tbsdsv
{

enum { kEditorWidth = 1400, kEditorHeight = 586 };

namespace layout
{
    // Modules
    const double kRackX = 12.0, kRackY = 10.0, kModW = 168.0, kModH = 452.0;
    inline double modX (int ch) { return kRackX + ch * kModW; }

    // Inside a module (relative to its top left)
    const double kNameX = 12.0, kNameY = 24.0;
    const double kTrigLed[2] = { 18.0, 52.0 }, kFactLed[2] = { 18.0, 74.0 };
    const double kLedR = 4.2;
    const double kBtnX[2] = { 12.0, 56.0 }, kBtnY[2] = { 96.0, 140.0 }, kBtnSize = 38.0;
    // program buttons: 0 = factory (top left), 1 = 2 (top right), 2 = 3, 3 = 4
    const double kTrimX[2] = { 22.0, 96.0 }, kTrimLedY = 196.0, kTrimY0 = 220.0, kTrimPitch = 30.0, kTrimR = 7.5;
    const double kTrimLabelX = 59.0, kColNumY = 400.0;
    const double kKnobX = 136.0, kKnobY0 = 76.0, kKnobPitch = 62.0, kKnobR = 19.0;
    const double kProg2Led[2] = { 136.0, 18.0 };
    // Hi Hat and Cymbal: the SWEEP switch (up / down) next to the program 2 LED
    const double kSweepRect[4] = { 90.0, 34.0, 24.0, 32.0 };   // x, y, w, h: top half up, bottom half down

    // Master panel
    const double kMasterX = kRackX + 7 * kModW, kMasterW = 1388.0 - (kRackX + 7 * kModW);
    const double kMSensDX = 44.0, kMVolDX = 162.0, kMLabelDX = 103.0;
    const double kMRowY0 = 76.0, kMRowPitch = 52.0, kMKnobR = 17.0;
    const double kPowerLed[2] = { 103.0, 438.0 };       // relative to the master panel

    // Strip
    const double kStripY = 470.0;
    const double kLogoBox[4] = { 16, 490, 124, 72 };
    const double kPitchX0 = 186.0, kPanX0 = 486.0, kSmallPitch = 40.0, kSmallY = 524.0, kSmallR = 13.0;
    const double kSaveRect[4] = { 776, 484, 62, 32 };
    const double kSlotX0 = 846.0, kSlotPitch = 52.0, kSlotW = 46.0, kSlotY = 484.0, kSlotH = 32.0;
    const double kReadout[4] = { 776, 526, 608, 46 };

    enum { kNumSlotsDrawn = 8 };
}

} // namespace tbsdsv

#endif
