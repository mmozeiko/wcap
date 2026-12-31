#pragma once

#include "wcap.h"
#include "wcap_audio_capture.h"
#include "wcap_mic_fx.h"

//
// Microphone test for settings dialog: captures the selected microphone, applies volume exactly like
// recording does, plays the result to default output device and reports the level for the meter.
// Everything runs on the thread that calls MicTest_Update (UI timer), so changing parameters while testing is safe.
// Use headphones, otherwise speakers feed back into the microphone.
//

typedef struct
{
	bool Active;
	bool PlaybackStarted;
	AudioCapture Capture;
	IAudioClient* RenderClient;
	IAudioRenderClient* Render;
	UINT32 BufferFrames;
	MicFx Fx;
	float LevelDb;          // smoothed level for the meter, dBFS

	// diagnostics, written to wcap.log when the test stops
	ULONGLONG StartTick;
	UINT64 Frames;
	UINT32 Underruns;       // playback queue ran empty (crackle)
	UINT32 Drops;           // blocks thrown away because the queue was too long (clicks)
	UINT32 MaxQueue;        // frames
	float MaxPeakDb;
}
MicTest;

// playback starts when this much sound is queued, and again after every underrun
#define MIC_TEST_PRIME_MSEC      60
// longer queue means output runs slower than capture, data is dropped
#define MIC_TEST_MAX_QUEUE_MSEC  120

// DeviceId empty means default capture device
static bool MicTest_Start(MicTest* Test, LPCWSTR DeviceId, const MicFxParams* Params);
static void MicTest_Stop(MicTest* Test);
static void MicTest_SetParams(MicTest* Test, const MicFxParams* Params);

// call every 10-30 msec while Active
static void MicTest_Update(MicTest* Test);

//
// implementation
//

bool MicTest_Start(MicTest* Test, LPCWSTR DeviceId, const MicFxParams* Params)
{
	ZeroMemory(Test, sizeof(*Test));

	if (!AudioCapture_StartMicrophone(&Test->Capture, DeviceId))
	{
		return false;
	}

	const WAVEFORMATEX* Format = Test->Capture.Format;
	bool Ok = false;

	if (AudioCapture_IsFloat32(Format))
	{
		IMMDeviceEnumerator* Enumerator = NULL;
		IMMDevice* Device = NULL;
		IAudioClient* Client = NULL;

		if (SUCCEEDED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void**)&Enumerator)) &&
			SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eConsole, &Device)) &&
			SUCCEEDED(IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void**)&Client)))
		{
			// let Windows convert microphone format (rate, channels) to whatever output device uses
			const DWORD Flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
			IAudioRenderClient* Render = NULL;
			UINT32 BufferFrames = 0;

			if (SUCCEEDED(IAudioClient_Initialize(Client, AUDCLNT_SHAREMODE_SHARED, Flags, MF_UNITS_PER_SECOND / 5, 0, Format, NULL)) &&
				SUCCEEDED(IAudioClient_GetBufferSize(Client, &BufferFrames)) &&
				SUCCEEDED(IAudioClient_GetService(Client, &IID_IAudioRenderClient, (void**)&Render)))
			{
				Test->RenderClient = Client;
				Test->Render = Render;
				Test->BufferFrames = BufferFrames;
				Client = NULL;
				Ok = true;
			}
		}

		if (Client)
		{
			IAudioClient_Release(Client);
		}
		if (Device)
		{
			IMMDevice_Release(Device);
		}
		if (Enumerator)
		{
			IMMDeviceEnumerator_Release(Enumerator);
		}
	}

	if (!Ok)
	{
		AudioCapture_Flush(&Test->Capture);
		AudioCapture_Stop(&Test->Capture);
		return false;
	}

	MicFx_Init(&Test->Fx, Format->nSamplesPerSec, Format->nChannels, Params);
	Test->LevelDb = -100.0f;
	Test->MaxPeakDb = -100.0f;
	Test->StartTick = GetTickCount64();
	Test->Active = true;
	Log(L"MicTest: started, microphone format %u Hz, %u ch, %u bit, render buffer %u frames", (unsigned)Format->nSamplesPerSec, (unsigned)Format->nChannels, (unsigned)Format->wBitsPerSample, (unsigned)Test->BufferFrames);
	return true;
}

