#pragma once

#include "wcap.h"

//
// Mixes microphone audio into system audio chunk by chunk.
// System audio is the master clock, microphone data is converted to system format (rate, channels),
// kept in a small FIFO with timestamps, and added to system audio samples that cover the same time.
// Both formats must be 32-bit float, which is what WASAPI shared mode always gives.
//

typedef struct
{
	float* Fifo;           // interleaved, OutChannels floats per frame
	uint32_t Capacity;     // in frames
	uint32_t Count;        // in frames
	uint64_t FifoTime;     // time (QPC ticks) of first frame in fifo
	bool Started;

	uint32_t OutRate;
	uint32_t OutChannels;
	uint32_t InRate;
	uint32_t InChannels;
	uint64_t Freq;         // QPC frequency

	// linear resampler state
	double Pos;            // position of next output sample in input frames, relative to start of next input chunk
	float PrevL;
	float PrevR;

	// diagnostics
	uint64_t StallLogTime; // QPC time of last "microphone stalled" log line, it is logged at most once per 10 seconds
	uint32_t GapCount;
	uint32_t SkipCount;
}
MicMixer;

static bool MicMixer_Create(MicMixer* Mixer, const WAVEFORMATEX* Out, const WAVEFORMATEX* In, uint64_t Freq);
static void MicMixer_Destroy(MicMixer* Mixer);

// push captured microphone data
static void MicMixer_Push(MicMixer* Mixer, const float* Samples, uint32_t Frames, uint64_t Time);

// returns true if microphone data for given system audio chunk is still not fully available
// Now is current QPC time, used to detect stalled microphone (stalled microphone must never block system audio)
static bool MicMixer_MustWait(MicMixer* Mixer, uint64_t Time, uint32_t Frames, uint64_t Now);

// adds microphone audio to system audio chunk, modifies samples in place
static void MicMixer_Mix(MicMixer* Mixer, float* Samples, uint32_t Frames, uint64_t Time);

//
// implementation
//

#define MIC_MIXER_TOLERANCE_MSEC 30
#define MIC_MIXER_MAX_WAIT_MSEC  150
#define MIC_MIXER_STALL_MSEC     400  // system audio chunk older than this is never delayed for microphone

static uint64_t MicMixer__Ticks(const MicMixer* Mixer, uint64_t Frames)
{
	return Frames * Mixer->Freq / Mixer->OutRate;
}

static void MicMixer__GetLR(const float* In, uint32_t Channels, int64_t Index, float* L, float* R)
{
	const float* Frame = In + (size_t)Index * Channels;
	*L = Frame[0];
	*R = Channels > 1 ? Frame[1] : Frame[0];
}

static void MicMixer__Consume(MicMixer* Mixer, uint32_t Frames)
{
	if (Frames == 0)
	{
		return;
	}
	Assert(Frames <= Mixer->Count);

	uint32_t Remaining = Mixer->Count - Frames;
	if (Remaining != 0)
	{
		MoveMemory(Mixer->Fifo, Mixer->Fifo + (size_t)Frames * Mixer->OutChannels, (size_t)Remaining * Mixer->OutChannels * sizeof(float));
	}
	Mixer->Count = Remaining;
	Mixer->FifoTime += MicMixer__Ticks(Mixer, Frames);
}

bool MicMixer_Create(MicMixer* Mixer, const WAVEFORMATEX* Out, const WAVEFORMATEX* In, uint64_t Freq)
{
	ZeroMemory(Mixer, sizeof(*Mixer));

	if (!AudioCapture_IsFloat32(Out) || !AudioCapture_IsFloat32(In) || Out->nChannels == 0 || In->nChannels == 0 || Out->nSamplesPerSec == 0 || In->nSamplesPerSec == 0)
	{
		return false;
	}

	Mixer->OutRate = Out->nSamplesPerSec;
	Mixer->OutChannels = Out->nChannels;
	Mixer->InRate = In->nSamplesPerSec;
	Mixer->InChannels = In->nChannels;
	Mixer->Freq = Freq;

	// 2 seconds of microphone data is way more than needed
	Mixer->Capacity = 2 * Mixer->OutRate;
	Mixer->Fifo = (float*)HeapAlloc(GetProcessHeap(), 0, (size_t)Mixer->Capacity * Mixer->OutChannels * sizeof(float));
	if (Mixer->Fifo == NULL)
	{
		return false;
	}

	return true;
}

void MicMixer_Destroy(MicMixer* Mixer)
{
	if (Mixer->Fifo)
	{
		HeapFree(GetProcessHeap(), 0, Mixer->Fifo);
		Mixer->Fifo = NULL;
	}
}

