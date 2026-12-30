#pragma once
#include "wcap.h"

// UI thread only. Keep the latest events in RAM; never write logs on the paint path.
// Enabled by the existing EncoderDiag setting. QPC timestamps are wall time, not pause-adjusted video time.
#define TIMER_DIAG_CAPACITY 8192

typedef struct
{
	LONGLONG Qpc;
	double PlaceMs, ComposeMs, PresentMs, TotalMs;
	HRESULT BufferHr, PresentHr;
	UINT Flags;
	UINT64 DiskBytes;
	WCHAR Text[96];
} TimerDiagEvent;

static TimerDiagEvent gTimerDiagEvents[TIMER_DIAG_CAPACITY];
static UINT64 gTimerDiagCount;
static BOOL gTimerDiagEnabled;
static LONGLONG gTimerDiagFrequency;
static LONGLONG gTimerDiagOrigin;

static void TimerDiag_Reset(BOOL Enabled, LONGLONG Frequency, LONGLONG Origin)
{
	gTimerDiagCount = 0;
	gTimerDiagFrequency = Frequency;
	gTimerDiagOrigin = Origin;
	gTimerDiagEnabled = Enabled && Frequency > 0;
}

static double TimerDiag_Ms(LONGLONG Start, LONGLONG End)
{
	return gTimerDiagFrequency > 0 ? (double)(End - Start) * 1000.0 / (double)gTimerDiagFrequency : 0.0;
}

static void TimerDiag_Store(const TimerDiagEvent* Event)
{
	if (gTimerDiagEnabled)
	{
		gTimerDiagEvents[gTimerDiagCount % TIMER_DIAG_CAPACITY] = *Event;
		gTimerDiagCount++;
	}
}

// Call after capture/encoder stop so disk writes cannot perturb the measured recording.
static void TimerDiag_Dump(void)
{
	if (!gTimerDiagEnabled) return;
	UINT64 First = gTimerDiagCount > TIMER_DIAG_CAPACITY ? gTimerDiagCount - TIMER_DIAG_CAPACITY : 0;
	Log(L"TimerDiag summary: events=%llu retained=%llu overwritten=%llu qpc_frequency=%lld recording_origin_qpc=%lld; event times are inside each line, NOT the log prefix",
		(unsigned long long)gTimerDiagCount, (unsigned long long)(gTimerDiagCount - First), (unsigned long long)First,
		(long long)gTimerDiagFrequency, (long long)gTimerDiagOrigin);
	for (UINT64 I = First; I < gTimerDiagCount; I++)
	{
		const TimerDiagEvent* E = &gTimerDiagEvents[I % TIMER_DIAG_CAPACITY];
		Log(L"TimerDiag event=%llu qpc=%lld wall_from_recording_ms=%.3f place_ms=%.3f compose_ms=%.3f present_ms=%.3f total_ms=%.3f buffer_hr=0x%08X present_hr=0x%08X flags=0x%02X disk_bytes=%llu text=\"%ls\"",
			(unsigned long long)(I + 1), (long long)E->Qpc, TimerDiag_Ms(gTimerDiagOrigin, E->Qpc),
			E->PlaceMs, E->ComposeMs, E->PresentMs, E->TotalMs, (unsigned)E->BufferHr, (unsigned)E->PresentHr,
			(unsigned)E->Flags, (unsigned long long)E->DiskBytes, E->Text);
	}
	gTimerDiagEnabled = FALSE;
	gTimerDiagCount = 0;
}
