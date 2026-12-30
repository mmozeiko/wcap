#pragma once

#include "wcap.h"
#include <d3d11.h>

//
// Glyph atlas for the recording timer, shared by the timer window on screen and the timer burned into the video.
//
// GDI is used only once, in TimerAtlas_Create: every character that can appear in the timer line is drawn into one bitmap, which becomes an
// immutable texture (nothing is uploaded to it later). After that a line of text is made on the GPU: TimerAtlas_Compose copies background
// cells and glyph cells into the destination texture with CopySubresourceRegion. No DrawText, no GdiFlush, no UpdateSubresource,
// no CreateTexture2D when the text changes, so changing a second costs a few small GPU copies.
//
// The atlas has two rows of cells: normal text color and "over" color (planned time almost over, pause). Cells include the background color,
// so the result is an opaque box (the text is antialiased against the background color when the atlas is made).
// Colors are fixed when the atlas is created.
//
// Characters: digits, : . / space - %, MB, PAUSED, MIC OFF and the Russian MB / PAUSED (МБ, ПАУЗА). A character that is not in the atlas
// takes the width of a space and shows only the background.
//

#define TIMER_ATLAS_MAX_GLYPHS 64
#define TIMER_ATLAS_BG_WIDTH   64   // width of the background cell, it is repeated to fill the box

typedef struct
{
	WCHAR Ch;
	int X;   // position of the cell in the atlas
	int W;   // width of the cell, also advance of the character
}
TimerAtlasGlyph;

typedef struct
{
	ID3D11Texture2D* Texture;   // immutable, row 0 = normal color, row 1 = "over" color, every row is CellH high; background cell at X = 0
	int CellH;                  // height of every cell and of the box, even
	int PadX;                   // space at the left and right of the text
	int PadY;                   // space above and below the text
	int SpaceW;
	int Baseline;               // of the text, from the top of the cell
	int DigitTop;               // top of the digits, from the top of the cell
	int Em;                     // font size in pixels
	int MaxLineW;               // width of the longest line that can happen (even), the fixed size for the box
	int GlyphCount;
	TimerAtlasGlyph Glyph[TIMER_ATLAS_MAX_GLYPHS];
}
TimerAtlas;

// Font is the font of the text (it is selected into a temporary DC). Device is the device that will use the atlas.
static BOOL TimerAtlas_Create(TimerAtlas* Atlas, ID3D11Device* Device, HFONT Font, COLORREF TextColor, COLORREF OverColor, COLORREF BackColor);
static void TimerAtlas_Release(TimerAtlas* Atlas);

// width of the text without padding
static int TimerAtlas_TextWidth(const TimerAtlas* Atlas, LPCWSTR Text);

// width of the whole box for the text: text and padding on both sides, even
static int TimerAtlas_LineWidth(const TimerAtlas* Atlas, LPCWSTR Text);

// Makes the box with text in the top left corner of Dst: Width x Height pixels, nothing outside is touched.
// Width must not be bigger than Dst, Height is limited to CellH. Context must be locked by the caller if it is shared with other threads
static void TimerAtlas_Compose(const TimerAtlas* Atlas, ID3D11DeviceContext* Context, ID3D11Texture2D* Dst, LPCWSTR Text, BOOL Over, int Width, int Height);

// where the main line starts when the clock line (atlas Small) is above it
static int TimerAtlas_ClockTop(const TimerAtlas* Atlas, const TimerAtlas* Small)
{
	// small gap between the digits of the two lines, the empty space of both fonts overlaps
	const int Top = Small->Baseline + Atlas->Em * 9 / 20 - Atlas->DigitTop;
	return Top > 0 ? Top : 0;
}

// height of the box with the clock line, even
static int TimerAtlas_ClockHeight(const TimerAtlas* Atlas, const TimerAtlas* Small)
{
	return (TimerAtlas_ClockTop(Atlas, Small) + Atlas->CellH + 1) & ~1;
}

