// Objective-C++: C++ that can also call macOS (Cocoa) code.
#include "float_window.h"

#include <QGuiApplication>

#import <Cocoa/Cocoa.h>

// Tests run without a real screen; there is no macOS window to change then.
static NSWindow *nativeWindow(WId windowId) {
    if (QGuiApplication::platformName() != "cocoa") {
        return nil;
    }
    // On macOS, Qt's window id is a pointer to the native view.
    NSView *view = (__bridge NSView *)reinterpret_cast<void *>(windowId);
    return view.window;
}

void becomeMenuBarApp() {
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
}

void floatAbove(WId windowId) {
    NSWindow *window = nativeWindow(windowId);
    window.collectionBehavior =
        NSWindowCollectionBehaviorMoveToActiveSpace |
        NSWindowCollectionBehaviorFullScreenAuxiliary;
    window.level = NSStatusWindowLevel;  // above normal and floating windows
}

bool isOnCurrentDesktop(WId windowId) {
    NSWindow *window = nativeWindow(windowId);
    return window == nil || window.onActiveSpace;
}

// Setting this either way also stops macOS from letting clicks fall through
// the see-through parts of the window.
void setClickThrough(WId windowId, bool on) {
    nativeWindow(windowId).ignoresMouseEvents = on;
}

void activateApp() {
    [NSApp activate];
}
