#pragma once

#include "wcap.h"
#include <d3d11.h>

//
// Diagnostics of the video path, only when EncoderDiag=1 in ini. Changes nothing in recording, only measures and writes to wcap.log.
//
// For every emitted slot (Encoder__EmitSlot) the CPU time of the steps is measured with QPC:
//   lock   - waiting for the D3D context lock (other thread uses the context)
//   prep   - everything that is submitted to the GPU: resize, convert, copies, timer
//   flush  - ID3D11DeviceContext_Flush (can block when the driver queue is full)
//   write  - IMFSinkWriter_WriteSample and sample setup
//   total  - the whole slot
//   burn   - TimerBurn_Update (rebuilds the timer only when the text changed, so look at max)
// and GPU latency with timestamp queries: time between the start and the end of the commands of the slot, as the GPU executed them.
// It includes waiting for other processes (the game) on the same GPU, so it is not "GPU cost", it is how long wcap's work takes to get through.
// Queries are read later without blocking; when the driver has not finished a query yet (or the ring of 8 is full) that slot is skipped.
//
// Every 10 seconds one line is written: number of slots, slots slower than 5 ms in total, average / maximum of every step.
//

#define ENCODER_DIAG_QUERIES  8
#define ENCODER_DIAG_LOG_SEC  10
#define ENCODER_DIAG_SLOW_MS  5.0

typedef struct { double Sum; double Max; } EncoderDiagStat;

typedef struct
{
	BOOL Enabled;
	double TickMs;                          // milliseconds in one QPC tick
	LONGLONG WindowStart;

	ID3D11Query* Disjoint[ENCODER_DIAG_QUERIES];
	ID3D11Query* Begin[ENCODER_DIAG_QUERIES];
	ID3D11Query* End[ENCODER_DIAG_QUERIES];
	BOOL Pending[ENCODER_DIAG_QUERIES];
	uint32_t Next;
	BOOL InSlot;
	uint32_t Current;

	uint32_t Slots;
	uint32_t Slow;
	uint32_t Covered;                       // sum of slots covered by samples (VFR writes one sample for many slots)
	uint32_t GpuSamples;
	uint32_t GpuSkipped;
	EncoderDiagStat Lock, Prep, Flush, Write, Total, Burn, Gpu;
}
EncoderDiag;

static LONGLONG EncoderDiag_Now(void);
static BOOL EncoderDiag_Create(EncoderDiag* Diag, ID3D11Device* Device);
static void EncoderDiag_Destroy(EncoderDiag* Diag);

// next three: with D3D context locked, around the GPU commands of one slot
static void EncoderDiag_GpuBegin(EncoderDiag* Diag, ID3D11DeviceContext* Context);
static void EncoderDiag_GpuEnd(EncoderDiag* Diag, ID3D11DeviceContext* Context);
static void EncoderDiag_Poll(EncoderDiag* Diag, ID3D11DeviceContext* Context);

// ticks are QPC differences
static void EncoderDiag_Slot(EncoderDiag* Diag, LONGLONG Lock, LONGLONG Prep, LONGLONG Flush, LONGLONG Write, LONGLONG Total, LONGLONG Burn, UINT64 Covered);

//
// implementation
//

LONGLONG EncoderDiag_Now(void)
{
	LARGE_INTEGER Time;
	QueryPerformanceCounter(&Time);
	return Time.QuadPart;
}

static void EncoderDiag__Add(EncoderDiagStat* S, double Ms)
{
	S->Sum += Ms;
	if (Ms > S->Max) S->Max = Ms;
}

static void EncoderDiag__Log(EncoderDiag* Diag, double Seconds)
{
	if (Diag->Slots == 0)
	{
		return;
	}
	const double N = (double)Diag->Slots;
	const double G = Diag->GpuSamples ? (double)Diag->GpuSamples : 1.0;
	Log(L"EncDiag %.1fs: slots=%u (cover %u) slow(>%.0fms)=%u | ms avg/max: lock %.2f/%.2f prep %.2f/%.2f flush %.2f/%.2f write %.2f/%.2f total %.2f/%.2f burn %.2f/%.2f | gpu latency %.2f/%.2f (%u samples, %u skipped)",
		Seconds, Diag->Slots, Diag->Covered, ENCODER_DIAG_SLOW_MS, Diag->Slow,
		Diag->Lock.Sum / N, Diag->Lock.Max, Diag->Prep.Sum / N, Diag->Prep.Max, Diag->Flush.Sum / N, Diag->Flush.Max,
		Diag->Write.Sum / N, Diag->Write.Max, Diag->Total.Sum / N, Diag->Total.Max, Diag->Burn.Sum / N, Diag->Burn.Max,
		Diag->Gpu.Sum / G, Diag->Gpu.Max, Diag->GpuSamples, Diag->GpuSkipped);
}

