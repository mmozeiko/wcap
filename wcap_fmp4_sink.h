#pragma once

// Media Foundation media sink over wcap_fmp4.h: the sink writer encodes as usual and hands HEVC and AAC/FLAC samples here.
// Used for H265 with fragmented MP4, because the Windows fragmented MP4 sink refuses HEVC (MF_E_INVALIDMEDIATYPE).

#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <cguid.h>

#include "wcap_fmp4.h"

typedef struct Fmp4Sink Fmp4Sink;

typedef struct
{
	IMFStreamSink       Stream;
	IMFMediaTypeHandler Handler;
	Fmp4Sink*           Sink;
	IMFMediaEventQueue* Queue;
	IMFMediaType*       Type;
	DWORD               Id;      // 0 = video, 1 = audio
}
Fmp4Stream;

struct Fmp4Sink
{
	IMFFinalizableMediaSink Media;
	IMFClockStateSink       Clock;
	LONG                    RefCount;
	SRWLOCK                 Lock;
	Fmp4Stream              Streams[2];
	DWORD                   StreamCount;
	IMFPresentationClock*   PresentationClock;
	HANDLE                  File;
	Fmp4                    Mux;
	BOOL                    Closed;        // file is finished and closed
	BOOL                    Failed;        // something could not be written
	BOOL                    IsShutdown;
};

static bool Fmp4Sink__Write(void* Context, uint64_t Offset, const void* Data, size_t Size)
{
	HANDLE File = (HANDLE)Context;
	LARGE_INTEGER Position = { .QuadPart = (LONGLONG)Offset };
	DWORD Written = 0;
	return Size <= MAXDWORD
		&& SetFilePointerEx(File, Position, NULL, FILE_BEGIN)
		&& WriteFile(File, Data, (DWORD)Size, &Written, NULL)
		&& Written == (DWORD)Size;
}

// called with the lock held
static void Fmp4Sink__CheckFailure(Fmp4Sink* Sink)
{
	if (Sink->Mux.Failed && !Sink->Failed)
	{
		Sink->Failed = TRUE;
		Log(L"Fmp4Sink: writing the file failed (disk full?), error %lu. The file plays up to this moment", GetLastError());
	}
}

// called with the lock held
static void Fmp4Sink__Close(Fmp4Sink* Sink)
{
	if (!Sink->Closed)
	{
		Sink->Closed = TRUE;
		Fmp4_Finish(&Sink->Mux);
		Fmp4Sink__CheckFailure(Sink);
		Log(L"Fmp4Sink: %u video frames, %u key frames, %u fragments", (unsigned)Sink->Mux.FrameCount, (unsigned)Sink->Mux.KeyCount, (unsigned)Sink->Mux.Sequence);
		Fmp4_Free(&Sink->Mux);
		CloseHandle(Sink->File);
		Sink->File = INVALID_HANDLE_VALUE;
	}
}

static ULONG Fmp4Sink__AddRef(Fmp4Sink* Sink)
{
	return (ULONG)InterlockedIncrement(&Sink->RefCount);
}

static ULONG Fmp4Sink__Release(Fmp4Sink* Sink)
{
	LONG Count = InterlockedDecrement(&Sink->RefCount);
	if (Count == 0)
	{
		Fmp4Sink__Close(Sink);
		for (DWORD i = 0; i < Sink->StreamCount; i++)
		{
			if (Sink->Streams[i].Queue)
			{
				IMFMediaEventQueue_Shutdown(Sink->Streams[i].Queue);
				IMFMediaEventQueue_Release(Sink->Streams[i].Queue);
			}
			if (Sink->Streams[i].Type)
			{
				IMFMediaType_Release(Sink->Streams[i].Type);
			}
		}
		if (Sink->PresentationClock)
		{
			IMFPresentationClock_Release(Sink->PresentationClock);
		}
		HeapFree(GetProcessHeap(), 0, Sink);
	}
	return (ULONG)Count;
}

