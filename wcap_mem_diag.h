#pragma once

#include "wcap.h"
#include <dxgi1_4.h>
#include <pdh.h>
#include <pdhmsg.h>

#ifndef PSAPI_VERSION
#define PSAPI_VERSION 2
#endif
#include <psapi.h>

//
// Memory diagnostics, only when EncoderDiag=1 in ini. Changes nothing in recording, only measures and writes to the log of the recording.
//
// A separate low priority thread looks once per second and writes one line every MEM_DIAG_LOG_SEC seconds with the biggest values of that time:
//   wcap       - memory of wcap itself: working set (in RAM now) and private bytes (all that it owns)
//   system     - free physical memory of the PC
//   every graphics card (hardware adapters):
//     budget   - how much video memory Windows allows to this process now (it shrinks when other programs need memory)
//     wcap     - video memory used by wcap itself (DXGI)
//     all      - video memory used by ALL programs together, game included (Windows performance counters "GPU Adapter Memory"),
//                dedicated = memory on the card, shared = system memory that the card uses
// When all programs together use more than 90% of the budget of the card, the line ends with "<-- close to budget": that is the moment
// when Windows starts moving video memory to RAM and back, which stalls frames for tens or hundreds of milliseconds.
// Budget is for this process, so it is a hint, not an exact limit for the game.
//

#define MEM_DIAG_MAX_ADAPTERS 4
#define MEM_DIAG_SAMPLE_MS    1000
#define MEM_DIAG_LOG_SEC      5

typedef struct
{
	WCHAR Name[64];
	LUID Luid;
	IDXGIAdapter3* Adapter;
	PDH_HCOUNTER CounterDedicated;
	PDH_HCOUNTER CounterShared;
	BOOL HasCounters;

	// biggest values since the last line, MB
	UINT64 AllDedicated;
	UINT64 AllShared;
	UINT64 Budget;          // smallest budget seen (that is the worst case)
	UINT64 OwnDedicated;
	UINT64 OwnShared;
	BOOL Close;             // was close to the budget at least once
}
MemDiagAdapter;

typedef struct
{
	HANDLE Thread;
	HANDLE Stop;
}
MemDiag;

static void MemDiag_Start(MemDiag* Diag);

// writes the last line and waits for the thread. Safe to call when it was not started
static void MemDiag_Stop(MemDiag* Diag);

//
// implementation
//

static UINT64 MemDiag__Mb(UINT64 Bytes)
{
	return Bytes / (1024 * 1024);
}

static UINT MemDiag__Adapters(MemDiagAdapter* List, UINT Max)
{
	UINT Count = 0;
	IDXGIFactory1* Factory = NULL;
	if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void**)&Factory)))
	{
		return 0;
	}
	for (UINT Index = 0; Count < Max; Index++)
	{
		IDXGIAdapter1* Adapter = NULL;
		if (FAILED(IDXGIFactory1_EnumAdapters1(Factory, Index, &Adapter)))
		{
			break;
		}
		DXGI_ADAPTER_DESC1 Desc;
		IDXGIAdapter3* Adapter3 = NULL;
		if (SUCCEEDED(IDXGIAdapter1_GetDesc1(Adapter, &Desc)) && !(Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) &&
			SUCCEEDED(IDXGIAdapter1_QueryInterface(Adapter, &IID_IDXGIAdapter3, (void**)&Adapter3)))
		{
			ZeroMemory(&List[Count], sizeof(List[Count]));
			lstrcpynW(List[Count].Name, Desc.Description, _countof(List[Count].Name));
			List[Count].Luid = Desc.AdapterLuid;
			List[Count].Adapter = Adapter3;
			Count++;
		}
		IDXGIAdapter1_Release(Adapter);
	}
	IDXGIFactory1_Release(Factory);
	return Count;
}

static void MemDiag__ResetWindow(MemDiagAdapter* A)
{
	A->AllDedicated = 0;
	A->AllShared = 0;
	A->Budget = (UINT64)-1;
	A->OwnDedicated = 0;
	A->OwnShared = 0;
	A->Close = FALSE;
}

