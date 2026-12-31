#pragma once

#include "wcap.h"
#include <d3d11.h>

#include "wcap_yuv_convert.h"
#include "wcap_timer_atlas.h"

//
// Burns the recording timer into the video frames ("Record Timer in Video").
//
// The timer window on screen is hidden from capture, so it can never get into the video by itself.
// The text is made from a glyph atlas (wcap_timer_atlas.h): GDI is used only once, when the encoder starts. A changed text is
// a few small GPU copies into a fixed texture ("tile"), nothing is drawn with GDI, uploaded from the CPU or created while recording.
//
// WCAP_TIMER_YUV_OVERLAY = 1 (default): the tile is converted to YUV once per text change (once per second) and copied over the top left corner
// of the already converted frame. The encoder keeps a clean converted frame, so a repeated frame (static screen, pause) costs one copy of the
// frame and one small copy of the timer instead of resize + convert of the whole frame.
// WCAP_TIMER_YUV_OVERLAY = 0: old order, the tile is copied over the resized BGRA frame before the whole frame is converted
// (use it if the video driver does not accept copies into a part of NV12 / P010 texture).
//
// The box is opaque and only grows (high-water width), so drawing it again over the same picture gives the same result.
//
// Elapsed time comes from the video slot that is being emitted, so the number always matches the video timeline
// exactly (pauses are cut out of the video, so they are not counted). Everything after the elapsed time
// ("/ 05:00   3.1 / 20.0 MB") is set by the UI thread through TimerBurn_SetInfo. Colors are those the encoder was started with
// (they are part of the atlas), colors passed to TimerBurn_SetInfo are not used.
//

#ifndef WCAP_TIMER_YUV_OVERLAY
#define WCAP_TIMER_YUV_OVERLAY 1
#endif

typedef struct
{
	SRWLOCK Lock;               // protects Enabled, Suffix, Over and colors (UI thread writes, encoder thread reads)
	BOOL Enabled;

	// shared with UI thread
	WCHAR Suffix[96];
	BOOL Over;
	COLORREF TextColor;
	COLORREF OverColor;
	COLORREF BackColor;

	// encoder thread only
	uint32_t OutWidth;
	uint32_t OutHeight;
	int Margin;                 // distance from the edges of the video, even
	DWORD Corner;               // bit 0 = right, bit 1 = bottom, set before TimerBurn_Create
	BOOL YuvOverlay;            // timer goes over converted frame (see above)
	TimerAtlas Atlas;
	BOOL ShowClock;             // second line with local time, set before TimerBurn_Create
	TimerAtlas Small;           // font of the clock line
	WCHAR RenderedClock[12];
	ID3D11Texture2D* Tile;      // BGRA, box with the text in the top left corner, fixed size
	uint32_t Width;             // size of the tile (even), 0 when the video is too small for a timer
	uint32_t Height;
	uint32_t ActiveWidth;       // width of the box now, only grows
	YuvConvert TileConvert;     // YuvOverlay only: tile -> YUV
	YuvConvertOutput TileOut;
	BOOL TileValid;
	WCHAR Rendered[160];        // what the tile shows now
	BOOL RenderedOver;
}
TimerBurn;

static BOOL TimerBurn_Create(TimerBurn* Burn, ID3D11Device* Device, uint32_t OutWidth, uint32_t OutHeight, COLORREF TextColor, COLORREF OverColor, COLORREF BackColor, YuvColorSpace ColorSpace, bool ImprovedConversion, DXGI_FORMAT YuvFormat);
static void TimerBurn_Destroy(TimerBurn* Burn);

// text after the elapsed time, whether time is over (second color). Safe to call from any thread, does nothing when not created
static void TimerBurn_SetInfo(TimerBurn* Burn, LPCWSTR Suffix, BOOL Over, COLORREF TextColor, COLORREF OverColor, COLORREF BackColor);

// makes the tile show the timer for the video slot that is emitted now (only when the text changed). Call with D3D context locked
static void TimerBurn_Update(TimerBurn* Burn, ID3D11DeviceContext* Context, UINT64 Slot, DWORD FramerateNum, DWORD FramerateDen);