// width of the box for both lines, even
static int TimerAtlas_ClockWidth(const TimerAtlas* Atlas, const TimerAtlas* Small, LPCWSTR Text, LPCWSTR Clock)
{
	int Width = TimerAtlas_LineWidth(Atlas, Text);
	if (Small->Texture)
	{
		int Other = (2 * Atlas->PadX + TimerAtlas_TextWidth(Small, Clock) + 1) & ~1;
		if (Other > Width) Width = Other;
	}
	return Width;
}

// makes the whole box: clock line on top, main line under it. Width and Height are the size of the box
static void TimerAtlas_ComposeClock(const TimerAtlas* Atlas, const TimerAtlas* Small, ID3D11DeviceContext* Context, ID3D11Texture2D* Dst, LPCWSTR Text, LPCWSTR Clock, BOOL Over, int Width, int Height);

// local time of the computer (the time zone set in Windows), "HH:MM:SS"
static void TimerClock_Format(WCHAR Out[12])
{
	SYSTEMTIME Time;
	GetLocalTime(&Time);
	_snwprintf(Out, 12, L"%02u:%02u:%02u", (unsigned)Time.wHour, (unsigned)Time.wMinute, (unsigned)Time.wSecond);
	Out[11] = 0;
}

//
// implementation
//

static int TimerAtlas__Find(const TimerAtlas* Atlas, WCHAR Ch)
{
	for (int i = 0; i < Atlas->GlyphCount; i++)
	{
		if (Atlas->Glyph[i].Ch == Ch)
		{
			return i;
		}
	}
	return -1;
}

int TimerAtlas_TextWidth(const TimerAtlas* Atlas, LPCWSTR Text)
{
	int Width = 0;
	for (; *Text; Text++)
	{
		int i = TimerAtlas__Find(Atlas, *Text);
		Width += i >= 0 ? Atlas->Glyph[i].W : Atlas->SpaceW;
	}
	return Width;
}

int TimerAtlas_LineWidth(const TimerAtlas* Atlas, LPCWSTR Text)
{
	int Width = 2 * Atlas->PadX + TimerAtlas_TextWidth(Atlas, Text);
	return (Width + 1) & ~1;
}

void TimerAtlas_Release(TimerAtlas* Atlas)
{
	if (Atlas->Texture)
	{
		ID3D11Texture2D_Release(Atlas->Texture);
		Atlas->Texture = NULL;
	}
}