void MicTest_Stop(MicTest* Test)
{
	if (!Test->Active)
	{
		return;
	}
	Test->Active = false;

	Log(L"MicTest: stopped after %.1f s, %llu frames, playback underruns=%u, dropped blocks=%u, capture discontinuities=%u, longest queue=%u ms, peak=%.1f dBFS",
		(double)(GetTickCount64() - Test->StartTick) / 1000.0, (unsigned long long)Test->Frames, (unsigned)Test->Underruns, (unsigned)Test->Drops,
		(unsigned)atomic_load_explicit(&Test->Capture.DiscontPackets, memory_order_relaxed),
		(unsigned)((UINT64)Test->MaxQueue * 1000 / Test->Capture.Format->nSamplesPerSec), Test->MaxPeakDb);

	if (Test->PlaybackStarted)
	{
		IAudioClient_Stop(Test->RenderClient);
		Test->PlaybackStarted = false;
	}
	IAudioRenderClient_Release(Test->Render);
	IAudioClient_Release(Test->RenderClient);
	Test->Render = NULL;
	Test->RenderClient = NULL;

	AudioCapture_Flush(&Test->Capture);
	AudioCapture_Stop(&Test->Capture);
}

void MicTest_SetParams(MicTest* Test, const MicFxParams* Params)
{
	if (Test->Active)
	{
		MicFx_SetParams(&Test->Fx, Params);
	}
}

void MicTest_Update(MicTest* Test)
{
	if (!Test->Active)
	{
		return;
	}

	const UINT32 Rate = Test->Capture.Format->nSamplesPerSec;
	const UINT32 BytesPerFrame = Test->Capture.Format->nBlockAlign;
	float BlockDb = -100.0f;

	AudioCaptureData Data;
	while (AudioCapture_GetData(&Test->Capture, &Data, 0))
	{
		const UINT32 Frames = (UINT32)Data.Count;

		MicFx_Process(&Test->Fx, (float*)Data.Samples, Frames);
		float Db = MicFx_PeakDb(&Test->Fx);
		if (Db > BlockDb)
		{
			BlockDb = Db;
		}
		if (Db > Test->MaxPeakDb)
		{
			Test->MaxPeakDb = Db;
		}
		Test->Frames += Frames;

		UINT32 Padding = 0;
		if (SUCCEEDED(IAudioClient_GetCurrentPadding(Test->RenderClient, &Padding)))
		{
			if (Padding > Test->MaxQueue)
			{
				Test->MaxQueue = Padding;
			}

			// queue is empty while playing: output ran dry, this is the crackle. Stop, and start again when enough is queued
			if (Test->PlaybackStarted && Padding == 0)
			{
				Test->Underruns++;
				if (Test->Underruns <= 10)
				{
					Log(L"MicTest: playback underrun #%u (%.1f s after start)", (unsigned)Test->Underruns, (double)(GetTickCount64() - Test->StartTick) / 1000.0);
				}
				IAudioClient_Stop(Test->RenderClient);
				IAudioClient_Reset(Test->RenderClient);
				Test->PlaybackStarted = false;
			}

			// output queue longer than 120 msec means output runs slower than capture: drop data instead of delaying voice more and more
			if (Padding >= Rate * MIC_TEST_MAX_QUEUE_MSEC / 1000)
			{
				Test->Drops++;
				if (Test->Drops <= 10)
				{
					Log(L"MicTest: dropped block, queue %u ms (#%u)", (unsigned)((UINT64)Padding * 1000 / Rate), (unsigned)Test->Drops);
				}
			}
			if (Padding < Rate * MIC_TEST_MAX_QUEUE_MSEC / 1000 && Padding < Test->BufferFrames)
			{
				UINT32 Count = Test->BufferFrames - Padding;
				if (Count > Frames)
				{
					Count = Frames;
				}

				BYTE* Buffer = NULL;
				if (Count != 0 && SUCCEEDED(IAudioRenderClient_GetBuffer(Test->Render, Count, &Buffer)))
				{
					CopyMemory(Buffer, Data.Samples, (size_t)Count * BytesPerFrame);
					IAudioRenderClient_ReleaseBuffer(Test->Render, Count, 0);
					Padding += Count;
				}
			}

			// start output when some data is already queued, so it does not run dry right away
			if (!Test->PlaybackStarted && Padding >= Rate * MIC_TEST_PRIME_MSEC / 1000)
			{
				if (SUCCEEDED(IAudioClient_Start(Test->RenderClient)))
				{
					Test->PlaybackStarted = true;
				}
			}
		}

		AudioCapture_ReleaseData(&Test->Capture, &Data);
	}

	// meter: instant attack, slow fall (about 40 dB per second)
	if (BlockDb > Test->LevelDb)
	{
		Test->LevelDb = BlockDb;
	}
	else
	{
		Test->LevelDb -= 0.8f;
		if (Test->LevelDb < -100.0f)
		{
			Test->LevelDb = -100.0f;
		}
	}
}
