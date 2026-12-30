#ifdef _WIN32
#include "wcap_gametimer.h"

// tells wcap that this process can draw the timer; the event lives as long as the process
static void Announce(void)
{
	static HANDLE Event;
	if (Event) return;
	wchar_t Name[64];
	_snwprintf(Name, 63, WCAP_GAMELAYER_NAME, GetCurrentProcessId());
	Name[63] = 0;
	Event = CreateEventW(NULL, TRUE, TRUE, Name);
}

static void Update_State(ULONGLONG Now)
{
	static WcapGameTimer* Shared;
	static ULONGLONG NextOpen;
	static int Was;
	if (!Shared && Now >= NextOpen)
	{
		NextOpen = Now + 500;
		HANDLE Map = OpenFileMappingW(FILE_MAP_READ, FALSE, WCAP_GAMETIMER_NAME);
		if (Map) Shared = (WcapGameTimer*)MapViewOfFile(Map, FILE_MAP_READ, 0, 0, sizeof(WcapGameTimer));
	}
	if (!Shared) return;
	long Seq = Shared->Seq;
	MemoryBarrier();
	WcapGameTimer T = *Shared;
	MemoryBarrier();
	if ((Seq & 1) || Seq != Shared->Seq) return; // being written, keep the previous text
	gVisible = T.Magic == WCAP_GAMETIMER_MAGIC && T.Recording && T.TargetPid == GetCurrentProcessId() && (long long)(Now - T.Heartbeat) < 5000;
	if (gVisible != Was) { Was = gVisible; Log("recording %s", gVisible ? "started" : "stopped"); }
	if (!gVisible) return;
	ULONGLONG Skip = T.PausedMs + (T.Paused && Now > T.PauseTick ? Now - T.PauseTick : 0);
	ULONGLONG Sec = Now > T.StartTick + Skip ? (Now - T.StartTick - Skip) / 1000 : 0;
	T.Suffix[95] = 0;
	wchar_t Text[160];
	static int Amber; static unsigned Px;
	gMargin = T.Margin;
	if (T.Corner != gCorner) { gCorner = T.Corner; gVersion++; }
	if (T.Clean != gClean) { gClean = T.Clean; gVersion++; }
	if (T.Amber != Amber || T.FontPx != Px || T.ClientWidth != gClientW || T.TextColor != gColor[0] || T.OverColor != gColor[1] || T.BackColor != gColor[2])
	{
		Amber = T.Amber; Px = T.FontPx; gAmber = Amber; gFontPx = Px; gClientW = T.ClientWidth;
		gColor[0] = T.TextColor; gColor[1] = T.OverColor; gColor[2] = T.BackColor; gVersion++;
	}
	if (Sec >= 3600) _snwprintf(Text, 159, L"%u:%02u:%02u%ls", (unsigned)(Sec / 3600), (unsigned)(Sec / 60 % 60), (unsigned)(Sec % 60), T.Suffix);
	else _snwprintf(Text, 159, L"%u:%02u%ls", (unsigned)(Sec / 60), (unsigned)(Sec % 60), T.Suffix);
	Text[159] = 0;
	const int TextChanged = wcscmp(Text, gText) != 0;
	if (TextChanged) { wcscpy(gText, Text); gVersion++; }
	// the clock is redrawn together with the main line, not on its own; alone only on pause (the line stands still) or when turned on / off
	T.Clock[11] = 0;
	if ((TextChanged || T.Paused || !T.Clock[0] != !gClock[0]) && wcscmp(T.Clock, gClock)) { wcscpy(gClock, T.Clock); gVersion++; }
}

