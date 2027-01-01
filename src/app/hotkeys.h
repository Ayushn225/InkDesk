#pragma once

#include <QString>
#include <functional>

// System-wide shortcuts: they work even when another app has the keyboard.

// What to run when each shortcut is pressed. Call once, before setHotkeys.
void setHotkeyActions(std::function<void()> toggleOverlay,
                      std::function<void()> toggleSheet);

// Replaces the two shortcuts, written like "Ctrl+Alt+A" (Qt calls Cmd "Ctrl").
// Empty text just turns them off. Returns false if either cannot be used.
bool setHotkeys(const QString &overlay, const QString &sheet);

// Translates a shortcut into the numbers macOS wants. Needs Cmd, Option or
// Control, plus a letter, digit, F key or Space.
bool toMacKey(const QString &text, unsigned &key, unsigned &modifiers);
