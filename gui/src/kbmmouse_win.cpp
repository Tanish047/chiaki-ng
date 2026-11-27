// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Windows: relative mouse movement through raw input, see kbmmouse.h.
// This file uses only the Win32 API (no Qt), and no kernel driver: it works the same on
// Intel/AMD and ARM Windows.

#include "kbmmouse.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace
{

const wchar_t *const WINDOW_CLASS = L"ChiakiKbmRawInput";

HWND g_message_window = nullptr; // hidden window that receives WM_INPUT
HWND g_target = nullptr;         // the stream window the pointer is held in
bool g_active = false;
KbmMouseDeltaFn g_fn = nullptr;
void *g_user = nullptr;

// absolute-position devices (remote desktop, some virtual machines, tablets)
bool g_abs_valid = false;
double g_abs_x = 0.0, g_abs_y = 0.0;

// Windows accessibility shortcuts (tapping Shift five times opens a Sticky Keys prompt,
// which would interrupt a game where Shift is a button). Saved here and put back at the end.
STICKYKEYS g_sticky = { sizeof(STICKYKEYS), 0 };
TOGGLEKEYS g_toggle = { sizeof(TOGGLEKEYS), 0 };
FILTERKEYS g_filter = { sizeof(FILTERKEYS), 0, 0, 0, 0, 0 };
bool g_access_saved = false;

void DisableAccessibilityShortcuts()
{
	if(g_access_saved)
		return;
	g_sticky.cbSize = sizeof(STICKYKEYS);
	g_toggle.cbSize = sizeof(TOGGLEKEYS);
	g_filter.cbSize = sizeof(FILTERKEYS);
	if(!SystemParametersInfoW(SPI_GETSTICKYKEYS, sizeof(STICKYKEYS), &g_sticky, 0)
		|| !SystemParametersInfoW(SPI_GETTOGGLEKEYS, sizeof(TOGGLEKEYS), &g_toggle, 0)
		|| !SystemParametersInfoW(SPI_GETFILTERKEYS, sizeof(FILTERKEYS), &g_filter, 0))
		return;
	g_access_saved = true;

	// Only the shortcut is switched off. A feature the person has turned on stays on.
	if(!(g_sticky.dwFlags & SKF_STICKYKEYSON))
	{
		STICKYKEYS off = g_sticky;
		off.dwFlags &= ~static_cast<DWORD>(SKF_HOTKEYACTIVE | SKF_CONFIRMHOTKEY);
		SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof(STICKYKEYS), &off, 0);
	}
	if(!(g_toggle.dwFlags & TKF_TOGGLEKEYSON))
	{
		TOGGLEKEYS off = g_toggle;
		off.dwFlags &= ~static_cast<DWORD>(TKF_HOTKEYACTIVE | TKF_CONFIRMHOTKEY);
		SystemParametersInfoW(SPI_SETTOGGLEKEYS, sizeof(TOGGLEKEYS), &off, 0);
	}
	if(!(g_filter.dwFlags & FKF_FILTERKEYSON))
	{
		FILTERKEYS off = g_filter;
		off.dwFlags &= ~static_cast<DWORD>(FKF_HOTKEYACTIVE | FKF_CONFIRMHOTKEY);
		SystemParametersInfoW(SPI_SETFILTERKEYS, sizeof(FILTERKEYS), &off, 0);
	}
}

void RestoreAccessibilityShortcuts()
{
	if(!g_access_saved)
		return;
	SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof(STICKYKEYS), &g_sticky, 0);
	SystemParametersInfoW(SPI_SETTOGGLEKEYS, sizeof(TOGGLEKEYS), &g_toggle, 0);
	SystemParametersInfoW(SPI_SETFILTERKEYS, sizeof(FILTERKEYS), &g_filter, 0);
	g_access_saved = false;
}

/// Holds the pointer on the middle pixel of the stream window, so clicks keep landing on it.
void ClipToTargetCentre()
{
	if(!g_target || !IsWindow(g_target))
		return;
	if(GetForegroundWindow() != GetAncestor(g_target, GA_ROOT))
		return; // another program is in front: leave its pointer alone
	RECT client;
	if(!GetClientRect(g_target, &client))
		return;
	POINT centre = { (client.left + client.right) / 2, (client.top + client.bottom) / 2 };
	if(!ClientToScreen(g_target, &centre))
		return;
	RECT clip = { centre.x, centre.y, centre.x + 1, centre.y + 1 };
	ClipCursor(&clip);
}

LRESULT CALLBACK RawInputProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
	if(msg == WM_INPUT && g_active && g_fn)
	{
		RAWINPUT raw;
		UINT size = sizeof(raw);
		const UINT got = GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER));
		if(got != static_cast<UINT>(-1) && raw.header.dwType == RIM_TYPEMOUSE)
		{
			const RAWMOUSE &mouse = raw.data.mouse;
			if(mouse.usFlags & MOUSE_MOVE_ABSOLUTE)
			{
				// position in 0..65535 across the screen (or all screens): turn it into pixels moved
				const bool all_screens = (mouse.usFlags & MOUSE_VIRTUAL_DESKTOP) != 0;
				const double width = GetSystemMetrics(all_screens ? SM_CXVIRTUALSCREEN : SM_CXSCREEN);
				const double height = GetSystemMetrics(all_screens ? SM_CYVIRTUALSCREEN : SM_CYSCREEN);
				const double x = mouse.lLastX / 65535.0 * width;
				const double y = mouse.lLastY / 65535.0 * height;
				if(g_abs_valid && (x != g_abs_x || y != g_abs_y))
					g_fn(g_user, x - g_abs_x, y - g_abs_y);
				g_abs_x = x;
				g_abs_y = y;
				g_abs_valid = true;
			}
			else if(mouse.lLastX != 0 || mouse.lLastY != 0)
				g_fn(g_user, static_cast<double>(mouse.lLastX), static_cast<double>(mouse.lLastY));
		}
	}
	// WM_INPUT must reach DefWindowProc so the system can release the input data
	return DefWindowProcW(hwnd, msg, wparam, lparam);
}