void MicMixer_Push(MicMixer* Mixer, const float* In, uint32_t Frames, uint64_t Time)
{
	if (Frames == 0 || In == NULL)
	{
		return;
	}

	const uint64_t Tolerance = Mixer->Freq * MIC_MIXER_TOLERANCE_MSEC / 1000;

	if (!Mixer->Started)
	{
		Mixer->Started = true;
		Mixer->FifoTime = Time;
		Mixer->Count = 0;
		Mixer->Pos = 0.0;
	}
	else
	{
		uint64_t Expected = Mixer->FifoTime + MicMixer__Ticks(Mixer, Mixer->Count);
		if (Time > Expected + Tolerance)
		{
			// gap in microphone data, fill it with silence
			uint64_t GapFrames = (Time - Expected) * Mixer->OutRate / Mixer->Freq;
			uint64_t Free = Mixer->Capacity - Mixer->Count;
			if (GapFrames > Free)
			{
				GapFrames = Free;
			}
			ZeroMemory(Mixer->Fifo + (size_t)Mixer->Count * Mixer->OutChannels, (size_t)GapFrames * Mixer->OutChannels * sizeof(float));
			Mixer->Count += (uint32_t)GapFrames;
			Mixer->GapCount++;
			Mixer->Pos = 0.0;
		}
		else if (Time + Tolerance < Expected)
		{
			// microphone clock is running ahead, skip overlapping input
			Mixer->SkipCount++;
			uint64_t Skip = (Expected - Time) * Mixer->InRate / Mixer->Freq;
			if (Skip >= Frames)
			{
				return;
			}
			In += (size_t)Skip * Mixer->InChannels;
			Frames -= (uint32_t)Skip;
			Mixer->Pos = 0.0;
		}
	}

	const double Step = (double)Mixer->InRate / (double)Mixer->OutRate;
	const uint32_t InChannels = Mixer->InChannels;
	const uint32_t OutChannels = Mixer->OutChannels;
	float* Out = Mixer->Fifo + (size_t)Mixer->Count * OutChannels;

	while (Mixer->Count < Mixer->Capacity)
	{
		// floor() for Pos >= -1
		int64_t Index = (int64_t)(Mixer->Pos + 1.0) - 1;
		if (Index > (int64_t)Frames - 2)
		{
			break;
		}

		float Frac = (float)(Mixer->Pos - (double)Index);

		float AL, AR, BL, BR;
		if (Index < 0)
		{
			AL = Mixer->PrevL;
			AR = Mixer->PrevR;
		}
		else
		{
			MicMixer__GetLR(In, InChannels, Index, &AL, &AR);
		}
		MicMixer__GetLR(In, InChannels, Index + 1, &BL, &BR);

		float L = AL + (BL - AL) * Frac;
		float R = AR + (BR - AR) * Frac;

		if (OutChannels == 1)
		{
			Out[0] = (L + R) * 0.5f;
		}
		else
		{
			Out[0] = L;
			Out[1] = R;
			for (uint32_t c = 2; c < OutChannels; c++)
			{
				Out[c] = 0.0f;
			}
		}
		Out += OutChannels;
		Mixer->Count++;
		Mixer->Pos += Step;
	}

	MicMixer__GetLR(In, InChannels, (int64_t)Frames - 1, &Mixer->PrevL, &Mixer->PrevR);
	Mixer->Pos -= (double)Frames;
	if (Mixer->Pos < -1.0)
	{
		Mixer->Pos = -1.0;
	}
}

bool MicMixer_MustWait(MicMixer* Mixer, uint64_t Time, uint32_t Frames, uint64_t Now)
{
	if (!Mixer->Started)
	{
		return false;
	}

	uint64_t ChunkEnd = Time + MicMixer__Ticks(Mixer, Frames);

	// Microphone stopped delivering data (USB hiccup, device reset, driver stall).
	// The chunk that waits for it never gets newer, so the check below would be true forever:
	// system audio stops flowing, sink writer starves and the whole recording freezes.
	// If chunk is already old by wall clock, mic data is not coming - go on without it.
	if (Now > ChunkEnd && Now - ChunkEnd > Mixer->Freq * MIC_MIXER_STALL_MSEC / 1000)
	{
		if (Mixer->StallLogTime == 0 || Now - Mixer->StallLogTime > Mixer->Freq * 10)
		{
			Mixer->StallLogTime = Now;
			Log(L"MicMixer: microphone data stopped arriving, not waiting for it anymore (system audio continues without mic)");
		}
		return false;
	}

	uint64_t FifoEnd = Mixer->FifoTime + MicMixer__Ticks(Mixer, Mixer->Count);
	if (FifoEnd >= ChunkEnd)
	{
		return false;
	}

	// wait only when microphone is slightly behind, if it is far behind then it stalled and we should not block system audio
	return ChunkEnd - FifoEnd < Mixer->Freq * MIC_MIXER_MAX_WAIT_MSEC / 1000;
}

void MicMixer_Mix(MicMixer* Mixer, float* Samples, uint32_t Frames, uint64_t Time)
{
	if (!Mixer->Started || Samples == NULL)
	{
		return;
	}

	const uint32_t Channels = Mixer->OutChannels;

	int64_t Offset = (int64_t)(Time - Mixer->FifoTime) * (int64_t)Mixer->OutRate / (int64_t)Mixer->Freq;
	uint32_t Start = 0;

	if (Offset > 0)
	{
		// microphone data older than this chunk is not needed anymore
		uint32_t Drop = (uint32_t)(Offset < (int64_t)Mixer->Count ? Offset : (int64_t)Mixer->Count);
		MicMixer__Consume(Mixer, Drop);
		if (Offset > (int64_t)Drop)
		{
			// microphone is behind, nothing to drop
			Mixer->FifoTime = Time;
		}
	}
	else if (Offset < 0)
	{
		// microphone data starts after beginning of this chunk
		Start = (uint32_t)(-Offset < (int64_t)Frames ? -Offset : (int64_t)Frames);
	}

	uint32_t Take = Frames - Start;
	if (Take > Mixer->Count)
	{
		Take = Mixer->Count;
	}

	float* Dst = Samples + (size_t)Start * Channels;
	const float* Src = Mixer->Fifo;
	for (uint32_t i = 0; i < Take * Channels; i++)
	{
		float Sample = Dst[i] + Src[i];
		if (Sample > 1.0f) Sample = 1.0f;
		else if (Sample < -1.0f) Sample = -1.0f;
		Dst[i] = Sample;
	}

	MicMixer__Consume(Mixer, Take);
}
