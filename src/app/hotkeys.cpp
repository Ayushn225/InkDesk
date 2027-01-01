#include "hotkeys.h"

#include <QKeySequence>

#include <Carbon/Carbon.h>

namespace {

std::function<void()> onToggleOverlay;
std::function<void()> onToggleSheet;
EventHotKeyRef registered[2] = {};  // kept so they can be removed again

// macOS calls this when one of our shortcuts is pressed.
OSStatus handleHotkey(EventHandlerCallRef, EventRef event, void *) {
    EventHotKeyID pressed;
    GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID,
                      nullptr, sizeof(pressed), nullptr, &pressed);
    if (pressed.id == 1) {
        onToggleOverlay();
    } else {
        onToggleSheet();
    }
    return noErr;
}

bool registerKey(const QString &text, int slot) {
    unsigned key = 0, modifiers = 0;
    EventHotKeyID hotkeyId = {'inkd', UInt32(slot + 1)};
    return toMacKey(text, key, modifiers) &&
           RegisterEventHotKey(key, modifiers, hotkeyId, GetApplicationEventTarget(),
                               0, &registered[slot]) == noErr;
}

}  // namespace

bool toMacKey(const QString &text, unsigned &key, unsigned &modifiers) {
    // macOS numbers keys by their place on the keyboard, not alphabetically.
    static const int letters[] = {
        kVK_ANSI_A, kVK_ANSI_B, kVK_ANSI_C, kVK_ANSI_D, kVK_ANSI_E, kVK_ANSI_F,
        kVK_ANSI_G, kVK_ANSI_H, kVK_ANSI_I, kVK_ANSI_J, kVK_ANSI_K, kVK_ANSI_L,
        kVK_ANSI_M, kVK_ANSI_N, kVK_ANSI_O, kVK_ANSI_P, kVK_ANSI_Q, kVK_ANSI_R,
        kVK_ANSI_S, kVK_ANSI_T, kVK_ANSI_U, kVK_ANSI_V, kVK_ANSI_W, kVK_ANSI_X,
        kVK_ANSI_Y, kVK_ANSI_Z};
    static const int digits[] = {
        kVK_ANSI_0, kVK_ANSI_1, kVK_ANSI_2, kVK_ANSI_3, kVK_ANSI_4,
        kVK_ANSI_5, kVK_ANSI_6, kVK_ANSI_7, kVK_ANSI_8, kVK_ANSI_9};
    static const int functions[] = {kVK_F1, kVK_F2, kVK_F3, kVK_F4,  kVK_F5,  kVK_F6,
                                    kVK_F7, kVK_F8, kVK_F9, kVK_F10, kVK_F11, kVK_F12};

    QKeySequence sequence(text);
    if (sequence.count() != 1) {
        return false;
    }
    int pressed = sequence[0].key();
    Qt::KeyboardModifiers held = sequence[0].keyboardModifiers();
    // Without one of these, the shortcut would swallow ordinary typing.
    if (!(held & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
        return false;
    }

    if (pressed >= Qt::Key_A && pressed <= Qt::Key_Z) {
        key = letters[pressed - Qt::Key_A];
    } else if (pressed >= Qt::Key_0 && pressed <= Qt::Key_9) {
        key = digits[pressed - Qt::Key_0];
    } else if (pressed >= Qt::Key_F1 && pressed <= Qt::Key_F12) {
        key = functions[pressed - Qt::Key_F1];
    } else if (pressed == Qt::Key_Space) {
        key = kVK_Space;
    } else {
        return false;
    }

    // On the Mac, Qt's "Control" is Cmd and its "Meta" is Control.
    modifiers = 0;
    if (held & Qt::ControlModifier) modifiers |= cmdKey;
    if (held & Qt::AltModifier) modifiers |= optionKey;
    if (held & Qt::MetaModifier) modifiers |= controlKey;
    if (held & Qt::ShiftModifier) modifiers |= shiftKey;
    return true;
}

void setHotkeyActions(std::function<void()> toggleOverlay,
                      std::function<void()> toggleSheet) {
    onToggleOverlay = toggleOverlay;
    onToggleSheet = toggleSheet;

    EventTypeSpec type = {kEventClassKeyboard, kEventHotKeyPressed};
    InstallApplicationEventHandler(&handleHotkey, 1, &type, nullptr, nullptr);
}

bool setHotkeys(const QString &overlay, const QString &sheet) {
    for (EventHotKeyRef &ref : registered) {
        if (ref) {
            UnregisterEventHotKey(ref);
            ref = nullptr;
        }
    }
    if (overlay.isEmpty() && sheet.isEmpty()) {
        return true;
    }
    // Try both, so one bad shortcut does not also switch off the other.
    bool first = registerKey(overlay, 0);
    bool second = registerKey(sheet, 1);
    return first && second;
}
