#pragma once

#include <QWindow>

// Makes InkDesk a menu bar app: no Dock icon, no app menu.
void becomeMenuBarApp();

// Keeps the window above other apps, on one desktop (also over full-screen
// apps). Showing it again brings it to the desktop you are on.
void floatAbove(WId windowId);

// False when the window was left behind on another desktop.
bool isOnCurrentDesktop(WId windowId);

// On: clicks and the pen go to the app underneath.
void setClickThrough(WId windowId, bool on);

// Gives InkDesk the keyboard.
void activateApp();