static void EncoderDiag__Reset(EncoderDiag* Diag)
{
	Diag->Slots = 0;
	Diag->Slow = 0;
	Diag->Covered = 0;
	Diag->GpuSamples = 0;
	Diag->GpuSkipped = 0;
	ZeroMemory(&Diag->Lock, sizeof(Diag->Lock));
	ZeroMemory(&Diag->Prep, sizeof(Diag->Prep));
	ZeroMemory(&Diag->Flush, sizeof(Diag->Flush));
	ZeroMemory(&Diag->Write, sizeof(Diag->Write));
	ZeroMemory(&Diag->Total, sizeof(Diag->Total));
	ZeroMemory(&Diag->Burn, sizeof(Diag->Burn));
	ZeroMemory(&Diag->Gpu, sizeof(Diag->Gpu));
}

BOOL EncoderDiag_Create(EncoderDiag* Diag, ID3D11Device* Device)
{
	ZeroMemory(Diag, sizeof(*Diag));

	LARGE_INTEGER Freq;
	QueryPerformanceFrequency(&Freq);
	Diag->TickMs = 1000.0 / (double)Freq.QuadPart;

	D3D11_QUERY_DESC Disjoint = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
	D3D11_QUERY_DESC Stamp = { D3D11_QUERY_TIMESTAMP, 0 };
	for (uint32_t i = 0; i < ENCODER_DIAG_QUERIES; i++)
	{
		if (FAILED(ID3D11Device_CreateQuery(Device, &Disjoint, &Diag->Disjoint[i])) ||
			FAILED(ID3D11Device_CreateQuery(Device, &Stamp, &Diag->Begin[i])) ||
			FAILED(ID3D11Device_CreateQuery(Device, &Stamp, &Diag->End[i])))
		{
			// no GPU timing, CPU timing still works
			Log(L"EncDiag: timestamp queries are not available, only CPU times will be measured");
			for (uint32_t k = 0; k <= i; k++)
			{
				if (Diag->Disjoint[k]) { ID3D11Query_Release(Diag->Disjoint[k]); Diag->Disjoint[k] = NULL; }
				if (Diag->Begin[k]) { ID3D11Query_Release(Diag->Begin[k]); Diag->Begin[k] = NULL; }
				if (Diag->End[k]) { ID3D11Query_Release(Diag->End[k]); Diag->End[k] = NULL; }
			}
			break;
		}
	}

	Diag->WindowStart = EncoderDiag_Now();
	Diag->Enabled = TRUE;
	Log(L"EncDiag: enabled, one line every %d seconds", ENCODER_DIAG_LOG_SEC);
	return TRUE;
}

void EncoderDiag_Destroy(EncoderDiag* Diag)
{
	if (!Diag->Enabled)
	{
		return;
	}
	Diag->Enabled = FALSE;
	EncoderDiag__Log(Diag, (double)(EncoderDiag_Now() - Diag->WindowStart) * Diag->TickMs / 1000.0);

	for (uint32_t i = 0; i < ENCODER_DIAG_QUERIES; i++)
	{
		if (Diag->Disjoint[i]) ID3D11Query_Release(Diag->Disjoint[i]);
		if (Diag->Begin[i]) ID3D11Query_Release(Diag->Begin[i]);
		if (Diag->End[i]) ID3D11Query_Release(Diag->End[i]);
		Diag->Disjoint[i] = NULL;
		Diag->Begin[i] = NULL;
		Diag->End[i] = NULL;
	}
}

