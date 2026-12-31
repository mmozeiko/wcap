#pragma once

#include "wcap.h"

//
// Writes microphone audio to separate 16-bit PCM wav file.
// File timeline starts at given video start time, so wav file is in sync with video file:
// when microphone starts late, silence is inserted at beginning; gaps in data are filled with silence.
// Wav header is refreshed every few seconds, so file stays playable even if application crashes.
//

typedef struct
{
	HANDLE File;
	WCHAR Path[MAX_PATH];
	uint32_t Rate;
	uint32_t Channels;
	uint64_t Freq;         // QPC frequency
	uint64_t StartTime;    // QPC ticks, time of first frame in file, 0 until first write
	uint64_t Frames;       // frames written so far
	uint64_t HeaderFrames; // frames count when header was updated last time
	bool Failed;
}
MicWav;

static bool MicWav_Open(MicWav* Wav, LPCWSTR Path, const WAVEFORMATEX* Format, uint64_t Freq);

// StartTime is video start time, used only on first call
static void MicWav_Write(MicWav* Wav, const float* Samples, uint32_t Frames, uint64_t Time, uint64_t StartTime);

// finalizes header, deletes file if nothing was recorded
static void MicWav_Close(MicWav* Wav);

//
// implementation
//

#pragma pack(push, 1)
typedef struct
{
	char Riff[4];
	uint32_t RiffSize;
	char Wave[4];
	char Fmt[4];
	uint32_t FmtSize;
	uint16_t Tag;
	uint16_t Channels;
	uint32_t Rate;
	uint32_t ByteRate;
	uint16_t BlockAlign;
	uint16_t Bits;
	char Data[4];
	uint32_t DataSize;
}
MicWavHeader;
#pragma pack(pop)

_Static_assert(sizeof(MicWavHeader) == 44, "wav header must be 44 bytes");

#define MIC_WAV_TOLERANCE_MSEC     30
#define MIC_WAV_HEADER_UPDATE_SEC  5
#define MIC_WAV_MAX_DATA_BYTES     0xFFFFF000ULL

static void MicWav__WriteBytes(MicWav* Wav, const void* Data, uint32_t Bytes)
{
	DWORD Written = 0;
	if (!WriteFile(Wav->File, Data, Bytes, &Written, NULL) || Written != Bytes)
	{
		Wav->Failed = true;
	}
}

static void MicWav__WriteHeader(MicWav* Wav)
{
	uint32_t DataSize = (uint32_t)(Wav->Frames * Wav->Channels * sizeof(int16_t));

	MicWavHeader Header =
	{
		.Riff = { 'R', 'I', 'F', 'F' },
		.RiffSize = 36 + DataSize,
		.Wave = { 'W', 'A', 'V', 'E' },
		.Fmt = { 'f', 'm', 't', ' ' },
		.FmtSize = 16,
		.Tag = 1, // PCM
		.Channels = (uint16_t)Wav->Channels,
		.Rate = Wav->Rate,
		.ByteRate = Wav->Rate * Wav->Channels * (uint32_t)sizeof(int16_t),
		.BlockAlign = (uint16_t)(Wav->Channels * sizeof(int16_t)),
		.Bits = 16,
		.Data = { 'd', 'a', 't', 'a' },
		.DataSize = DataSize,
	};

	LARGE_INTEGER Zero = { 0 };
	SetFilePointerEx(Wav->File, Zero, NULL, FILE_BEGIN);
	MicWav__WriteBytes(Wav, &Header, sizeof(Header));
	SetFilePointerEx(Wav->File, Zero, NULL, FILE_END);
	Wav->HeaderFrames = Wav->Frames;
}

static void MicWav__WriteSamples(MicWav* Wav, const float* Samples, uint64_t Count)
{
	int16_t Block[4096];
	while (Count != 0 && !Wav->Failed)
	{
		uint32_t N = Count > 4096 ? 4096 : (uint32_t)Count;
		for (uint32_t i = 0; i < N; i++)
		{
			float V = Samples[i] * 32767.0f;
			if (V > 32767.0f) V = 32767.0f;
			else if (V < -32768.0f) V = -32768.0f;
			Block[i] = (int16_t)(V >= 0.0f ? V + 0.5f : V - 0.5f);
		}
		MicWav__WriteBytes(Wav, Block, N * (uint32_t)sizeof(int16_t));
		Samples += N;
		Count -= N;
	}
}