BOOL TimerAtlas_Create(TimerAtlas* Atlas, ID3D11Device* Device, HFONT Font, COLORREF TextColor, COLORREF OverColor, COLORREF BackColor)
{
	ZeroMemory(Atlas, sizeof(*Atlas));

	HDC Dc = CreateCompatibleDC(NULL);
	if (Dc == NULL)
	{
		return FALSE;
	}
	HFONT OldFont = (HFONT)SelectObject(Dc, Font);

	TEXTMETRICW Metrics;
	int TextH = GetTextMetricsW(Dc, &Metrics) ? (int)Metrics.tmHeight : 16;
	if (TextH < 8) TextH = 8;
	const int PadY = TextH / 4;
	Atlas->PadX = TextH / 2;
	Atlas->PadY = PadY;
	Atlas->Em = TextH - (int)Metrics.tmInternalLeading;
	Atlas->Baseline = PadY + (int)Metrics.tmAscent;
	Atlas->DigitTop = Atlas->Baseline - Atlas->Em * 7 / 10;   // digits of Segoe UI are 0.7 of the font size high
	Atlas->CellH = (TextH + 2 * PadY + 1) & ~1;

	// characters that can appear in the line: time, limit, size, PAUSED, MIC OFF, both languages
	static const WCHAR Chars[] = L"0123456789:./ -%MBPAUSEDICOF\u041C\u0411\u041F\u0410\u0423\u0417";

	int Total = TIMER_ATLAS_BG_WIDTH;
	for (const WCHAR* p = Chars; *p; p++)
	{
		if (Atlas->GlyphCount >= TIMER_ATLAS_MAX_GLYPHS || TimerAtlas__Find(Atlas, *p) >= 0)
		{
			continue;
		}
		SIZE Size;
		int W = GetTextExtentPoint32W(Dc, p, 1, &Size) ? (int)Size.cx : TextH / 2;
		if (W < 1) W = 1;
		Atlas->Glyph[Atlas->GlyphCount].Ch = *p;
		Atlas->Glyph[Atlas->GlyphCount].X = Total;
		Atlas->Glyph[Atlas->GlyphCount].W = W;
		Atlas->GlyphCount++;
		Total += W;
	}
	{
		int i = TimerAtlas__Find(Atlas, L' ');
		Atlas->SpaceW = i >= 0 ? Atlas->Glyph[i].W : TextH / 3;
	}

	// widest line: every digit as the widest digit, both languages, everything that can be in the line at once
	{
		int Digit = 0;
		for (WCHAR d = L'0'; d <= L'9'; d++)
		{
			int i = TimerAtlas__Find(Atlas, d);
			if (i >= 0 && Atlas->Glyph[i].W > Digit) Digit = Atlas->Glyph[i].W;
		}
		const int Sp = Atlas->SpaceW;
		const int Colon = TimerAtlas_TextWidth(Atlas, L":");
		const int Dot = TimerAtlas_TextWidth(Atlas, L".");
		const int Slash = TimerAtlas_TextWidth(Atlas, L"/");
		int Time = 6 * Digit + 2 * Colon;
		int Limit = Sp + Slash + Sp + Time;
		int Pause = TimerAtlas_TextWidth(Atlas, L"PAUSED");
		int PauseRu = TimerAtlas_TextWidth(Atlas, L"\u041F\u0410\u0423\u0417\u0410");
		if (PauseRu > Pause) Pause = PauseRu;
		int Mic = TimerAtlas_TextWidth(Atlas, L"MIC OFF");
		int Mb = TimerAtlas_TextWidth(Atlas, L"MB");
		int MbRu = TimerAtlas_TextWidth(Atlas, L"\u041C\u0411");
		if (MbRu > Mb) Mb = MbRu;
		int Size1 = 7 * Digit + Dot + Digit;
		int Size = Size1 + Sp + Slash + Sp + Size1 + Sp + Mb;
		int Line = Time + Limit + 3 * Sp + Pause + 3 * Sp + Mic + 3 * Sp + Size;
		Atlas->MaxLineW = (2 * Atlas->PadX + Line + 1) & ~1;
	}

	// draw everything once
	const int AtlasW = Total;
	const int AtlasH = 2 * Atlas->CellH;
	BITMAPINFO Info =
	{
		.bmiHeader =
		{
			.biSize = sizeof(BITMAPINFOHEADER),
			.biWidth = AtlasW,
			.biHeight = -AtlasH,   // top-down
			.biPlanes = 1,
			.biBitCount = 32,
			.biCompression = BI_RGB,
		},
	};
	uint32_t* Bits = NULL;
	HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void**)&Bits, NULL, 0);
	if (Bitmap == NULL)
	{
		SelectObject(Dc, OldFont);
		DeleteDC(Dc);
		return FALSE;
	}
	HBITMAP OldBitmap = (HBITMAP)SelectObject(Dc, Bitmap);

	RECT All = { 0, 0, AtlasW, AtlasH };
	HBRUSH Back = CreateSolidBrush(BackColor);
	FillRect(Dc, &All, Back);
	DeleteObject(Back);

	SetBkMode(Dc, TRANSPARENT);
	for (int Row = 0; Row < 2; Row++)
	{
		SetTextColor(Dc, Row ? OverColor : TextColor);
		for (int i = 0; i < Atlas->GlyphCount; i++)
		{
			WCHAR Ch = Atlas->Glyph[i].Ch;
			if (Ch != L' ')
			{
				TextOutW(Dc, Atlas->Glyph[i].X, Row * Atlas->CellH + PadY, &Ch, 1);
			}
		}
	}
	GdiFlush();

	// GDI leaves alpha at zero, the box is opaque
	for (size_t i = 0, Count = (size_t)AtlasW * AtlasH; i < Count; i++)
	{
		Bits[i] |= 0xFF000000u;
	}

	D3D11_TEXTURE2D_DESC Desc =
	{
		.Width = (UINT)AtlasW,
		.Height = (UINT)AtlasH,
		.MipLevels = 1,
		.ArraySize = 1,
		.Format = DXGI_FORMAT_B8G8R8A8_UNORM,
		.SampleDesc = { 1, 0 },
		.Usage = D3D11_USAGE_IMMUTABLE,
		.BindFlags = D3D11_BIND_SHADER_RESOURCE,
	};
	D3D11_SUBRESOURCE_DATA Data = { .pSysMem = Bits, .SysMemPitch = (UINT)AtlasW * 4 };
	HRESULT hr = ID3D11Device_CreateTexture2D(Device, &Desc, &Data, &Atlas->Texture);

	SelectObject(Dc, OldBitmap);
	DeleteObject(Bitmap);
	SelectObject(Dc, OldFont);
	DeleteDC(Dc);

	if (FAILED(hr))
	{
		Atlas->Texture = NULL;
		return FALSE;
	}
	return TRUE;
}