// --- the Windows keys ---
HHOOK g_key_hook = nullptr;
HWND g_key_target = nullptr;
KbmSystemKeyFn g_key_fn = nullptr;
void *g_key_user = nullptr;
bool g_key_kept[2] = { false, false }; // a press of the left / right key that was kept from the system

LRESULT CALLBACK SystemKeyProc(int code, WPARAM wparam, LPARAM lparam)
{
	if(code == HC_ACTION)
	{
		const KBDLLHOOKSTRUCT *key = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lparam);
		// Presses made by another program (a key remapper, an on-screen keyboard) count as
		// well: while the game is in front, the Windows key is a game key whoever presses it.
		if(key->vkCode == VK_LWIN || key->vkCode == VK_RWIN)
		{
			const int right = key->vkCode == VK_RWIN ? 1 : 0;
			const bool down = wparam == WM_KEYDOWN || wparam == WM_SYSKEYDOWN;
			// only while the game window is in front: every other program keeps its Windows key
			const bool ours = g_key_target && IsWindow(g_key_target)
				&& GetForegroundWindow() == GetAncestor(g_key_target, GA_ROOT);
			// A release is kept only when its press was kept. Otherwise Windows would go on
			// believing the key is held.
			if((down && ours) || (!down && g_key_kept[right]))
			{
				g_key_kept[right] = down;
				if(g_key_fn)
					g_key_fn(g_key_user, right, down ? 1 : 0);
				return 1;
			}
		}
	}
	return CallNextHookEx(nullptr, code, wparam, lparam);
}

bool EnsureMessageWindow()
{
	if(g_message_window)
		return true;
	const HINSTANCE instance = GetModuleHandleW(nullptr);
	WNDCLASSEXW cls = {};
	cls.cbSize = sizeof(cls);
	cls.lpfnWndProc = RawInputProc;
	cls.hInstance = instance;
	cls.lpszClassName = WINDOW_CLASS;
	if(!RegisterClassExW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
		return false;
	g_message_window = CreateWindowExW(0, WINDOW_CLASS, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
	return g_message_window != nullptr;
}

} // namespace

bool kbm_mouse_capture_begin(void *native_window, KbmMouseDeltaFn fn, void *user)
{
	if(g_active)
		kbm_mouse_capture_end();
	const HWND target = static_cast<HWND>(native_window);
	if(!target || !IsWindow(target) || !fn || !EnsureMessageWindow())
		return false;

	// usage page 1, usage 2 = mouse. Ordinary mouse messages (clicks, wheel) keep arriving
	// at the stream window as well, because RIDEV_NOLEGACY is not set.
	RAWINPUTDEVICE device = { 0x01, 0x02, RIDEV_INPUTSINK, g_message_window };
	if(!RegisterRawInputDevices(&device, 1, sizeof(device)))
		return false;

	g_target = target;
	g_fn = fn;
	g_user = user;
	g_abs_valid = false;
	g_active = true;
	ClipToTargetCentre();
	DisableAccessibilityShortcuts();
	return true;
}

void kbm_mouse_capture_refresh(void)
{
	// Windows drops the clip rectangle on its own in several situations, so set it again
	if(g_active)
		ClipToTargetCentre();
}

void kbm_mouse_capture_end(void)
{
	if(!g_active)
		return;
	g_active = false;
	RAWINPUTDEVICE device = { 0x01, 0x02, RIDEV_REMOVE, nullptr };
	RegisterRawInputDevices(&device, 1, sizeof(device));
	ClipCursor(nullptr);
	RestoreAccessibilityShortcuts();
	g_target = nullptr;
	g_fn = nullptr;
	g_user = nullptr;
}

void kbm_mouse_set_raw(bool)
{
	// raw input is what the mouse itself reports: there is no pointer acceleration in it
}

bool kbm_mouse_is_raw(void)
{
	return g_active;
}

bool kbm_system_keys_block(void *native_window, KbmSystemKeyFn fn, void *user)
{
	kbm_system_keys_unblock();
	const HWND target = static_cast<HWND>(native_window);
	if(!target || !IsWindow(target))
		return false;
	g_key_target = target;
	g_key_fn = fn;
	g_key_user = user;
	g_key_kept[0] = g_key_kept[1] = false;
	// A low-level keyboard hook sees the Windows keys before the Start menu does. It is
	// called on this thread, through its message loop, and ends with the program.
	g_key_hook = SetWindowsHookExW(WH_KEYBOARD_LL, SystemKeyProc, GetModuleHandleW(nullptr), 0);
	if(!g_key_hook)
	{
		g_key_target = nullptr;
		g_key_fn = nullptr;
		g_key_user = nullptr;
		return false;
	}
	return true;
}

void kbm_system_keys_unblock(void)
{
	if(g_key_hook)
	{
		UnhookWindowsHookEx(g_key_hook);
		g_key_hook = nullptr;
	}
	// a key whose press was kept is let go for the program as well
	for(int right = 0; right < 2; right++)
	{
		if(g_key_kept[right] && g_key_fn)
			g_key_fn(g_key_user, right, 0);
		g_key_kept[right] = false;
	}
	g_key_target = nullptr;
	g_key_fn = nullptr;
	g_key_user = nullptr;
}
