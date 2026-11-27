// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Relative mouse capture from the operating system for built-in keyboard and mouse play.
//
// While capture is on, the pointer is hidden and held in the middle of the window, and
// every mouse movement is reported as a distance (dx right, dy down) through the callback.
//
//   macOS    kbmmouse_mac.mm   pointer detached from the mouse, movement read from the mouse
//                              itself (GameController) or from NSEvent
//   Windows  kbmmouse_win.cpp  raw input (WM_INPUT), pointer clipped to the window centre
//   others   no native capture; kbminput.cpp re-centres the pointer itself
//
// All functions must be called from the GUI thread. The callback runs on the GUI thread.

#ifndef CHIAKI_KBMMOUSE_H
#define CHIAKI_KBMMOUSE_H

typedef void (*KbmMouseDeltaFn)(void *user, double dx, double dy);

/// native_window is QWindow::winId(): an NSView* on macOS, an HWND on Windows.
/// Returns false when native capture is not available or could not be started;
/// nothing is left changed in that case.
bool kbm_mouse_capture_begin(void *native_window, KbmMouseDeltaFn fn, void *user);

/// Call a few times per second while captured: re-applies what the system may have undone.
void kbm_mouse_capture_refresh(void);

/// Gives the pointer back. Safe to call when capture is not active.
void kbm_mouse_capture_end(void);

/// macOS: ask for mouse movement without pointer acceleration (read from the mouse through
/// the GameController framework, macOS 11 and later). Takes effect at the next
/// kbm_mouse_capture_begin. Windows raw input is unaccelerated already; other systems ignore it.
void kbm_mouse_set_raw(bool raw);

/// True while movement is being read without pointer acceleration. On macOS this follows
/// what arrives: true from the first report a mouse makes for itself, false again when
/// those reports stop while the system's movement carries on (a trackpad, for example).
bool kbm_mouse_is_raw(void);

/// Keys the operating system would otherwise take for itself while a game is played.
///
///   Windows  the two Windows keys are kept from the system and reported through the
///            callback instead (right: 0 = left key, 1 = right key; down: 1 = pressed),
///            so they can be bound like any other key
///   macOS    Mission Control, Spaces and the other system shortcuts are switched off while
///            the app is in front (no callback); the system may require the app to be
///            allowed under Accessibility for this
///
/// native_window as for kbm_mouse_capture_begin. Returns true when something was switched off.
typedef void (*KbmSystemKeyFn)(void *user, int right, int down);
bool kbm_system_keys_block(void *native_window, KbmSystemKeyFn fn, void *user);

/// Puts the system's keys back. Safe to call when nothing is blocked.
void kbm_system_keys_unblock(void);

#endif // CHIAKI_KBMMOUSE_H