static void Patch_Write(Swap* S, const uint32_t* Pixels, uint32_t Width, uint64_t Qpc, uint32_t Frame)
{
	static WcapGamePatch* Ring;
	static unsigned Next;
	if (!Ring)
	{
		HANDLE Map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(WcapGamePatch), WCAP_PATCH_NAME);
		if (Map) Ring = (WcapGamePatch*)MapViewOfFile(Map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(WcapGamePatch));
		if (!Ring) return;
	}
	if (Width > WCAP_PATCH_MAX_W || S->DrawH > WCAP_PATCH_MAX_H) return;
	int Rgba = (S->Format >= VK_FORMAT_R8G8B8A8_UNORM && S->Format <= VK_FORMAT_R8G8B8A8_SRGB) || (S->Format >= VK_FORMAT_A8B8G8R8_UNORM_PACK32 && S->Format <= VK_FORMAT_A8B8G8R8_SRGB_PACK32);
	WcapPatchSlot* P = &Ring->Slot[Next++ % WCAP_PATCH_SLOTS];
	InterlockedIncrement(&P->Seq);
	P->Qpc = Qpc;
	P->Frame = Frame;
	P->Pid = GetCurrentProcessId(); P->Tick = GetTickCount64();
	P->X = S->OutX; P->Y = S->OutY; P->Width = Width; P->Height = S->DrawH; P->ImageWidth = S->W; P->ImageHeight = S->H;
	if (!Rgba) memcpy(P->Pixels, Pixels, (size_t)Width * S->DrawH * 4);
	else for (uint32_t i = 0; i < Width * S->DrawH; i++) { uint32_t v = Pixels[i]; P->Pixels[i] = (v & 0xFF00FF00u) | (v >> 16 & 255) | (v & 255) << 16; }
	InterlockedIncrement(&P->Seq);
}

// hidden marker: 0 = the box background itself, 1 = background with green shifted by a few levels.
// green is the same byte in every 8 bit format
static void Mark_Write(uint32_t* Box, uint32_t Stride, uint32_t Frame)
{
	uint32_t Value = Frame & 0xFFFF, Parity = 0;
	for (uint32_t i = 0; i < 16; i++) Parity ^= Value >> i & 1;
	uint32_t Back = Box[0]; // corner of the padding, no text there
	uint32_t Lit = (Back >> 8 & 255) <= 247 ? Back + 0x800u : Back - 0x800u;
	for (uint32_t i = 0; i < WCAP_MARK_CELLS; i++)
	{
		int On = i == 0 ? 1 : i == 1 ? 0 : i == 18 ? (int)Parity : (int)(Value >> (i - 2) & 1);
		uint32_t* P = Box + WCAP_MARK_Y * Stride + WCAP_MARK_X + 2 * i;
		P[0] = P[1] = P[Stride] = P[Stride + 1] = On ? Lit : Back;
	}
}