void EncoderDiag_GpuBegin(EncoderDiag* Diag, ID3D11DeviceContext* Context)
{
	Diag->InSlot = FALSE;
	if (!Diag->Enabled || Diag->Disjoint[0] == NULL)
	{
		return;
	}
	const uint32_t i = Diag->Next;
	if (Diag->Pending[i])
	{
		// oldest query is still not read, do not touch it
		Diag->GpuSkipped++;
		return;
	}
	ID3D11DeviceContext_Begin(Context, (ID3D11Asynchronous*)Diag->Disjoint[i]);
	ID3D11DeviceContext_End(Context, (ID3D11Asynchronous*)Diag->Begin[i]);
	Diag->Current = i;
	Diag->InSlot = TRUE;
}

void EncoderDiag_GpuEnd(EncoderDiag* Diag, ID3D11DeviceContext* Context)
{
	if (!Diag->InSlot)
	{
		return;
	}
	const uint32_t i = Diag->Current;
	ID3D11DeviceContext_End(Context, (ID3D11Asynchronous*)Diag->End[i]);
	ID3D11DeviceContext_End(Context, (ID3D11Asynchronous*)Diag->Disjoint[i]);
	Diag->Pending[i] = TRUE;
	Diag->Next = (i + 1) % ENCODER_DIAG_QUERIES;
	Diag->InSlot = FALSE;
}

void EncoderDiag_Poll(EncoderDiag* Diag, ID3D11DeviceContext* Context)
{
	if (!Diag->Enabled || Diag->Disjoint[0] == NULL)
	{
		return;
	}
	for (uint32_t i = 0; i < ENCODER_DIAG_QUERIES; i++)
	{
		if (!Diag->Pending[i])
		{
			continue;
		}
		D3D11_QUERY_DATA_TIMESTAMP_DISJOINT Info;
		UINT64 Begin, End;
		// S_FALSE means not ready yet; DONOTFLUSH so that measuring does not change how commands are submitted
		if (ID3D11DeviceContext_GetData(Context, (ID3D11Asynchronous*)Diag->Disjoint[i], &Info, sizeof(Info), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
		{
			continue;
		}
		if (ID3D11DeviceContext_GetData(Context, (ID3D11Asynchronous*)Diag->Begin[i], &Begin, sizeof(Begin), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
			ID3D11DeviceContext_GetData(Context, (ID3D11Asynchronous*)Diag->End[i], &End, sizeof(End), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
		{
			continue;
		}
		Diag->Pending[i] = FALSE;
		if (!Info.Disjoint && Info.Frequency != 0 && End >= Begin)
		{
			EncoderDiag__Add(&Diag->Gpu, (double)(End - Begin) * 1000.0 / (double)Info.Frequency);
			Diag->GpuSamples++;
		}
		else
		{
			Diag->GpuSkipped++;
		}
	}
}

void EncoderDiag_Slot(EncoderDiag* Diag, LONGLONG Lock, LONGLONG Prep, LONGLONG Flush, LONGLONG Write, LONGLONG Total, LONGLONG Burn, UINT64 Covered)
{
	if (!Diag->Enabled)
	{
		return;
	}
	const double Ms = Diag->TickMs;
	EncoderDiag__Add(&Diag->Lock, (double)Lock * Ms);
	EncoderDiag__Add(&Diag->Prep, (double)Prep * Ms);
	EncoderDiag__Add(&Diag->Flush, (double)Flush * Ms);
	EncoderDiag__Add(&Diag->Write, (double)Write * Ms);
	EncoderDiag__Add(&Diag->Total, (double)Total * Ms);
	EncoderDiag__Add(&Diag->Burn, (double)Burn * Ms);
	Diag->Slots++;
	Diag->Covered += (uint32_t)Covered;
	if ((double)Total * Ms > ENCODER_DIAG_SLOW_MS)
	{
		Diag->Slow++;
	}

	LONGLONG Now = EncoderDiag_Now();
	double Seconds = (double)(Now - Diag->WindowStart) * Ms / 1000.0;
	if (Seconds >= ENCODER_DIAG_LOG_SEC)
	{
		EncoderDiag__Log(Diag, Seconds);
		EncoderDiag__Reset(Diag);
		Diag->WindowStart = Now;
	}
}
