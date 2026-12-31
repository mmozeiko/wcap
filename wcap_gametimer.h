#pragma once

// State of the recording that wcap shares with the in-game timer layer (wcap_layer.dll)
#define WCAP_GAMETIMER_NAME  L"Local\\wcap_gametimer"
#define WCAP_GAMETIMER_MAGIC 0x38544757u
// event that exists while the layer is loaded in a process that presents frames, %lu = process id
#define WCAP_GAMELAYER_NAME  L"Local\\wcap_layer_%lu"

typedef struct
{
	unsigned Magic;
	volatile long Seq;              // odd while wcap is writing
	int Recording;
	int Paused;
	unsigned long long StartTick;   // GetTickCount64
	unsigned long long PausedMs;    // finished pauses
	unsigned long long PauseTick;   // start of the current pause
	unsigned long long Heartbeat;
	wchar_t Suffix[96];             // limit and file size, the same text the burned timer uses
	unsigned long TargetPid;        // process that has to draw the timer, 0 = nobody
	int Amber;                      // pause, muted microphone, limit almost reached
	unsigned FontPx;                // the same font size as the timer window has
	unsigned TextColor, OverColor, BackColor; // COLORREF, colors of the timer window
	unsigned Margin;                // distance of the box from the left and top of the client area
	unsigned ClientWidth;           // client area of the game window on screen, 0 = unknown
	int Clean;                      // wcap covers the timer in the video, so frames have to be numbered
	unsigned Corner;                // bit 0 = right, bit 1 = bottom
	wchar_t Clock[12];               // local time "HH:MM:SS" for the second line, empty = no clock
}
WcapGameTimer;

// Clean pixels of the game frame under the timer (copied before the timer is drawn), written by the layer.
// The last few frames are kept with the time of their present, wcap takes the one that matches the captured frame.
// BGRA, rows of Width pixels
#define WCAP_PATCH_NAME  L"Local\\wcap_gamepatch_v4"
#define WCAP_PATCH_MAX_W 1600
#define WCAP_PATCH_MAX_H 160
#define WCAP_PATCH_SLOTS 8

// Frame number drawn into the top padding of the box, so that wcap can take the patch of exactly the captured frame:
// cells of 2x2 pixels, white = 1: cell 0 is white, cell 1 black, then 16 bits of the number (lowest first), then their parity
#define WCAP_MARK_X     2
#define WCAP_MARK_Y     1
#define WCAP_MARK_CELLS 19

typedef struct
{
	volatile long Seq;              // odd while the layer is writing
	unsigned long Pid;
	unsigned long long Tick;
	unsigned long long Qpc;         // QueryPerformanceCounter when the game presented this frame
	unsigned Frame;                 // number drawn into this frame
	unsigned X, Y, Width, Height;   // position of the box in the game image
	unsigned ImageWidth, ImageHeight;
	unsigned Pixels[WCAP_PATCH_MAX_W * WCAP_PATCH_MAX_H];
}
WcapPatchSlot;

typedef struct
{
	WcapPatchSlot Slot[WCAP_PATCH_SLOTS];
}
WcapGamePatch;
