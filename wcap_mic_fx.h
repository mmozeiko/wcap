#pragma once

#include "wcap.h"

//
// Microphone processing: volume and soft limiter.
// Works in place on interleaved 32-bit float samples (WASAPI shared mode always gives that).
//
// - volume is a plain multiplier (100% = untouched, 200% = +6 dB, 400% = +12 dB)
// - soft limiter rounds off peaks above 0.9, so a high volume setting never makes hard digital clicks
//
// When volume is 100%, MicFx_Process does nothing and samples stay bit-exact.
//

#define MIC_FX_VOLUME_MIN    0
#define MIC_FX_VOLUME_MAX    400
#define MIC_FX_VOLUME_DEFAULT 100

// all settings in one place
typedef struct
{
	DWORD Volume;           // percent, 0..MIC_FX_VOLUME_MAX
}
MicFxParams;

typedef struct
{
	uint32_t Channels;
	uint32_t Rate;

	float Gain;           // linear multiplier
	bool Active;          // false when Process() has nothing to do

	// level of the last processed block, after all processing, 0..1
	float Peak;
}
MicFx;

static void MicFx_Init(MicFx* Fx, uint32_t Rate, uint32_t Channels, const MicFxParams* Params);

// can be called any time from the same thread that calls MicFx_Process
static void MicFx_SetParams(MicFx* Fx, const MicFxParams* Params);

static void MicFx_Process(MicFx* Fx, float* Samples, uint32_t Frames);

// level in dBFS of the last processed block, -100 when silent
static float MicFx_PeakDb(const MicFx* Fx);

// frames the output is behind the input, caller moves timestamps of processed audio back by this much (always 0 now)
static uint32_t MicFx_LatencyFrames(const MicFx* Fx);

//
// implementation
//

#define MIC_FX_LIMIT_START    0.9f

void MicFx_SetParams(MicFx* Fx, const MicFxParams* Params)
{
	DWORD VolumePercent = Params->Volume;
	if (VolumePercent > MIC_FX_VOLUME_MAX) VolumePercent = MIC_FX_VOLUME_MAX;

	Fx->Gain = (float)VolumePercent / 100.0f;
	Fx->Active = Fx->Gain != 1.0f;
}

void MicFx_Init(MicFx* Fx, uint32_t Rate, uint32_t Channels, const MicFxParams* Params)
{
	ZeroMemory(Fx, sizeof(*Fx));

	Fx->Rate = Rate ? Rate : 48000;
	Fx->Channels = Channels ? Channels : 1;

	MicFx_SetParams(Fx, Params);
}

static float MicFx__Limit(float X)
{
	float A = fabsf(X);
	if (A <= MIC_FX_LIMIT_START)
	{
		return X;
	}
	float Y = MIC_FX_LIMIT_START + (1.0f - MIC_FX_LIMIT_START) * tanhf((A - MIC_FX_LIMIT_START) / (1.0f - MIC_FX_LIMIT_START));
	return X < 0.0f ? -Y : Y;
}

void MicFx_Process(MicFx* Fx, float* Samples, uint32_t Frames)
{
	if (Samples == NULL || Frames == 0)
	{
		return;
	}

	const uint32_t Count = Frames * Fx->Channels;
	const float Gain = Fx->Gain;
	const bool Apply = Fx->Active;
	float BlockPeak = 0.0f;

	// when volume is 100% samples stay untouched, but the meter in settings still needs to know the level
	for (uint32_t i = 0; i < Count; i++)
	{
		float Y = Apply ? MicFx__Limit(Samples[i] * Gain) : Samples[i];
		Samples[i] = Y;
		float A = fabsf(Y);
		if (A > BlockPeak) BlockPeak = A;
	}

	Fx->Peak = BlockPeak;
}

float MicFx_PeakDb(const MicFx* Fx)
{
	if (Fx->Peak <= 0.00001f)
	{
		return -100.0f;
	}
	return 20.0f * log10f(Fx->Peak);
}

uint32_t MicFx_LatencyFrames(const MicFx* Fx)
{
	(void)Fx;
	return 0;
}