// copies the tile over Target. Call after TimerBurn_Update, with D3D context locked
static void TimerBurn_DrawBgra(TimerBurn* Burn, ID3D11DeviceContext* Context, ID3D11Texture2D* Target);   // Target: video size BGRA, before conversion
static void TimerBurn_DrawYuv(TimerBurn* Burn, ID3D11DeviceContext* Context, ID3D11Texture2D* Target);    // Target: video size NV12 / P010, after conversion

//
// implementation
//

static void TimerBurn__FormatTime(WCHAR* Out, size_t Size, ULONGLONG Sec)
{
	if (Sec >= 3600)
	{
		_snwprintf(Out, Size, L"%u:%02u:%02u", (unsigned)(Sec / 3600), (unsigned)(Sec / 60 % 60), (unsigned)(Sec % 60));
	}
	else
	{
		_snwprintf(Out, Size, L"%u:%02u", (unsigned)(Sec / 60), (unsigned)(Sec % 60));
	}
	Out[Size - 1] = 0;
}

static void TimerBurn__ReleaseResources(TimerBurn* Burn)
{
	if (Burn->YuvOverlay && Burn->Tile)
	{
		YuvConvert_Release(&Burn->TileConvert);
		YuvConvertOutput_Release(&Burn->TileOut);
	}
	if (Burn->Tile)
	{
		ID3D11Texture2D_Release(Burn->Tile);
		Burn->Tile = NULL;
	}
	TimerAtlas_Release(&Burn->Atlas);
	TimerAtlas_Release(&Burn->Small);
	Burn->Width = 0;
	Burn->Height = 0;
}

