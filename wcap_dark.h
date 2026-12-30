#pragma once
// dark theme of the settings window. Everything is done in a subclass of the dialog, its own procedure does not change
#include <windows.h>
#include <commctrl.h>

#define DARK_BACK   RGB(32, 32, 32)
#define DARK_FIELD  RGB(45, 45, 45)
#define DARK_LINE   RGB(75, 75, 75)
#define DARK_TEXT   RGB(230, 230, 230)
#define DARK_GRAY   RGB(125, 125, 125)
#define DARK_ACCENT RGB(0, 120, 215)

static BOOL gDark;

static void Dark__Fill(HDC Dc, const RECT* R, COLORREF Color)
{
	SetDCBrushColor(Dc, Color);
	FillRect(Dc, R, (HBRUSH)GetStockObject(DC_BRUSH));
}

// "&" in a caption marks the hot key letter, the underline is shown only when Windows asks for it (Alt)
static UINT Dark__PrefixFlag(HWND Control)
{
	return SendMessageW(Control, WM_QUERYUISTATE, 0, 0) & UISF_HIDEACCEL ? DT_HIDEPREFIX : 0;
}

static LRESULT CALLBACK Dark__GroupProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam, UINT_PTR Id, DWORD_PTR Ref)
{
	if (Message == WM_PAINT && gDark)
	{
		PAINTSTRUCT Paint;
		HDC Dc = BeginPaint(Window, &Paint);
		HGDIOBJ Font = SelectObject(Dc, (HGDIOBJ)SendMessageW(Window, WM_GETFONT, 0, 0));
		WCHAR Text[64];
		int Len = GetWindowTextW(Window, Text, 64);
		SIZE Size = { 0 };
		GetTextExtentPoint32W(Dc, L"A", 1, &Size); // only the height is needed
		RECT R;
		GetClientRect(Window, &R);
		RECT Frame = R;
		Frame.top += Size.cy / 2;
		// the dialog does not paint under its children (WS_CLIPCHILDREN), so the group box fills its inside,
		// leaving out the controls that sit on it
		int Saved = SaveDC(Dc);
		for (HWND Other = GetWindow(GetParent(Window), GW_CHILD); Other; Other = GetWindow(Other, GW_HWNDNEXT))
		{
			if (Other != Window && IsWindowVisible(Other))
			{
				RECT O;
				GetWindowRect(Other, &O);
				MapWindowPoints(NULL, Window, (POINT*)&O, 2);
				ExcludeClipRect(Dc, O.left, O.top, O.right, O.bottom);
			}
		}
		Dark__Fill(Dc, &R, DARK_BACK);
		RestoreDC(Dc, Saved);
		SetDCBrushColor(Dc, DARK_LINE);
		FrameRect(Dc, &Frame, (HBRUSH)GetStockObject(DC_BRUSH));
		SetBkColor(Dc, DARK_BACK);
		SetTextColor(Dc, DARK_TEXT);
		RECT Caption = { 9, 0, R.right, Size.cy };
		DrawTextW(Dc, Text, Len, &Caption, DT_SINGLELINE | Dark__PrefixFlag(Window));
		SelectObject(Dc, Font);
		EndPaint(Window, &Paint);
		return 0;
	}
	// on these messages the button draws its caption at once, without WM_PAINT, in the light theme colors
	if (gDark && (Message == WM_SETTEXT || Message == WM_ENABLE || Message == WM_UPDATEUISTATE))
	{
		LRESULT Result = DefSubclassProc(Window, Message, WParam, LParam);
		InvalidateRect(Window, NULL, TRUE);
		return Result;
	}
	return DefSubclassProc(Window, Message, WParam, LParam);
}

