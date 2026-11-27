// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// macOS: relative mouse movement, see kbmmouse.h.
//
// The pointer is moved to the middle of the stream view and detached from the mouse, so it
// stays there (clicks keep landing on the stream) while the mouse still reports how far it
// moved. This is the same method SDL uses for its relative mouse mode. It needs no
// Accessibility or Input Monitoring permission, because the app only reads its own events.
//
// NSEvent movement has the system's pointer acceleration in it. When a mouse is known to the
// GameController framework (macOS 11 and later), its own movement is read instead: that is
// what the mouse reports, with no acceleration. A trackpad is not such a mouse, so with only
// a trackpad the NSEvent movement is used.
//
// Which of the two is in use is decided by what actually arrives, never by what is expected:
// capture starts on NSEvent movement and changes to the mouse's own reports at the first one
// of them; should those stop while NSEvent movement keeps coming (a trackpad is being used,
// or the GameController reports are not delivered), it changes back. So movement cannot be
// lost because one of the two sources stays silent.

#include "kbmmouse.h"
#include "kbmcore.h"

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <GameController/GameController.h>
#include <dlfcn.h>

static id g_monitor = nil;
static bool g_active = false;
static KbmMouseDeltaFn g_fn = NULL;
static void *g_user = NULL;
static bool g_want_raw = true;
static kbm::MouseSourceChooser g_source; // which report of a movement is used

// Movement straight from every mouse the GameController framework knows.
static void InstallRawMouseHandlers(void)
{
	bool any = false;
	if(@available(macOS 11.0, *))
	{
		if(g_want_raw)
		{
			for(GCMouse *mouse in [GCMouse mice])
			{
				GCMouseInput *input = [mouse mouseInput];
				if(!input)
					continue;
				[input setMouseMovedHandler:^(GCMouseInput *source, float dx, float dy) {
					(void)source;
					if(!g_active || !g_fn || (dx == 0.0f && dy == 0.0f))
						return;
					// the mouse reports for itself: from here on its reports are the movement
					g_source.DeviceMoved();
					// GameController counts up as positive; the rest of the code counts down
					g_fn(g_user, (double)dx, -(double)dy);
				}];
				any = true;
			}
		}
	}
	if(!any)
		g_source.Reset(); // no such mouse (any more): NSEvent movement is used
}

static void RemoveRawMouseHandlers(void)
{
	if(@available(macOS 11.0, *))
	{
		for(GCMouse *mouse in [GCMouse mice])
			[[mouse mouseInput] setMouseMovedHandler:nil];
	}
	g_source.Reset();
}

bool kbm_mouse_capture_begin(void *native_window, KbmMouseDeltaFn fn, void *user)
{
	if(g_active)
		kbm_mouse_capture_end();
	if(!native_window || !fn)
		return false;

	NSView *view = (__bridge NSView *)native_window;
	NSWindow *window = [view window];
	NSScreen *primary = [[NSScreen screens] firstObject];
	if(!window || !primary)
		return false;

	// Middle of the view in Cocoa screen coordinates (origin bottom-left of the primary
	// display), converted to Quartz display coordinates (origin top-left).
	const NSRect in_window = [view convertRect:[view bounds] toView:nil];
	const NSRect on_screen = [window convertRectToScreen:in_window];
	const CGPoint centre = CGPointMake(NSMidX(on_screen), NSMaxY([primary frame]) - NSMidY(on_screen));
	CGWarpMouseCursorPosition(centre);
	if(CGAssociateMouseAndMouseCursorPosition(false) != kCGErrorSuccess)
	{
		CGAssociateMouseAndMouseCursorPosition(true);
		return false;
	}
	[NSCursor hide];
	// make sure plain mouse movement (no button held) is reported to this window
	[window setAcceptsMouseMovedEvents:YES];

	g_fn = fn;
	g_user = user;
	g_active = true;
	const NSEventMask mask = NSEventMaskMouseMoved | NSEventMaskLeftMouseDragged
		| NSEventMaskRightMouseDragged | NSEventMaskOtherMouseDragged;
	id monitor = [NSEvent addLocalMonitorForEventsMatchingMask:mask handler:^NSEvent *(NSEvent *event) {
		if(g_active && g_fn)
		{
			const double dx = [event deltaX];
			const double dy = [event deltaY]; // positive = down
			if(dx != 0.0 || dy != 0.0)
			{
				// While a mouse reports its own movement, this accelerated copy of it is left
				// out. When the mouse stays silent, the movement is from a trackpad, or the
				// reports are not coming through: this movement is used again.
				if(g_source.SystemMoved())
					g_fn(g_user, dx, dy);
			}
		}
		return event;
	}];
#if __has_feature(objc_arc)
	g_monitor = monitor;
#else
	g_monitor = [monitor retain];
#endif
	g_source.Reset();
	InstallRawMouseHandlers();
	return true;
}