static HRESULT Fmp4Sink__Query(Fmp4Sink* Sink, REFIID Riid, void** Object)
{
	if (IsEqualGUID(Riid, &IID_IUnknown) || IsEqualGUID(Riid, &IID_IMFMediaSink) || IsEqualGUID(Riid, &IID_IMFFinalizableMediaSink))
	{
		*Object = &Sink->Media;
	}
	else if (IsEqualGUID(Riid, &IID_IMFClockStateSink))
	{
		*Object = &Sink->Clock;
	}
	else
	{
		*Object = NULL;
		return E_NOINTERFACE;
	}
	Fmp4Sink__AddRef(Sink);
	return S_OK;
}

//
// stream sink
//

#define FMP4_STREAM(This) CONTAINING_RECORD(This, Fmp4Stream, Stream)

static HRESULT Fmp4Stream__Event(Fmp4Stream* S, MediaEventType Type, const PROPVARIANT* Value)
{
	return IMFMediaEventQueue_QueueEventParamVar(S->Queue, Type, &GUID_NULL, S_OK, Value);
}

static HRESULT STDMETHODCALLTYPE Fmp4Stream__QueryInterface(IMFStreamSink* This, REFIID Riid, void** Object)
{
	Fmp4Stream* S = FMP4_STREAM(This);
	if (IsEqualGUID(Riid, &IID_IUnknown) || IsEqualGUID(Riid, &IID_IMFStreamSink) || IsEqualGUID(Riid, &IID_IMFMediaEventGenerator))
	{
		*Object = &S->Stream;
	}
	else if (IsEqualGUID(Riid, &IID_IMFMediaTypeHandler))
	{
		*Object = &S->Handler;
	}
	else
	{
		*Object = NULL;
		return E_NOINTERFACE;
	}
	Fmp4Sink__AddRef(S->Sink);
	return S_OK;
}

static ULONG STDMETHODCALLTYPE Fmp4Stream__AddRef(IMFStreamSink* This)
{
	return Fmp4Sink__AddRef(FMP4_STREAM(This)->Sink);
}

static ULONG STDMETHODCALLTYPE Fmp4Stream__Release(IMFStreamSink* This)
{
	return Fmp4Sink__Release(FMP4_STREAM(This)->Sink);
}

static HRESULT STDMETHODCALLTYPE Fmp4Stream__GetEvent(IMFStreamSink* This, DWORD Flags, IMFMediaEvent** Event)
{
	return IMFMediaEventQueue_GetEvent(FMP4_STREAM(This)->Queue, Flags, Event);
}

static HRESULT STDMETHODCALLTYPE Fmp4Stream__BeginGetEvent(IMFStreamSink* This, IMFAsyncCallback* Callback, IUnknown* State)
{
	return IMFMediaEventQueue_BeginGetEvent(FMP4_STREAM(This)->Queue, Callback, State);
}

static HRESULT STDMETHODCALLTYPE Fmp4Stream__EndGetEvent(IMFStreamSink* This, IMFAsyncResult* Result, IMFMediaEvent** Event)
{
	return IMFMediaEventQueue_EndGetEvent(FMP4_STREAM(This)->Queue, Result, Event);
}

static HRESULT STDMETHODCALLTYPE Fmp4Stream__QueueEvent(IMFStreamSink* This, MediaEventType Type, REFGUID ExtendedType, HRESULT Status, const PROPVARIANT* Value)
{
	return IMFMediaEventQueue_QueueEventParamVar(FMP4_STREAM(This)->Queue, Type, ExtendedType, Status, Value);
}

static HRESULT STDMETHODCALLTYPE Fmp4Stream__GetMediaSink(IMFStreamSink* This, IMFMediaSink** Media)
{
	Fmp4Stream* S = FMP4_STREAM(This);
	*Media = (IMFMediaSink*)&S->Sink->Media;
	Fmp4Sink__AddRef(S->Sink);
	return S->Sink->IsShutdown ? MF_E_SHUTDOWN : S_OK;
}