// themed checkboxes ignore the text color, so they are drawn here
static void Dark__DrawCheckbox(HWND Control, HDC Dc)
{
	RECT R;
	GetClientRect(Control, &R);
	Dark__Fill(Dc, &R, DARK_BACK);

	BOOL Enabled = IsWindowEnabled(Control);
	BOOL Checked = SendMessageW(Control, BM_GETCHECK, 0, 0) == BST_CHECKED;
	int S = GetSystemMetricsForDpi(SM_CXMENUCHECK, GetDpiForWindow(Control)) - 2;
	int Y = (R.bottom - S) / 2;
	COLORREF Fill = !Checked ? DARK_FIELD : Enabled ? DARK_ACCENT : DARK_LINE;

	HGDIOBJ Pen = SelectObject(Dc, GetStockObject(DC_PEN));
	HGDIOBJ Brush = SelectObject(Dc, GetStockObject(DC_BRUSH));
	SetDCBrushColor(Dc, Fill);
	SetDCPenColor(Dc, Checked ? Fill : DARK_GRAY);
	RoundRect(Dc, 0, Y, S, Y + S, 4, 4);
	if (Checked)
	{
		HPEN Tick = CreatePen(PS_SOLID, S / 7 + 1, RGB(255, 255, 255));
		SelectObject(Dc, Tick);
		POINT P[3] = { { S / 4, Y + S / 2 }, { S * 2 / 5, Y + S * 2 / 3 }, { S * 3 / 4, Y + S / 3 } };
		Polyline(Dc, P, 3);
		SelectObject(Dc, GetStockObject(DC_PEN));
		DeleteObject(Tick);
	}
	SelectObject(Dc, Pen);
	SelectObject(Dc, Brush);

	WCHAR Text[128];
	int Len = GetWindowTextW(Control, Text, 128);
	HGDIOBJ Font = SelectObject(Dc, (HGDIOBJ)SendMessageW(Control, WM_GETFONT, 0, 0));
	SetBkMode(Dc, TRANSPARENT);
	SetTextColor(Dc, Enabled ? DARK_TEXT : DARK_GRAY);
	RECT T = R;
	T.left = S + S / 3;
	DrawTextW(Dc, Text, Len, &T, DT_SINGLELINE | DT_VCENTER | Dark__PrefixFlag(Control));
	if (GetFocus() == Control && !(SendMessageW(Control, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
	{
		DrawFocusRect(Dc, &R);
	}
	SelectObject(Dc, Font);
}

static BOOL Dark__IsCheckbox(HWND Control)
{
	WCHAR Class[16];
	GetClassNameW(Control, Class, 16);
	LONG Type = GetWindowLongW(Control, GWL_STYLE) & BS_TYPEMASK;
	return lstrcmpiW(Class, L"Button") == 0 && (Type == BS_CHECKBOX || Type == BS_AUTOCHECKBOX);
}

static LRESULT CALLBACK Dark__DialogProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam, UINT_PTR Id, DWORD_PTR Ref)
{
	if (gDark)
	{
		if (Message == WM_CTLCOLORDLG || Message == WM_CTLCOLORSTATIC || Message == WM_CTLCOLORBTN ||
			Message == WM_CTLCOLOREDIT || Message == WM_CTLCOLORLISTBOX)
		{
			COLORREF Back = DARK_BACK;
			if (Message == WM_CTLCOLOREDIT || Message == WM_CTLCOLORLISTBOX) Back = DARK_FIELD;
			HDC Dc = (HDC)WParam;
			SetTextColor(Dc, DARK_TEXT);
			SetBkColor(Dc, Back);
			SetDCBrushColor(Dc, Back);
			return (LRESULT)GetStockObject(DC_BRUSH);
		}
		if (Message == WM_NOTIFY)
		{
			NMHDR* Header = (NMHDR*)LParam;
			if (Header->code == NM_CUSTOMDRAW && Dark__IsCheckbox(Header->hwndFrom))
			{
				NMCUSTOMDRAW* Draw = (NMCUSTOMDRAW*)LParam;
				if (Draw->dwDrawStage == CDDS_PREPAINT)
				{
					Dark__DrawCheckbox(Header->hwndFrom, Draw->hdc);
					return CDRF_SKIPDEFAULT;
				}
			}
		}
	}
	return DefSubclassProc(Window, Message, WParam, LParam);
}

// the system border of edit boxes is thick and almost white in the dark mode, so it is painted over
static LRESULT CALLBACK Dark__EditProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam, UINT_PTR Id, DWORD_PTR Ref)
{
	LRESULT Result = DefSubclassProc(Window, Message, WParam, LParam);
	if (!gDark) return Result;

	if (Message == WM_SETFOCUS || Message == WM_KILLFOCUS || Message == WM_ENABLE)
	{
		RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_FRAME);
	}
	else if (Message == WM_NCPAINT)
	{
		RECT Outer, Inner;
		GetWindowRect(Window, &Outer);
		GetClientRect(Window, &Inner);
		MapWindowPoints(Window, NULL, (POINT*)&Inner, 2);
		OffsetRect(&Inner, -Outer.left, -Outer.top);
		OffsetRect(&Outer, -Outer.left, -Outer.top);
		int Border = Inner.left; // left side never has a scrollbar
		if (Border > 0)
		{
			HDC Dc = GetWindowDC(Window);
			SetDCBrushColor(Dc, GetFocus() == Window ? DARK_ACCENT : DARK_LINE);
			FrameRect(Dc, &Outer, (HBRUSH)GetStockObject(DC_BRUSH));
			for (int i = 1; i < Border; i++)
			{
				InflateRect(&Outer, -1, -1);
				SetDCBrushColor(Dc, IsWindowEnabled(Window) ? DARK_FIELD : DARK_BACK);
				FrameRect(Dc, &Outer, (HBRUSH)GetStockObject(DC_BRUSH));
			}
			ReleaseDC(Window, Dc);
		}
	}
	return Result;
}