static void MicWav__WriteSilence(MicWav* Wav, uint64_t Frames)
{
	int16_t Block[4096] = { 0 };
	uint64_t Count = Frames * Wav->Channels;
	while (Count != 0 && !Wav->Failed)
	{
		uint32_t N = Count > 4096 ? 4096 : (uint32_t)Count;
		MicWav__WriteBytes(Wav, Block, N * (uint32_t)sizeof(int16_t));
		Count -= N;
	}
	Wav->Frames += Frames;
}

bool MicWav_Open(MicWav* Wav, LPCWSTR Path, const WAVEFORMATEX* Format, uint64_t Freq)
{
	ZeroMemory(Wav, sizeof(*Wav));
	Wav->File = INVALID_HANDLE_VALUE;

	if (!AudioCapture_IsFloat32(Format) || Format->nChannels == 0 || Format->nSamplesPerSec == 0)
	{
		return false;
	}

	HANDLE File = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (File == INVALID_HANDLE_VALUE)
	{
		return false;
	}

	Wav->File = File;
	lstrcpynW(Wav->Path, Path, MAX_PATH);
	Wav->Rate = Format->nSamplesPerSec;
	Wav->Channels = Format->nChannels;
	Wav->Freq = Freq;

	MicWav__WriteHeader(Wav);
	if (Wav->Failed)
	{
		CloseHandle(Wav->File);
		DeleteFileW(Path);
		Wav->File = INVALID_HANDLE_VALUE;
		return false;
	}

	return true;
}

void MicWav_Write(MicWav* Wav, const float* Samples, uint32_t Frames, uint64_t Time, uint64_t StartTime)
{
	if (Wav->File == INVALID_HANDLE_VALUE || Wav->Failed || Frames == 0 || Samples == NULL)
	{
		return;
	}

	if (Wav->StartTime == 0)
	{
		Wav->StartTime = StartTime;
	}

	const uint32_t Channels = Wav->Channels;

	// data before video start is not needed
	if (Time < Wav->StartTime)
	{
		uint64_t Skip = (Wav->StartTime - Time) * Wav->Rate / Wav->Freq;
		if (Skip >= Frames)
		{
			return;
		}
		Samples += (size_t)Skip * Channels;
		Frames -= (uint32_t)Skip;
		Time = Wav->StartTime;
	}

	// first chunk is placed exactly, later ones allow small jitter
	const uint64_t Tolerance = Wav->Frames == 0 ? 0 : Wav->Freq * MIC_WAV_TOLERANCE_MSEC / 1000;
	uint64_t Expected = Wav->StartTime + Wav->Frames * Wav->Freq / Wav->Rate;

	if (Time > Expected + Tolerance)
	{
		// microphone started late or has a gap, fill with silence to keep file in sync with video
		uint64_t Gap = (Time - Expected) * Wav->Rate / Wav->Freq;
		if ((Wav->Frames + Gap + Frames) * Channels * sizeof(int16_t) > MIC_WAV_MAX_DATA_BYTES)
		{
			Wav->Failed = true;
			return;
		}
		MicWav__WriteSilence(Wav, Gap);
	}
	else if (Time + Tolerance < Expected)
	{
		// microphone clock is ahead, skip overlapping data
		uint64_t Skip = (Expected - Time) * Wav->Rate / Wav->Freq;
		if (Skip >= Frames)
		{
			return;
		}
		Samples += (size_t)Skip * Channels;
		Frames -= (uint32_t)Skip;
	}

	if ((Wav->Frames + Frames) * Channels * sizeof(int16_t) > MIC_WAV_MAX_DATA_BYTES)
	{
		// wav file cannot grow anymore
		Wav->Failed = true;
		return;
	}

	MicWav__WriteSamples(Wav, Samples, (uint64_t)Frames * Channels);
	Wav->Frames += Frames;

	if (Wav->Frames - Wav->HeaderFrames >= (uint64_t)Wav->Rate * MIC_WAV_HEADER_UPDATE_SEC)
	{
		MicWav__WriteHeader(Wav);
	}
}

void MicWav_Close(MicWav* Wav)
{
	if (Wav->File == INVALID_HANDLE_VALUE)
	{
		return;
	}

	if (Wav->Frames != 0)
	{
		MicWav__WriteHeader(Wav);
		CloseHandle(Wav->File);
	}
	else
	{
		CloseHandle(Wav->File);
		DeleteFileW(Wav->Path);
	}
	Wav->File = INVALID_HANDLE_VALUE;
}