static HRESULT STDMETHODCALLTYPE Fmp4Stream__GetIdentifier(IMFStreamSink* This, DWORD* Id)
{
	*Id = FMP4_STREAM(This)->Id;
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE Fmp4Stream__GetMediaTypeHandler(IMFStreamSink* This, IMFMediaTypeHandler** Handler)
{
	Fmp4Stream* S = FMP4_STREAM(This);
	*Handler = &S->Handler;
	Fmp4Sink__AddRef(S->Sink);
	return S_OK;
}

// called with the lock held
static void Fmp4Stream__Sample(Fmp4Stream* S, IMFSample* Sample)
{
	Fmp4Sink* Sink = S->Sink;
	Fmp4* Mux = &Sink->Mux;

	LONGLONG Time = 0;
	LONGLONG Duration = 0;
	IMFSample_GetSampleTime(Sample, &Time);
	IMFSample_GetSampleDuration(Sample, &Duration);

	// codec headers that the encoder put into the media type instead of the stream
	if (!Mux->HeaderWritten)
	{
		UINT8* Blob = NULL;
		UINT32 BlobSize = 0;
		if (S->Id == 0 && SUCCEEDED(IMFMediaType_GetAllocatedBlob(S->Type, &MF_MT_MPEG_SEQUENCE_HEADER, &Blob, &BlobSize)))
		{
			Fmp4_SetVideoHeader(Mux, Blob, BlobSize);
			CoTaskMemFree(Blob);
		}
		// AAC: HEAACWAVEINFO fields (12 bytes), then AudioSpecificConfig
		else if (S->Id == 1 && Mux->Config.Audio == FMP4_AUDIO_AAC && SUCCEEDED(IMFMediaType_GetAllocatedBlob(S->Type, &MF_MT_USER_DATA, &Blob, &BlobSize)))
		{
			if (BlobSize > 12)
			{
				Fmp4_SetAudioPrivate(Mux, Blob + 12, BlobSize - 12);
			}
			CoTaskMemFree(Blob);
		}
	}

	IMFMediaBuffer* Buffer;
	if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(Sample, &Buffer)))
	{
		BYTE* Data;
		DWORD Length;
		if (SUCCEEDED(IMFMediaBuffer_Lock(Buffer, &Data, NULL, &Length)))
		{
			if (S->Id == 0)
			{
				Fmp4_Video(Mux, Data, Length, Time, Duration);
				if (Mux->FrameCount == 1 && !Mux->HeaderWritten)
				{
					wchar_t Hex[2 * 32 + 1] = { 0 };
					for (size_t i = 0; i < Mux->ParamSize[2] && i < 32; i++)
					{
						Hex[2 * i + 0] = L"0123456789abcdef"[Mux->Params[2][i] >> 4];
						Hex[2 * i + 1] = L"0123456789abcdef"[Mux->Params[2][i] & 15];
					}
					Log(L"Fmp4Sink: PPS in the header %ls", Hex);
				}
			}
			else
			{
				Fmp4_Audio(Mux, Data, Length, Time, Duration);
			}
			IMFMediaBuffer_Unlock(Buffer);
		}
		IMFMediaBuffer_Release(Buffer);
	}
}

static HRESULT STDMETHODCALLTYPE Fmp4Stream__ProcessSample(IMFStreamSink* This, IMFSample* Sample)
{
	Fmp4Stream* S = FMP4_STREAM(This);
	Fmp4Sink* Sink = S->Sink;

	AcquireSRWLockExclusive(&Sink->Lock);
	HRESULT hr = Sink->IsShutdown ? MF_E_SHUTDOWN : S_OK;
	if (SUCCEEDED(hr) && !Sink->Closed)
	{
		Fmp4Stream__Sample(S, Sample);
		Fmp4Sink__CheckFailure(Sink);
	}
	ReleaseSRWLockExclusive(&Sink->Lock);

	// keep asking even when the disk is full, otherwise the sink writer keeps the video buffers and Finalize hangs
	if (SUCCEEDED(hr))
	{
		Fmp4Stream__Event(S, MEStreamSinkRequestSample, NULL);
	}
	return hr;
}