// the same picture as the glyph atlas of the timer window makes (wcap_timer_atlas.h): font, padding, cell per character, colors
static uint32_t Draw_Text(Swap* S, uint32_t* Out, const wchar_t* Text)
{
	static HDC Dc; static HBITMAP Bitmap; static HFONT Font; static uint32_t* Bits; static uint32_t W, H, Px, Last;
	static int TextH;
	static HFONT SmallFont; static int SmallH, SmallAscent, Em, Ascent;
	uint32_t Want = gFontPx ? gFontPx : 16;
	if (gClientW) Want = (uint32_t)(((uint64_t)Want * S->W + gClientW / 2) / gClientW); // image stretched to the window
	if (Want < 8) Want = 8;
	if (Want > S->Scale) Want = S->Scale;
	if (!Dc || W != S->BoxW || H != S->BoxH || Px != Want)
	{
		if (Dc) { DeleteDC(Dc); DeleteObject(Bitmap); DeleteObject(Font); DeleteObject(SmallFont); }
		W = S->BoxW; H = S->BoxH; Px = Want; Last = 0;
		BITMAPINFO Info = { .bmiHeader = { .biSize = sizeof(BITMAPINFOHEADER), .biWidth = (LONG)W, .biHeight = -(LONG)H, .biPlanes = 1, .biBitCount = 32 } };
		Dc = CreateCompatibleDC(NULL);
		Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void**)&Bits, NULL, 0);
		Font = CreateFontW(-(int)Want, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
		SelectObject(Dc, Bitmap); SelectObject(Dc, Font);
		SetBkMode(Dc, TRANSPARENT);
		TEXTMETRICW M;
		TextH = GetTextMetricsW(Dc, &M) ? (int)M.tmHeight : 16;
		if (TextH < 8) TextH = 8;
		Em = TextH - (int)M.tmInternalLeading; Ascent = (int)M.tmAscent;
		SmallFont = CreateFontW(-(int)(Want * 7 / 10), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
		SelectObject(Dc, SmallFont);
		SmallH = GetTextMetricsW(Dc, &M) ? (int)M.tmHeight : 12;
		SmallAscent = (int)M.tmAscent;
		SelectObject(Dc, Font);
	}
	int PadY = TextH / 4, PadX = TextH / 2;
	S->DrawH = (uint32_t)((TextH + 2 * PadY + 1) & ~1);
	// clock line on top, the main line starts under it. At least 3 pixels above the clock: the hidden frame mark is there
	const int SmallPadY = SmallH / 4 < 3 ? 3 : SmallH / 4;
	// small gap between the digits of the two lines (digits are 0.7 of the font size high)
	int MainTop = gClock[0] ? SmallPadY + SmallAscent + Em * 9 / 20 - (PadY + Ascent - Em * 7 / 10) : 0;
	if (MainTop < 0) MainTop = 0;
	S->DrawH = (uint32_t)((MainTop + TextH + 2 * PadY + 1) & ~1);
	if (S->DrawH > H) S->DrawH = H;
	RECT All = { 0, 0, (LONG)W, (LONG)H };
	HBRUSH Back = CreateSolidBrush(gColor[2]);
	FillRect(Dc, &All, Back);
	DeleteObject(Back);
	SetTextColor(Dc, gColor[gAmber ? 1 : 0]);
	int x = PadX;
	for (const wchar_t* p = Text; *p; p++)
	{
		SIZE Size;
		if (!GetTextExtentPoint32W(Dc, p, 1, &Size)) continue;
		RECT Cell = { x, 0, x + Size.cx, (LONG)H };
		if (*p != L' ') ExtTextOutW(Dc, x, MainTop + PadY, ETO_CLIPPED, &Cell, p, 1, NULL);
		x += Size.cx;
	}
	SIZE ClockSize = { 0, 0 };
	if (gClock[0])
	{
		SelectObject(Dc, SmallFont);
		if (GetTextExtentPoint32W(Dc, gClock, (int)wcslen(gClock), &ClockSize) && PadX + ClockSize.cx > x) x = PadX + ClockSize.cx;
	}
	uint32_t Used = (uint32_t)((x + PadX + 1) & ~1);
	if (Used < Last && Last - Used < S->DrawH) Used = Last; // like the window: digits do not make the box narrower
	if (Used > W) Used = W;
	Last = Used;
	if (gClock[0])
	{
		// in the middle of the box, so it is drawn when the width is known
		int Left = ((int)Used - ClockSize.cx) / 2;
		TextOutW(Dc, Left > 0 ? Left : 0, SmallPadY, gClock, (int)wcslen(gClock));
		SelectObject(Dc, Font);
	}
	GdiFlush();
	int F = S->Format;
	int Rgba = (F >= VK_FORMAT_R8G8B8A8_UNORM && F <= VK_FORMAT_R8G8B8A8_SRGB) || (F >= VK_FORMAT_A8B8G8R8_UNORM_PACK32 && F <= VK_FORMAT_A8B8G8R8_SRGB_PACK32);
	int Ten = F >= VK_FORMAT_A2R10G10B10_UNORM_PACK32 && F <= VK_FORMAT_A2B10G10R10_UINT_PACK32;
	int TenBgr = F >= VK_FORMAT_A2B10G10R10_UNORM_PACK32; // red is in the low bits
	for (uint32_t i = 0; i < W * H; i++)
	{
		uint32_t v = Bits[i], r = v >> 16 & 255, g = v >> 8 & 255, b = v & 255;
		if (Ten)
		{
			uint32_t R = r * 1023 / 255, G = g * 1023 / 255, B = b * 1023 / 255;
			Out[i] = 0xC0000000u | (TenBgr ? B << 20 | G << 10 | R : R << 20 | G << 10 | B);
		}
		else Out[i] = 0xFF000000u | (Rgba ? b << 16 | g << 8 | r : r << 16 | g << 8 | b);
	}
	return Used;
}
#else
// offline validation build
static void Announce(void) {}
static void Mark_Write(uint32_t* Box, uint32_t Stride, uint32_t Frame) { Box[Stride + 2] = Frame; Box[2 * Stride + 39] = Frame; }
static void Patch_Write(Swap* S, const uint32_t* Pixels, uint32_t Width, uint64_t Qpc, uint32_t Frame) { (void)S; (void)Qpc; (void)Frame; static int n; if (!n++) fprintf(stderr, "patch %u %08x\n", Width, Pixels[0]); }
static void Update_State(ULONGLONG Now) { static int n; gClean = 1; gVisible = ++n > 3; gVersion = 1 + n / 7; }
static uint32_t Draw_Text(Swap* S, uint32_t* Out, const wchar_t* Text) { S->DrawH = 24; memset(Out, 255, (size_t)S->BoxW * S->DrawH * 4); return S->BoxW / 2; }
#endif