typedef HRESULT (WINAPI* Dark__SetThemeFn)(HWND, LPCWSTR, LPCWSTR);

static BOOL CALLBACK Dark__Child(HWND Control, LPARAM Param)
{
	Dark__SetThemeFn SetTheme = (Dark__SetThemeFn)Param;
	WCHAR Class[32];
	GetClassNameW(Control, Class, 32);
	if (lstrcmpiW(Class, L"Button") == 0 && (GetWindowLongW(Control, GWL_STYLE) & BS_TYPEMASK) == BS_GROUPBOX)
	{
		SetWindowSubclass(Control, Dark__GroupProc, 1, 0);
	}
	else if (lstrcmpiW(Class, PROGRESS_CLASSW) == 0)
	{
		SetTheme(Control, gDark ? L"" : NULL, gDark ? L"" : NULL);
		SendMessageW(Control, PBM_SETBKCOLOR, 0, (LPARAM)(gDark ? DARK_FIELD : CLR_DEFAULT));
	}
	else if (lstrcmpiW(Class, L"Edit") == 0 && !(GetWindowLongW(Control, GWL_STYLE) & WS_VSCROLL))
	{
		// without the theme there is no hover animation which would bring the system border back
		SetWindowSubclass(Control, Dark__EditProc, 1, 0);
		SetTheme(Control, gDark ? L"" : NULL, gDark ? L"" : NULL);
	}
	else
	{
		LPCWSTR Name = lstrcmpiW(Class, L"ComboBox") == 0 ? L"DarkMode_CFD" : L"DarkMode_Explorer";
		SetTheme(Control, gDark ? Name : NULL, NULL);
	}
	return TRUE;
}

// tooltips are popup windows owned by the dialog, not its children, so they are found separately
static BOOL CALLBACK Dark__Tooltip(HWND Popup, LPARAM Param)
{
	WCHAR Class[32];
	GetClassNameW(Popup, Class, 32);
	if (lstrcmpiW(Class, TOOLTIPS_CLASSW) == 0 && GetWindow(Popup, GW_OWNER) == (HWND)Param)
	{
		HMODULE Theme = GetModuleHandleW(L"uxtheme.dll");
		Dark__SetThemeFn SetTheme = (Dark__SetThemeFn)GetProcAddress(Theme, "SetWindowTheme");
		if (SetTheme)
		{
			// themed tooltips ignore custom colors, so the theme is turned off in the dark mode
			SetTheme(Popup, gDark ? L"" : NULL, gDark ? L"" : NULL);
			SendMessageW(Popup, TTM_SETTIPBKCOLOR, gDark ? DARK_FIELD : GetSysColor(COLOR_INFOBK), 0);
			SendMessageW(Popup, TTM_SETTIPTEXTCOLOR, gDark ? DARK_TEXT : GetSysColor(COLOR_INFOTEXT), 0);
			RECT Margin = { 0 };
			if (gDark) SetRect(&Margin, 6, 4, 6, 4);
			SendMessageW(Popup, TTM_SETMARGIN, 0, (LPARAM)&Margin);
		}
	}
	return TRUE;
}