BOOL TimerBurn_Create(TimerBurn* Burn, ID3D11Device* Device, uint32_t OutWidth, uint32_t OutHeight, COLORREF TextColor, COLORREF OverColor, COLORREF BackColor, YuvColorSpace ColorSpace, bool ImprovedConversion, DXGI_FORMAT YuvFormat)
{
	// lock is already valid when zeroed, nothing else may be reset here: UI thread can be calling SetInfo
	AcquireSRWLockExclusive(&Burn->Lock);
	Burn->Suffix[0] = 0;
	Burn->Over = FALSE;
	Burn->TextColor = TextColor;
	Burn->OverColor = OverColor;
	Burn->BackColor = BackColor;
	ReleaseSRWLockExclusive(&Burn->Lock);

	Burn->OutWidth = OutWidth;
	Burn->OutHeight = OutHeight;
	Burn->YuvOverlay = WCAP_TIMER_YUV_OVERLAY ? TRUE : FALSE;
	Burn->Tile = NULL;
	Burn->Width = 0;
	Burn->Height = 0;
	Burn->ActiveWidth = 0;
	Burn->TileValid = FALSE;
	Burn->Rendered[0] = 0;
	Burn->RenderedOver = FALSE;
	ZeroMemory(&Burn->Atlas, sizeof(Burn->Atlas));
	ZeroMemory(&Burn->Small, sizeof(Burn->Small));
	Burn->RenderedClock[0] = 0;

	int FontHeight = (int)(OutHeight / 45);
	if (FontHeight < 16) FontHeight = 16;
	if (FontHeight > 64) FontHeight = 64;
	Burn->Margin = ((int)(OutHeight / 100) + 8) & ~1;

	HFONT Font = CreateFontW(-FontHeight, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
		OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
	if (Font == NULL)
	{
		return FALSE;
	}
	BOOL AtlasOk = TimerAtlas_Create(&Burn->Atlas, Device, Font, TextColor, OverColor, BackColor);
	DeleteObject(Font);
	if (!AtlasOk)
	{
		return FALSE;
	}
	int BoxHeight = Burn->Atlas.CellH;
	if (Burn->ShowClock)
	{
		HFONT SmallFont = CreateFontW(-(FontHeight * 7 / 10), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
			OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
		if (SmallFont && TimerAtlas_Create(&Burn->Small, Device, SmallFont, TextColor, OverColor, BackColor))
		{
			BoxHeight = TimerAtlas_ClockHeight(&Burn->Atlas, &Burn->Small);
		}
		if (SmallFont) DeleteObject(SmallFont);
	}

	// fixed size of the tile: the longest line that can happen, cut to what fits into the video (even sizes, YUV needs them)
	int AvailW = (int)OutWidth - 2 * Burn->Margin;
	int AvailH = (int)OutHeight - 2 * Burn->Margin;
	int W = Burn->Atlas.MaxLineW < AvailW ? Burn->Atlas.MaxLineW : AvailW;
	int H = BoxHeight < AvailH ? BoxHeight : AvailH;
	W &= ~1;
	H &= ~1;

	if (W >= 2 && H >= 2)
	{
		D3D11_TEXTURE2D_DESC Desc =
		{
			.Width = (UINT)W,
			.Height = (UINT)H,
			.MipLevels = 1,
			.ArraySize = 1,
			.Format = DXGI_FORMAT_B8G8R8A8_UNORM,
			.SampleDesc = { 1, 0 },
			.Usage = D3D11_USAGE_DEFAULT,
			.BindFlags = D3D11_BIND_SHADER_RESOURCE,
		};
		if (FAILED(ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Burn->Tile)))
		{
			Burn->Tile = NULL;
			TimerBurn__ReleaseResources(Burn);
			return FALSE;
		}
		Burn->Width = (uint32_t)W;
		Burn->Height = (uint32_t)H;

		if (Burn->YuvOverlay)
		{
			YuvConvert_Create(&Burn->TileConvert, Device, Burn->Tile, (uint32_t)W, (uint32_t)H, ColorSpace, ImprovedConversion);
			YuvConvertOutput_Create(&Burn->TileOut, Device, (uint32_t)W, (uint32_t)H, YuvFormat);
		}
	}

	Log(L"TimerBurn: atlas %d glyphs, cell height %d, tile %ux%u, margin %d, overlay over %ls frame", Burn->Atlas.GlyphCount, Burn->Atlas.CellH,
		(unsigned)Burn->Width, (unsigned)Burn->Height, Burn->Margin, Burn->YuvOverlay ? L"YUV" : L"BGRA");

	AcquireSRWLockExclusive(&Burn->Lock);
	Burn->Enabled = TRUE;
	ReleaseSRWLockExclusive(&Burn->Lock);
	return TRUE;
}

void TimerBurn_Destroy(TimerBurn* Burn)
{
	AcquireSRWLockExclusive(&Burn->Lock);
	BOOL Was = Burn->Enabled;
	Burn->Enabled = FALSE;
	ReleaseSRWLockExclusive(&Burn->Lock);

	if (!Was)
	{
		return;
	}
	TimerBurn__ReleaseResources(Burn);
}

void TimerBurn_SetInfo(TimerBurn* Burn, LPCWSTR Suffix, BOOL Over, COLORREF TextColor, COLORREF OverColor, COLORREF BackColor)
{
	(void)TextColor;
	(void)OverColor;
	(void)BackColor;

	AcquireSRWLockExclusive(&Burn->Lock);
	if (Burn->Enabled)
	{
		lstrcpynW(Burn->Suffix, Suffix ? Suffix : L"", _countof(Burn->Suffix));
		Burn->Over = Over;
	}
	ReleaseSRWLockExclusive(&Burn->Lock);
}

void TimerBurn_Update(TimerBurn* Burn, ID3D11DeviceContext* Context, UINT64 Slot, DWORD FramerateNum, DWORD FramerateDen)
{
	WCHAR Text[160];
	BOOL Over;

	AcquireSRWLockExclusive(&Burn->Lock);
	if (!Burn->Enabled)
	{
		ReleaseSRWLockExclusive(&Burn->Lock);
		return;
	}
	ULONGLONG Sec = FramerateNum != 0 ? (ULONGLONG)(Slot * FramerateDen / FramerateNum) : 0;
	TimerBurn__FormatTime(Text, 32, Sec);
	lstrcatW(Text, Burn->Suffix);
	Over = Burn->Over;
	ReleaseSRWLockExclusive(&Burn->Lock);

	if (Burn->Tile == NULL)
	{
		return;
	}
	WCHAR Clock[12] = L"";
	if (Burn->Small.Texture)
	{
		TimerClock_Format(Clock);
	}
	// the clock is redrawn together with the main line, not on its own
	if (Burn->TileValid && Over == Burn->RenderedOver && wcscmp(Text, Burn->Rendered) == 0)
	{
		return;
	}

	// the box only grows, so it never leaves a piece of an older longer text and drawing over a repeated frame gives the same picture
	int Needed = TimerAtlas_ClockWidth(&Burn->Atlas, &Burn->Small, Text, Clock);
	if (Needed > (int)Burn->Width) Needed = (int)Burn->Width;
	if ((uint32_t)Needed > Burn->ActiveWidth) Burn->ActiveWidth = (uint32_t)Needed;

	if (Clock[0])
	{
		TimerAtlas_ComposeClock(&Burn->Atlas, &Burn->Small, Context, Burn->Tile, Text, Clock, Over, (int)Burn->ActiveWidth, (int)Burn->Height);
	}
	else
	{
		TimerAtlas_Compose(&Burn->Atlas, Context, Burn->Tile, Text, Over, (int)Burn->ActiveWidth, (int)Burn->Height);
	}
	lstrcpynW(Burn->RenderedClock, Clock, _countof(Burn->RenderedClock));
	if (Burn->YuvOverlay)
	{
		YuvConvert_Dispatch(&Burn->TileConvert, Context, &Burn->TileOut);
	}

	lstrcpynW(Burn->Rendered, Text, _countof(Burn->Rendered));
	Burn->RenderedOver = Over;
	Burn->TileValid = TRUE;
}

// left and top of the box in the video (even: 4:2:0 formats), the box grows away from its corner
static UINT TimerBurn__X(const TimerBurn* Burn)
{
	return Burn->Corner & 1 ? (UINT)((int)Burn->OutWidth - Burn->Margin - (int)Burn->ActiveWidth) & ~1u : (UINT)Burn->Margin;
}
static UINT TimerBurn__Y(const TimerBurn* Burn)
{
	return Burn->Corner & 2 ? (UINT)((int)Burn->OutHeight - Burn->Margin - (int)Burn->Height) & ~1u : (UINT)Burn->Margin;
}

void TimerBurn_DrawBgra(TimerBurn* Burn, ID3D11DeviceContext* Context, ID3D11Texture2D* Target)
{
	if (Burn->Tile == NULL || !Burn->TileValid)
	{
		return;
	}
	D3D11_BOX Source =
	{
		.left = 0,
		.top = 0,
		.right = Burn->ActiveWidth,
		.bottom = Burn->Height,
		.front = 0,
		.back = 1,
	};
	ID3D11DeviceContext_CopySubresourceRegion(Context, (ID3D11Resource*)Target, 0, TimerBurn__X(Burn), TimerBurn__Y(Burn), 0, (ID3D11Resource*)Burn->Tile, 0, &Source);
}

void TimerBurn_DrawYuv(TimerBurn* Burn, ID3D11DeviceContext* Context, ID3D11Texture2D* Target)
{
	if (Burn->Tile == NULL || !Burn->TileValid || !Burn->YuvOverlay)
	{
		return;
	}
	// 4:2:0 formats: position and size of the copied part are even (margin, tile and box widths are)
	D3D11_BOX Source =
	{
		.left = 0,
		.top = 0,
		.right = Burn->ActiveWidth,
		.bottom = Burn->Height,
		.front = 0,
		.back = 1,
	};
	ID3D11DeviceContext_CopySubresourceRegion(Context, (ID3D11Resource*)Target, 0, TimerBurn__X(Burn), TimerBurn__Y(Burn), 0, (ID3D11Resource*)Burn->TileOut.Texture, 0, &Source);
}