void kbm_mouse_capture_refresh(void)
{
	// a mouse may have been plugged in or taken away since capture began
	if(g_active)
		InstallRawMouseHandlers();
}

void kbm_mouse_capture_end(void)
{
	if(!g_active)
		return;
	g_active = false;
	RemoveRawMouseHandlers();
	if(g_monitor)
	{
		[NSEvent removeMonitor:g_monitor];
#if !__has_feature(objc_arc)
		[g_monitor release];
#endif
		g_monitor = nil;
	}
	CGAssociateMouseAndMouseCursorPosition(true);
	[NSCursor unhide];
	g_fn = NULL;
	g_user = NULL;
}

void kbm_mouse_set_raw(bool raw)
{
	g_want_raw = raw;
}

bool kbm_mouse_is_raw(void)
{
	return g_active && g_source.Raw();
}

// --- Mission Control, Spaces and the other system shortcuts ---
//
// PushSymbolicHotKeyMode / PopSymbolicHotKeyMode (Carbon, HIToolbox) are the calls for an
// app that needs every key: while it is in front, the system's own shortcuts are off. They
// are looked up when needed, so nothing breaks should a future macOS drop them. macOS may
// ignore the request unless the app is allowed under Privacy & Security, Accessibility.
static void *g_hotkey_token = NULL;
static bool g_hotkeys_off = false;

typedef void *(*KbmPushHotKeyModeFn)(unsigned int options);
typedef void (*KbmPopHotKeyModeFn)(void *token);

static bool FindHotKeyCalls(KbmPushHotKeyModeFn *push, KbmPopHotKeyModeFn *pop)
{
	static bool looked = false;
	static KbmPushHotKeyModeFn found_push = NULL;
	static KbmPopHotKeyModeFn found_pop = NULL;
	if(!looked)
	{
		looked = true;
		void *carbon = dlopen("/System/Library/Frameworks/Carbon.framework/Carbon", RTLD_LAZY);
		if(carbon)
		{
			found_push = (KbmPushHotKeyModeFn)dlsym(carbon, "PushSymbolicHotKeyMode");
			found_pop = (KbmPopHotKeyModeFn)dlsym(carbon, "PopSymbolicHotKeyMode");
		}
	}
	*push = found_push;
	*pop = found_pop;
	return found_push != NULL && found_pop != NULL;
}

bool kbm_system_keys_block(void *native_window, KbmSystemKeyFn fn, void *user)
{
	(void)native_window;
	(void)fn;
	(void)user;
	KbmPushHotKeyModeFn push = NULL;
	KbmPopHotKeyModeFn pop = NULL;
	if(g_hotkeys_off)
		return true;
	if(!FindHotKeyCalls(&push, &pop))
		return false;
	g_hotkey_token = push(1u << 0); // kHIHotKeyModeAllDisabled
	g_hotkeys_off = true;
	return true;
}

void kbm_system_keys_unblock(void)
{
	KbmPushHotKeyModeFn push = NULL;
	KbmPopHotKeyModeFn pop = NULL;
	if(!g_hotkeys_off)
		return;
	g_hotkeys_off = false;
	if(FindHotKeyCalls(&push, &pop))
		pop(g_hotkey_token);
	g_hotkey_token = NULL;
}

// macOS has no setting that holds a trackpad's taps back after key presses, so there is
// nothing to change here.
void kbm_touchpad_keys_set(bool)
{
}

int kbm_touchpad_keys_state(void)
{
	return KBM_TOUCHPAD_NOT_KNOWN;
}

void kbm_touchpad_keys_recover(void)
{
}