static void MemDiag__Line(MemDiagAdapter* List, UINT Count, UINT64 Seconds, UINT64 Working, UINT64 Private, UINT64 FreeRam)
{
	WCHAR Text[900];
	int Len = _snwprintf(Text, _countof(Text), L"MemDiag t=%llus: wcap RAM %llu MB (private %llu MB), free RAM %llu MB", (unsigned long long)Seconds,
		(unsigned long long)MemDiag__Mb(Working), (unsigned long long)MemDiag__Mb(Private), (unsigned long long)MemDiag__Mb(FreeRam));
	for (UINT i = 0; i < Count && Len > 0 && Len < (int)_countof(Text) - 260; i++)
	{
		MemDiagAdapter* A = &List[i];
		WCHAR Name[40];
		lstrcpynW(Name, A->Name, _countof(Name));
		UINT64 Budget = A->Budget == (UINT64)-1 ? 0 : A->Budget;
		int Add;
		if (A->HasCounters)
		{
			Add = _snwprintf(Text + Len, _countof(Text) - Len, L" | %ls: all programs dedicated %llu / budget %llu MB, shared %llu MB; wcap itself %llu + %llu MB%ls",
				Name, (unsigned long long)MemDiag__Mb(A->AllDedicated), (unsigned long long)MemDiag__Mb(Budget), (unsigned long long)MemDiag__Mb(A->AllShared),
				(unsigned long long)MemDiag__Mb(A->OwnDedicated), (unsigned long long)MemDiag__Mb(A->OwnShared), A->Close ? L" <-- close to budget" : L"");
		}
		else
		{
			Add = _snwprintf(Text + Len, _countof(Text) - Len, L" | %ls: budget %llu MB; wcap itself %llu + %llu MB (usage of all programs is not available)",
				Name, (unsigned long long)MemDiag__Mb(Budget), (unsigned long long)MemDiag__Mb(A->OwnDedicated), (unsigned long long)MemDiag__Mb(A->OwnShared));
		}
		if (Add < 0)
		{
			break;
		}
		Len += Add;
	}
	Text[_countof(Text) - 1] = 0;
	Log(L"%ls", Text);
}