static HRESULT STDMETHODCALLTYPE Fmp4Stream__PlaceMarker(IMFStreamSink* This, MFSTREAMSINK_MARKER_TYPE Type, const PROPVARIANT* Value, const PROPVARIANT* Context)
{
	(void)Type;
	(void)Value;
	// all samples before the marker are already processed
	return Fmp4Stream__Event(FMP4_STREAM(This), MEStreamSinkMarker, Context);
}

static HRESULT STDMETHODCALLTYPE Fmp4Stream__Flush(IMFStreamSink* This)
{
	(void)This;
	return S_OK;
}

static IMFStreamSinkVtbl Fmp4Stream__Vtbl =
{
	.QueryInterface      = &Fmp4Stream__QueryInterface,
	.AddRef              = &Fmp4Stream__AddRef,
	.Release             = &Fmp4Stream__Release,
	.GetEvent            = &Fmp4Stream__GetEvent,
	.BeginGetEvent       = &Fmp4Stream__BeginGetEvent,
	.EndGetEvent         = &Fmp4Stream__EndGetEvent,
	.QueueEvent          = &Fmp4Stream__QueueEvent,
	.GetMediaSink        = &Fmp4Stream__GetMediaSink,
	.GetIdentifier       = &Fmp4Stream__GetIdentifier,
	.GetMediaTypeHandler = &Fmp4Stream__GetMediaTypeHandler,
	.ProcessSample       = &Fmp4Stream__ProcessSample,
	.PlaceMarker         = &Fmp4Stream__PlaceMarker,
	.Flush               = &Fmp4Stream__Flush,
};

//
// media type handler of a stream
//

#define FMP4_HANDLER(This) CONTAINING_RECORD(This, Fmp4Stream, Handler)

static HRESULT STDMETHODCALLTYPE Fmp4Handler__QueryInterface(IMFMediaTypeHandler* This, REFIID Riid, void** Object)
{
	return Fmp4Stream__QueryInterface(&FMP4_HANDLER(This)->Stream, Riid, Object);
}

static ULONG STDMETHODCALLTYPE Fmp4Handler__AddRef(IMFMediaTypeHandler* This)
{
	return Fmp4Sink__AddRef(FMP4_HANDLER(This)->Sink);
}

static ULONG STDMETHODCALLTYPE Fmp4Handler__Release(IMFMediaTypeHandler* This)
{
	return Fmp4Sink__Release(FMP4_HANDLER(This)->Sink);
}

static BOOL Fmp4Handler__Matches(Fmp4Stream* S, IMFMediaType* Type)
{
	GUID Major, Sub, OurMajor, OurSub;
	return Type != NULL
		&& SUCCEEDED(IMFMediaType_GetGUID(Type, &MF_MT_MAJOR_TYPE, &Major))
		&& SUCCEEDED(IMFMediaType_GetGUID(Type, &MF_MT_SUBTYPE, &Sub))
		&& SUCCEEDED(IMFMediaType_GetGUID(S->Type, &MF_MT_MAJOR_TYPE, &OurMajor))
		&& SUCCEEDED(IMFMediaType_GetGUID(S->Type, &MF_MT_SUBTYPE, &OurSub))
		&& IsEqualGUID(&Major, &OurMajor) && IsEqualGUID(&Sub, &OurSub);
}

static HRESULT STDMETHODCALLTYPE Fmp4Handler__IsMediaTypeSupported(IMFMediaTypeHandler* This, IMFMediaType* Type, IMFMediaType** Closest)
{
	if (Closest)
	{
		*Closest = NULL;
	}
	return Fmp4Handler__Matches(FMP4_HANDLER(This), Type) ? S_OK : MF_E_INVALIDMEDIATYPE;
}

