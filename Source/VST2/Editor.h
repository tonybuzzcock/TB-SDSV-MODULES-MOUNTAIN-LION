// Editor.h
// Plain C++ interface between the VST wrapper and the Cocoa editor
// (PanelView.mm), so the wrapper itself stays free of Objective-C.
// The editor only exists on the Mac; elsewhere the plugin reports no editor.

#ifndef TBSDSV_EDITOR_H
#define TBSDSV_EDITOR_H

#include "Layout.h"

namespace tbsdsv
{

// What the editor needs from the plugin.
class EditorHost
{
public:
    virtual ~EditorHost() {}
    virtual float getParam (int index) const = 0;
    virtual void  getParamDisplay (int index, char* text8) const = 0;   // up to 8 chars + NUL
    virtual void  guiBeginEdit (int index) = 0;
    virtual void  guiSetParam (int index, float value) = 0;           // also notifies the host
    virtual void  guiEndEdit (int index) = 0;

    virtual float moduleMeter (int ch) const = 0;      // a module's output level, for its trigger LED
    virtual void  auditionModule (int ch) = 0;         // strike a module (click on its trigger LED)

    // User presets (slots 0..kNumPresetSlots-1), stored in a file shared by every instance
    virtual void  refreshPresets() = 0;
    virtual bool  presetExists (int slot) const = 0;
    virtual bool  savePreset (int slot) = 0;
    virtual bool  loadPreset (int slot) = 0;
    virtual void  presetName (int slot, char* text, int size) const = 0;
    virtual bool  renamePreset (int slot, const char* name) = 0;
};

#if defined(__APPLE__)
void* editorOpen (void* parentView, EditorHost* host);
void  editorClose (void* handle);
#endif

} // namespace tbsdsv

#endif