static DWORD WINAPI MemDiag__Thread(LPVOID Param)
{
	MemDiag* Diag = (MemDiag*)Param;
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

	MemDiagAdapter List[MEM_DIAG_MAX_ADAPTERS];
	UINT Count = MemDiag__Adapters(List, MEM_DIAG_MAX_ADAPTERS);

	PDH_HQUERY Query = NULL;
	BOOL PdhOk = PdhOpenQueryW(NULL, 0, &Query) == ERROR_SUCCESS;
	for (UINT i = 0; i < Count; i++)
	{
		MemDiag__ResetWindow(&List[i]);
		if (PdhOk)
		{
			WCHAR Path[160];
			_snwprintf(Path, _countof(Path), L"\\GPU Adapter Memory(luid_0x%08X_0x%08X_phys_0)\\Dedicated Usage", (unsigned)List[i].Luid.HighPart, (unsigned)List[i].Luid.LowPart);
			Path[_countof(Path) - 1] = 0;
			BOOL A = PdhAddEnglishCounterW(Query, Path, 0, &List[i].CounterDedicated) == ERROR_SUCCESS;
			_snwprintf(Path, _countof(Path), L"\\GPU Adapter Memory(luid_0x%08X_0x%08X_phys_0)\\Shared Usage", (unsigned)List[i].Luid.HighPart, (unsigned)List[i].Luid.LowPart);
			Path[_countof(Path) - 1] = 0;
			BOOL B = PdhAddEnglishCounterW(Query, Path, 0, &List[i].CounterShared) == ERROR_SUCCESS;
			List[i].HasCounters = A && B;
		}
		Log(L"MemDiag: adapter %ls, usage of all programs %ls", List[i].Name, List[i].HasCounters ? L"available" : L"not available (own usage only)");
	}
	if (PdhOk)
	{
		PdhCollectQueryData(Query);   // first read only sets the start
	}

	const ULONGLONG Begin = GetTickCount64();
	UINT Samples = 0;
	UINT64 Working = 0, Private = 0, FreeRam = (UINT64)-1;

	while (WaitForSingleObject(Diag->Stop, MEM_DIAG_SAMPLE_MS) == WAIT_TIMEOUT)
	{
		PROCESS_MEMORY_COUNTERS_EX Process = { .cb = sizeof(Process) };
		if (K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&Process, sizeof(Process)))
		{
			if (Process.WorkingSetSize > Working) Working = Process.WorkingSetSize;
			if (Process.PrivateUsage > Private) Private = Process.PrivateUsage;
		}
		MEMORYSTATUSEX Memory = { .dwLength = sizeof(Memory) };
		if (GlobalMemoryStatusEx(&Memory) && Memory.ullAvailPhys < FreeRam)
		{
			FreeRam = Memory.ullAvailPhys;
		}

		if (PdhOk)
		{
			PdhCollectQueryData(Query);
		}
		for (UINT i = 0; i < Count; i++)
		{
			MemDiagAdapter* A = &List[i];

			DXGI_QUERY_VIDEO_MEMORY_INFO Local = { 0 }, Shared = { 0 };
			IDXGIAdapter3_QueryVideoMemoryInfo(A->Adapter, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Local);
			IDXGIAdapter3_QueryVideoMemoryInfo(A->Adapter, 0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &Shared);
			if (Local.Budget < A->Budget) A->Budget = Local.Budget;
			if (Local.CurrentUsage > A->OwnDedicated) A->OwnDedicated = Local.CurrentUsage;
			if (Shared.CurrentUsage > A->OwnShared) A->OwnShared = Shared.CurrentUsage;

			if (A->HasCounters)
			{
				PDH_FMT_COUNTERVALUE Ded, Sh;
				if (PdhGetFormattedCounterValue(A->CounterDedicated, PDH_FMT_LARGE, NULL, &Ded) == ERROR_SUCCESS && Ded.CStatus == PDH_CSTATUS_VALID_DATA)
				{
					UINT64 V = (UINT64)Ded.largeValue;
					if (V > A->AllDedicated) A->AllDedicated = V;
					if (Local.Budget != 0 && V * 10 >= Local.Budget * 9) A->Close = TRUE;
				}
				if (PdhGetFormattedCounterValue(A->CounterShared, PDH_FMT_LARGE, NULL, &Sh) == ERROR_SUCCESS && Sh.CStatus == PDH_CSTATUS_VALID_DATA)
				{
					UINT64 V = (UINT64)Sh.largeValue;
					if (V > A->AllShared) A->AllShared = V;
				}
			}
		}

		if (++Samples >= MEM_DIAG_LOG_SEC * 1000 / MEM_DIAG_SAMPLE_MS)
		{
			MemDiag__Line(List, Count, (GetTickCount64() - Begin) / 1000, Working, Private, FreeRam == (UINT64)-1 ? 0 : FreeRam);
			Samples = 0;
			Working = 0;
			Private = 0;
			FreeRam = (UINT64)-1;
			for (UINT i = 0; i < Count; i++)
			{
				MemDiag__ResetWindow(&List[i]);
			}
		}
	}

	if (Samples != 0)
	{
		MemDiag__Line(List, Count, (GetTickCount64() - Begin) / 1000, Working, Private, FreeRam == (UINT64)-1 ? 0 : FreeRam);
	}

	if (Query)
	{
		PdhCloseQuery(Query);
	}
	for (UINT i = 0; i < Count; i++)
	{
		IDXGIAdapter3_Release(List[i].Adapter);
	}
	return 0;
}

void MemDiag_Start(MemDiag* Diag)
{
	if (Diag->Thread)
	{
		return;
	}
	Diag->Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
	if (Diag->Stop == NULL)
	{
		return;
	}
	Diag->Thread = CreateThread(NULL, 0, MemDiag__Thread, Diag, 0, NULL);
	if (Diag->Thread == NULL)
	{
		CloseHandle(Diag->Stop);
		Diag->Stop = NULL;
		return;
	}
	Log(L"MemDiag: enabled, one line every %d seconds (biggest values of that time)", MEM_DIAG_LOG_SEC);
}

void MemDiag_Stop(MemDiag* Diag)
{
	if (Diag->Thread == NULL)
	{
		return;
	}
	SetEvent(Diag->Stop);
	WaitForSingleObject(Diag->Thread, 5000);
	CloseHandle(Diag->Thread);
	CloseHandle(Diag->Stop);
	Diag->Thread = NULL;
	Diag->Stop = NULL;
}