static void TimerAtlas__ComposeAt(const TimerAtlas* Atlas, ID3D11DeviceContext* Context, ID3D11Texture2D* Dst, LPCWSTR Text, BOOL Over, int Width, int Height, int Top, int Left)
{
	if (Atlas->Texture == NULL || Width <= 0 || Height <= 0)
	{
		return;
	}
	const int H = Height < Atlas->CellH ? Height : Atlas->CellH;
	const int Row = Over ? Atlas->CellH : 0;

	// background first, the whole box
	for (int x = 0; x < Width; x += TIMER_ATLAS_BG_WIDTH)
	{
		int W = Width - x < TIMER_ATLAS_BG_WIDTH ? Width - x : TIMER_ATLAS_BG_WIDTH;
		D3D11_BOX Box = { 0, (UINT)Row, 0, (UINT)W, (UINT)(Row + H), 1 };
		ID3D11DeviceContext_CopySubresourceRegion(Context, (ID3D11Resource*)Dst, 0, (UINT)x, (UINT)Top, 0, (ID3D11Resource*)Atlas->Texture, 0, &Box);
	}

	// then glyphs
	int x = Left;
	for (; *Text && x < Width; Text++)
	{
		int i = TimerAtlas__Find(Atlas, *Text);
		int W = i >= 0 ? Atlas->Glyph[i].W : Atlas->SpaceW;
		if (i >= 0 && *Text != L' ')
		{
			int Copy = Width - x < W ? Width - x : W;
			D3D11_BOX Box = { (UINT)Atlas->Glyph[i].X, (UINT)Row, 0, (UINT)(Atlas->Glyph[i].X + Copy), (UINT)(Row + H), 1 };
			ID3D11DeviceContext_CopySubresourceRegion(Context, (ID3D11Resource*)Dst, 0, (UINT)x, (UINT)Top, 0, (ID3D11Resource*)Atlas->Texture, 0, &Box);
		}
		x += W;
	}
}

void TimerAtlas_Compose(const TimerAtlas* Atlas, ID3D11DeviceContext* Context, ID3D11Texture2D* Dst, LPCWSTR Text, BOOL Over, int Width, int Height)
{
	TimerAtlas__ComposeAt(Atlas, Context, Dst, Text, Over, Width, Height, 0, Atlas->PadX);
}

void TimerAtlas_ComposeClock(const TimerAtlas* Atlas, const TimerAtlas* Small, ID3D11DeviceContext* Context, ID3D11Texture2D* Dst, LPCWSTR Text, LPCWSTR Clock, BOOL Over, int Width, int Height)
{
	// main line first, then the rows of the clock cell that end just above the digits of the main line
	const int Top = TimerAtlas_ClockTop(Atlas, Small);
	int ClockRows = Top + Atlas->DigitTop - 1;
	if (ClockRows > Height) ClockRows = Height;
	TimerAtlas__ComposeAt(Atlas, Context, Dst, Text, Over, Width, Height - Top, Top, Atlas->PadX);
	// clock in the middle of the box, follows its width
	int Left = (Width - TimerAtlas_TextWidth(Small, Clock)) / 2;
	if (Left < 0) Left = 0;
	TimerAtlas__ComposeAt(Small, Context, Dst, Clock, Over, Width, ClockRows, 0, Left);
}