static HRESULT STDMETHODCALLTYPE Fmp4Handler__GetMediaTypeCount(IMFMediaTypeHandler* This, DWORD* Count)
{
	(void)This;
	*Count = 1;
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE Fmp4Handler__GetCurrentMediaType(IMFMediaTypeHandler* This, IMFMediaType** Type)
{
	Fmp4Stream* S = FMP4_HANDLER(This);
	AcquireSRWLockExclusive(&S->Sink->Lock);
	*Type = S->Type;
	IMFMediaType_AddRef(*Type);
	ReleaseSRWLockExclusive(&S->Sink->Lock);
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE Fmp4Handler__GetMediaTypeByIndex(IMFMediaTypeHandler* This, DWORD Index, IMFMediaType** Type)
{
	return Index == 0 ? Fmp4Handler__GetCurrentMediaType(This, Type) : MF_E_NO_MORE_TYPES;
}

static HRESULT STDMETHODCALLTYPE Fmp4Handler__SetCurrentMediaType(IMFMediaTypeHandler* This, IMFMediaType* Type)
{
	Fmp4Stream* S = FMP4_HANDLER(This);
	AcquireSRWLockExclusive(&S->Sink->Lock);
	HRESULT hr = MF_E_INVALIDMEDIATYPE;
	if (Fmp4Handler__Matches(S, Type))
	{
		IMFMediaType_AddRef(Type);
		IMFMediaType_Release(S->Type);
		S->Type = Type;
		hr = S_OK;
	}
	ReleaseSRWLockExclusive(&S->Sink->Lock);
	return hr;
}

static HRESULT STDMETHODCALLTYPE Fmp4Handler__GetMajorType(IMFMediaTypeHandler* This, GUID* Major)
{
	*Major = FMP4_HANDLER(This)->Id == 0 ? MFMediaType_Video : MFMediaType_Audio;
	return S_OK;
}

static IMFMediaTypeHandlerVtbl Fmp4Handler__Vtbl =
{
	.QueryInterface       = &Fmp4Handler__QueryInterface,
	.AddRef               = &Fmp4Handler__AddRef,
	.Release              = &Fmp4Handler__Release,
	.IsMediaTypeSupported = &Fmp4Handler__IsMediaTypeSupported,
	.GetMediaTypeCount    = &Fmp4Handler__GetMediaTypeCount,
	.GetMediaTypeByIndex  = &Fmp4Handler__GetMediaTypeByIndex,
	.SetCurrentMediaType  = &Fmp4Handler__SetCurrentMediaType,
	.GetCurrentMediaType  = &Fmp4Handler__GetCurrentMediaType,
	.GetMajorType         = &Fmp4Handler__GetMajorType,
};

//
// media sink
//

#define FMP4_MEDIA(This) CONTAINING_RECORD(This, Fmp4Sink, Media)

static HRESULT STDMETHODCALLTYPE Fmp4Media__QueryInterface(IMFFinalizableMediaSink* This, REFIID Riid, void** Object)
{
	return Fmp4Sink__Query(FMP4_MEDIA(This), Riid, Object);
}

static ULONG STDMETHODCALLTYPE Fmp4Media__AddRef(IMFFinalizableMediaSink* This)
{
	return Fmp4Sink__AddRef(FMP4_MEDIA(This));
}

static ULONG STDMETHODCALLTYPE Fmp4Media__Release(IMFFinalizableMediaSink* This)
{
	return Fmp4Sink__Release(FMP4_MEDIA(This));
}

static HRESULT STDMETHODCALLTYPE Fmp4Media__GetCharacteristics(IMFFinalizableMediaSink* This, DWORD* Characteristics)
{
	*Characteristics = MEDIASINK_FIXED_STREAMS | MEDIASINK_RATELESS;
	return FMP4_MEDIA(This)->IsShutdown ? MF_E_SHUTDOWN : S_OK;
}

static HRESULT STDMETHODCALLTYPE Fmp4Media__AddStreamSink(IMFFinalizableMediaSink* This, DWORD Id, IMFMediaType* Type, IMFStreamSink** Stream)
{
	(void)This;
	(void)Id;
	(void)Type;
	(void)Stream;
	return MF_E_STREAMSINKS_FIXED;
}

static HRESULT STDMETHODCALLTYPE Fmp4Media__RemoveStreamSink(IMFFinalizableMediaSink* This, DWORD Id)
{
	(void)This;
	(void)Id;
	return MF_E_STREAMSINKS_FIXED;
}

static HRESULT STDMETHODCALLTYPE Fmp4Media__GetStreamSinkCount(IMFFinalizableMediaSink* This, DWORD* Count)
{
	*Count = FMP4_MEDIA(This)->StreamCount;
	return FMP4_MEDIA(This)->IsShutdown ? MF_E_SHUTDOWN : S_OK;
}

static HRESULT STDMETHODCALLTYPE Fmp4Media__GetStreamSinkByIndex(IMFFinalizableMediaSink* This, DWORD Index, IMFStreamSink** Stream)
{
	Fmp4Sink* Sink = FMP4_MEDIA(This);
	if (Sink->IsShutdown || Index >= Sink->StreamCount)
	{
		*Stream = NULL;
		return Sink->IsShutdown ? MF_E_SHUTDOWN : MF_E_INVALIDINDEX;
	}
	*Stream = &Sink->Streams[Index].Stream;
	Fmp4Sink__AddRef(Sink);
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE Fmp4Media__GetStreamSinkById(IMFFinalizableMediaSink* This, DWORD Id, IMFStreamSink** Stream)
{
	HRESULT hr = Fmp4Media__GetStreamSinkByIndex(This, Id, Stream);
	return hr == MF_E_INVALIDINDEX ? MF_E_INVALIDSTREAMNUMBER : hr;
}

static HRESULT STDMETHODCALLTYPE Fmp4Media__SetPresentationClock(IMFFinalizableMediaSink* This, IMFPresentationClock* Clock)
{
	Fmp4Sink* Sink = FMP4_MEDIA(This);
	if (Sink->IsShutdown)
	{
		return MF_E_SHUTDOWN;
	}
	if (Sink->PresentationClock)
	{
		IMFPresentationClock_RemoveClockStateSink(Sink->PresentationClock, &Sink->Clock);
		IMFPresentationClock_Release(Sink->PresentationClock);
	}
	Sink->PresentationClock = Clock;
	if (Clock)
	{
		IMFPresentationClock_AddRef(Clock);
		return IMFPresentationClock_AddClockStateSink(Clock, &Sink->Clock);
	}
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE Fmp4Media__GetPresentationClock(IMFFinalizableMediaSink* This, IMFPresentationClock** Clock)
{
	Fmp4Sink* Sink = FMP4_MEDIA(This);
	*Clock = Sink->PresentationClock;
	if (*Clock == NULL)
	{
		return MF_E_NO_CLOCK;
	}
	IMFPresentationClock_AddRef(*Clock);
	return S_OK;
}

// safe to call more than once; finishes the file if Finalize was not called
static HRESULT STDMETHODCALLTYPE Fmp4Media__Shutdown(IMFFinalizableMediaSink* This)
{
	Fmp4Sink* Sink = FMP4_MEDIA(This);
	AcquireSRWLockExclusive(&Sink->Lock);
	BOOL Again = Sink->IsShutdown;
	Sink->IsShutdown = TRUE;
	Fmp4Sink__Close(Sink);
	IMFPresentationClock* Clock = Sink->PresentationClock;
	Sink->PresentationClock = NULL;
	ReleaseSRWLockExclusive(&Sink->Lock);

	if (Again)
	{
		return MF_E_SHUTDOWN;
	}
	if (Clock)
	{
		IMFPresentationClock_RemoveClockStateSink(Clock, &Sink->Clock);
		IMFPresentationClock_Release(Clock);
	}
	for (DWORD i = 0; i < Sink->StreamCount; i++)
	{
		IMFMediaEventQueue_Shutdown(Sink->Streams[i].Queue);
	}
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE Fmp4Media__BeginFinalize(IMFFinalizableMediaSink* This, IMFAsyncCallback* Callback, IUnknown* State)
{
	Fmp4Sink* Sink = FMP4_MEDIA(This);

	AcquireSRWLockExclusive(&Sink->Lock);
	Fmp4Sink__Close(Sink);
	HRESULT Status = Sink->Failed ? HRESULT_FROM_WIN32(ERROR_WRITE_FAULT) : S_OK;
	ReleaseSRWLockExclusive(&Sink->Lock);

	IMFAsyncResult* Result;
	HRESULT hr = MFCreateAsyncResult(NULL, Callback, State, &Result);
	if (SUCCEEDED(hr))
	{
		IMFAsyncResult_SetStatus(Result, Status);
		hr = MFInvokeCallback(Result);
		IMFAsyncResult_Release(Result);
	}
	return hr;
}

static HRESULT STDMETHODCALLTYPE Fmp4Media__EndFinalize(IMFFinalizableMediaSink* This, IMFAsyncResult* Result)
{
	(void)This;
	return IMFAsyncResult_GetStatus(Result);
}

static IMFFinalizableMediaSinkVtbl Fmp4Media__Vtbl =
{
	.QueryInterface       = &Fmp4Media__QueryInterface,
	.AddRef               = &Fmp4Media__AddRef,
	.Release              = &Fmp4Media__Release,
	.GetCharacteristics   = &Fmp4Media__GetCharacteristics,
	.AddStreamSink        = &Fmp4Media__AddStreamSink,
	.RemoveStreamSink     = &Fmp4Media__RemoveStreamSink,
	.GetStreamSinkCount   = &Fmp4Media__GetStreamSinkCount,
	.GetStreamSinkByIndex = &Fmp4Media__GetStreamSinkByIndex,
	.GetStreamSinkById    = &Fmp4Media__GetStreamSinkById,
	.SetPresentationClock = &Fmp4Media__SetPresentationClock,
	.GetPresentationClock = &Fmp4Media__GetPresentationClock,
	.Shutdown             = &Fmp4Media__Shutdown,
	.BeginFinalize        = &Fmp4Media__BeginFinalize,
	.EndFinalize          = &Fmp4Media__EndFinalize,
};

//
// clock notifications
//

#define FMP4_CLOCK(This) CONTAINING_RECORD(This, Fmp4Sink, Clock)

static HRESULT STDMETHODCALLTYPE Fmp4Clock__QueryInterface(IMFClockStateSink* This, REFIID Riid, void** Object)
{
	return Fmp4Sink__Query(FMP4_CLOCK(This), Riid, Object);
}

static ULONG STDMETHODCALLTYPE Fmp4Clock__AddRef(IMFClockStateSink* This)
{
	return Fmp4Sink__AddRef(FMP4_CLOCK(This));
}

static ULONG STDMETHODCALLTYPE Fmp4Clock__Release(IMFClockStateSink* This)
{
	return Fmp4Sink__Release(FMP4_CLOCK(This));
}

static HRESULT Fmp4Clock__Notify(IMFClockStateSink* This, MediaEventType Type, int Requests)
{
	Fmp4Sink* Sink = FMP4_CLOCK(This);
	for (DWORD i = 0; i < Sink->StreamCount; i++)
	{
		Fmp4Stream__Event(&Sink->Streams[i], Type, NULL);
		for (int r = 0; r < Requests; r++)
		{
			Fmp4Stream__Event(&Sink->Streams[i], MEStreamSinkRequestSample, NULL);
		}
	}
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE Fmp4Clock__OnClockStart(IMFClockStateSink* This, MFTIME SystemTime, LONGLONG Offset)
{
	(void)SystemTime;
	(void)Offset;
	return Fmp4Clock__Notify(This, MEStreamSinkStarted, 4);
}

static HRESULT STDMETHODCALLTYPE Fmp4Clock__OnClockStop(IMFClockStateSink* This, MFTIME SystemTime)
{
	(void)SystemTime;
	return Fmp4Clock__Notify(This, MEStreamSinkStopped, 0);
}

static HRESULT STDMETHODCALLTYPE Fmp4Clock__OnClockPause(IMFClockStateSink* This, MFTIME SystemTime)
{
	(void)SystemTime;
	return Fmp4Clock__Notify(This, MEStreamSinkPaused, 0);
}

static HRESULT STDMETHODCALLTYPE Fmp4Clock__OnClockRestart(IMFClockStateSink* This, MFTIME SystemTime)
{
	(void)SystemTime;
	return Fmp4Clock__Notify(This, MEStreamSinkStarted, 1);
}

static HRESULT STDMETHODCALLTYPE Fmp4Clock__OnClockSetRate(IMFClockStateSink* This, MFTIME SystemTime, float Rate)
{
	(void)SystemTime;
	(void)Rate;
	return Fmp4Clock__Notify(This, MEStreamSinkRateChanged, 0);
}

static IMFClockStateSinkVtbl Fmp4Clock__Vtbl =
{
	.QueryInterface = &Fmp4Clock__QueryInterface,
	.AddRef         = &Fmp4Clock__AddRef,
	.Release        = &Fmp4Clock__Release,
	.OnClockStart   = &Fmp4Clock__OnClockStart,
	.OnClockStop    = &Fmp4Clock__OnClockStop,
	.OnClockPause   = &Fmp4Clock__OnClockPause,
	.OnClockRestart = &Fmp4Clock__OnClockRestart,
	.OnClockSetRate = &Fmp4Clock__OnClockSetRate,
};

//
// creation
//

// Video: HEVC output type. Audio: AAC or FLAC output type, or NULL. On success the caller owns one reference,
// and has to call IMFMediaSink_Shutdown before releasing it
static HRESULT Fmp4Sink_Create(LPCWSTR FileName, IMFMediaType* Video, IMFMediaType* Audio, IMFMediaSink** Result)
{
	*Result = NULL;

	Fmp4Config Config = { .Primaries = 1, .Transfer = 1, .Matrix = 1 };
	UINT64 FrameSize = 0;
	HRESULT hr = IMFMediaType_GetUINT64(Video, &MF_MT_FRAME_SIZE, &FrameSize);
	if (FAILED(hr))
	{
		return hr;
	}
	Config.Width = (uint32_t)(FrameSize >> 32);
	Config.Height = (uint32_t)FrameSize;
	if (Audio)
	{
		GUID Sub = { 0 };
		IMFMediaType_GetGUID(Audio, &MF_MT_SUBTYPE, &Sub);
		Config.Audio = IsEqualGUID(&Sub, &MFAudioFormat_FLAC) ? FMP4_AUDIO_FLAC : FMP4_AUDIO_AAC;

		UINT32 Value = 0;
		IMFMediaType_GetUINT32(Audio, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &Value);
		Config.SampleRate = Value;
		IMFMediaType_GetUINT32(Audio, &MF_MT_AUDIO_NUM_CHANNELS, &Value);
		Config.Channels = Value;
		if (Config.SampleRate == 0 || Config.Channels == 0)
		{
			return MF_E_INVALIDMEDIATYPE;
		}
	}

	Fmp4Sink* Sink = (Fmp4Sink*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Sink));
	if (Sink == NULL)
	{
		return E_OUTOFMEMORY;
	}
	Sink->Media.lpVtbl = &Fmp4Media__Vtbl;
	Sink->Clock.lpVtbl = &Fmp4Clock__Vtbl;
	Sink->RefCount = 1;
	InitializeSRWLock(&Sink->Lock);
	Sink->StreamCount = Audio ? 2 : 1;

	// others may read the file while it is recorded
	Sink->File = CreateFileW(FileName, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (Sink->File == INVALID_HANDLE_VALUE)
	{
		hr = HRESULT_FROM_WIN32(GetLastError());
		HeapFree(GetProcessHeap(), 0, Sink);
		return hr;
	}
	Fmp4_Init(&Sink->Mux, &Config, &Fmp4Sink__Write, Sink->File);

	for (DWORD i = 0; i < Sink->StreamCount; i++)
	{
		Fmp4Stream* S = &Sink->Streams[i];
		S->Stream.lpVtbl = &Fmp4Stream__Vtbl;
		S->Handler.lpVtbl = &Fmp4Handler__Vtbl;
		S->Sink = Sink;
		S->Id = i;
		S->Type = i == 0 ? Video : Audio;
		IMFMediaType_AddRef(S->Type);
		if (FAILED(hr = MFCreateEventQueue(&S->Queue)))
		{
			Fmp4Sink__Release(Sink);
			return hr;
		}
	}

	*Result = (IMFMediaSink*)&Sink->Media;
	return S_OK;
}