// call after all controls are created, and again after gDark is changed
static void Dark_Apply(HWND Window)
{
	HMODULE Theme = LoadLibraryW(L"uxtheme.dll");
	HMODULE Dwm = LoadLibraryW(L"dwmapi.dll");
	if (!Theme || !Dwm) return;

	// not documented: dark drop down lists and their scrollbars (Windows 10 1903 and newer)
	int (WINAPI* SetAppMode)(int) = (int (WINAPI*)(int))GetProcAddress(Theme, MAKEINTRESOURCEA(135));
	if (SetAppMode) SetAppMode(gDark ? 2 : 0);

	HRESULT (WINAPI* SetAttribute)(HWND, DWORD, LPCVOID, DWORD) =
		(HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD))GetProcAddress(Dwm, "DwmSetWindowAttribute");
	BOOL Dark = gDark;
	if (SetAttribute) SetAttribute(Window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &Dark, sizeof(Dark));

	SetWindowSubclass(Window, Dark__DialogProc, 1, 0);
	Dark__SetThemeFn SetTheme = (Dark__SetThemeFn)GetProcAddress(Theme, "SetWindowTheme");
	if (SetTheme) EnumChildWindows(Window, Dark__Child, (LPARAM)SetTheme);
	EnumThreadWindows(GetCurrentThreadId(), Dark__Tooltip, (LPARAM)Window);
	RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
}

// sun: disc and 8 rays, drawn 4x larger and scaled down for smooth edges
static void Dark__Sun(HDC Dc, int X, int Y, int H, COLORREF Back)
{
	int S = H * 4;
	HDC Mem = CreateCompatibleDC(Dc);
	HBITMAP Bitmap = CreateCompatibleBitmap(Dc, S, S);
	HGDIOBJ OldBitmap = SelectObject(Mem, Bitmap);
	RECT All = { 0, 0, S, S };
	Dark__Fill(Mem, &All, Back);

	LOGBRUSH Yellow = { BS_SOLID, RGB(255, 200, 40), 0 };
	HPEN Ray = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND, S / 11, &Yellow, 0, NULL);
	HGDIOBJ OldPen = SelectObject(Mem, Ray);
	int C = S / 2;
	int A = S * 33 / 100, B = S * 44 / 100;     // ray start and end, straight
	int Da = A * 707 / 1000, Db = B * 707 / 1000; // same on diagonals
	static const int Dir[8][2] = { {1,0}, {1,1}, {0,1}, {-1,1}, {-1,0}, {-1,-1}, {0,-1}, {1,-1} };
	for (int i = 0; i < 8; i++)
	{
		int From = (i & 1) ? Da : A, To = (i & 1) ? Db : B;
		MoveToEx(Mem, C + Dir[i][0] * From, C + Dir[i][1] * From, NULL);
		LineTo(Mem, C + Dir[i][0] * To, C + Dir[i][1] * To);
	}

	SelectObject(Mem, GetStockObject(NULL_PEN));
	HGDIOBJ OldBrush = SelectObject(Mem, GetStockObject(DC_BRUSH));
	SetDCBrushColor(Mem, Yellow.lbColor);
	int Radius = S * 22 / 100;
	Ellipse(Mem, C - Radius, C - Radius, C + Radius + 1, C + Radius + 1);

	int OldMode = SetStretchBltMode(Dc, HALFTONE);
	SetBrushOrgEx(Dc, 0, 0, NULL);
	StretchBlt(Dc, X, Y, H, H, Mem, 0, 0, S, S, SRCCOPY);
	SetStretchBltMode(Dc, OldMode);

	SelectObject(Mem, OldBrush);
	SelectObject(Mem, OldPen);
	SelectObject(Mem, OldBitmap);
	DeleteObject(Ray);
	DeleteObject(Bitmap);
	DeleteDC(Mem);
}

// theme button: moon in the light theme, sun in the dark one
static void Dark_DrawButton(HDC Dc, const RECT* R)
{
	COLORREF Back = gDark ? DARK_BACK : GetSysColor(COLOR_BTNFACE);
	Dark__Fill(Dc, R, Back);
	int H = R->bottom - R->top;
	int X = (R->left + R->right - H) / 2, Y = R->top;
	if (gDark)
	{
		Dark__Sun(Dc, X, Y, H, Back);
		return;
	}

	// moon
	int In = H / 10;
	HGDIOBJ Pen = SelectObject(Dc, GetStockObject(NULL_PEN));
	HGDIOBJ Brush = SelectObject(Dc, GetStockObject(DC_BRUSH));
	SetDCBrushColor(Dc, RGB(70, 70, 110));
	Ellipse(Dc, X + In, Y + In, X + H - In + 1, Y + H - In + 1);
	SetDCBrushColor(Dc, Back);
	Ellipse(Dc, X + H / 3, Y, X + H + H / 5, Y + H * 2 / 3);
	SelectObject(Dc, Pen);
	SelectObject(Dc, Brush);
}
