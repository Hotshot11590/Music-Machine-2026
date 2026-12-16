#include "MusicMachineSynth.h"

#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	float MidiToHz(float Midi) { return 440.f * FMath::Pow(2.f, (Midi - 69.f) / 12.f); }

	// Band-limited sawtooth correction (PolyBLEP).
	float PolyBlep(float T, float Dt)
	{
		if (T < Dt) { T /= Dt; return T + T - T * T - 1.f; }
		if (T > 1.f - Dt) { T = (T - 1.f) / Dt; return T * T + T + T + 1.f; }
		return 0.f;
	}

	uint32 ReadU32(const uint8* P) { return P[0] | (P[1] << 8) | (P[2] << 16) | (P[3] << 24); }
	uint16 ReadU16(const uint8* P) { return P[0] | (P[1] << 8); }

	// Reads a 16-bit PCM WAV into mono floats.
	bool LoadWav(const FString& Path, TArray<float>& Out, float& OutRate)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 44) return false;
		const uint8* D = Bytes.GetData();
		if (FMemory::Memcmp(D, "RIFF", 4) != 0 || FMemory::Memcmp(D + 8, "WAVE", 4) != 0) return false;
		int32 Channels = 0, Bits = 0, Pos = 12;
		uint32 Rate = 0;
		while (Pos + 8 <= Bytes.Num())
		{
			const uint32 Size = ReadU32(D + Pos + 4);
			const uint8* Body = D + Pos + 8;
			if (FMemory::Memcmp(D + Pos, "fmt ", 4) == 0 && Size >= 16)
			{
				if (ReadU16(Body) != 1) return false;  // PCM only
				Channels = ReadU16(Body + 2);
				Rate = ReadU32(Body + 4);
				Bits = ReadU16(Body + 14);
			}
			else if (FMemory::Memcmp(D + Pos, "data", 4) == 0)
			{
				if (Bits != 16 || Channels < 1) return false;
				const int32 Frames = FMath::Min<int64>(Size, Bytes.Num() - (Pos + 8)) / (2 * Channels);
				Out.SetNumUninitialized(Frames);
				for (int32 i = 0; i < Frames; ++i)
				{
					float Sum = 0.f;
					for (int32 c = 0; c < Channels; ++c)
					{
						Sum += (int16)ReadU16(Body + (i * Channels + c) * 2) / 32768.f;
					}
					Out[i] = Sum / Channels;
				}
				OutRate = (float)Rate;
				return Frames > 0;
			}
			Pos += 8 + Size + (Size & 1);
		}
		return false;
	}
}

UMusicMachineSynth::UMusicMachineSynth(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	NumChannels = 2;
	bIsUISound = true;  // keeps playing on the title screen and when paused
	bAutoActivate = false;
}

void UMusicMachineSynth::LoadSamples(const TArray<FString>& ContentPaths)
{
	Samples.Reset();
	SampleRates.Reset();
	for (const FString& Rel : ContentPaths)
	{
		TArray<float>& S = Samples.AddDefaulted_GetRef();
		float R = 44100.f;
		if (!LoadWav(FPaths::ProjectContentDir() / Rel, S, R))
		{
			S.Reset();
		}
		SampleRates.Add(R);
	}
}

bool UMusicMachineSynth::Init(int32& SampleRate)
{
	Rate = (float)SampleRate;
	Voices.SetNum(MaxVoices);
	Rng.Initialize(1234);
	Send.Reserve(4096);
	SetupReverb();
	return true;
}

void UMusicMachineSynth::SetupReverb()
{
	// A small Freeverb-style room: 4 damped combs and 2 allpasses per side, right side slightly longer.
	static const int32 CombLen[4] = { 1116, 1277, 1422, 1557 };
	static const int32 ApLen[2] = { 556, 341 };
	const float Scale = Rate / 44100.f;
	for (int32 Ch = 0; Ch < 2; ++Ch)
	{
		for (int32 c = 0; c < 4; ++c)
		{
			Combs[Ch][c].Buf.Init(0.f, FMath::RoundToInt((CombLen[c] + Ch * 23) * Scale));
			Combs[Ch][c].Pos = 0;
			Combs[Ch][c].Store = 0.f;
		}
		for (int32 a = 0; a < 2; ++a)
		{
			Allpasses[Ch][a].Buf.Init(0.f, FMath::RoundToInt((ApLen[a] + Ch * 23) * Scale));
			Allpasses[Ch][a].Pos = 0;
		}
		DcIn[Ch] = DcOut[Ch] = 0.f;
	}
}

void UMusicMachineSynth::SetVolume(float InVolume)
{
	SynthCommand([this, InVolume]() { Volume = InVolume; });
}

UMusicMachineSynth::FVoice& UMusicMachineSynth::Allocate()
{
	FVoice* Oldest = &Voices[0];
	for (FVoice& V : Voices)
	{
		if (!V.bActive) return V;
		if (V.T > Oldest->T) Oldest = &V;
	}
	return *Oldest;
}

TArray<UMusicMachineSynth::FNote> UMusicMachineSynth::BuildNotes(int32 Column, FName Instrument, int32 Lane, TArrayView<const int32> Midi, float Velocity, float MaxSeconds) const
{
	const FString Id = Instrument.ToString().ToLower();
	FNote Base;
	Base.Column = Column;
	Base.Lane = Lane;
	Base.Pan = FMath::Clamp((Column - 4) * 0.16f, -0.7f, 0.7f);  // the band spread left to right
	Base.Bright = FMath::Clamp(Velocity, 0.f, 1.f);
	Base.MaxT = MaxSeconds;
	Base.ReleaseTau = 0.08f;
	int32 MaxNotes = 1;     // chord notes to sound
	bool bFoldHigh = false; // glockenspiel: keep it sweet, not piercing

	if (Id == TEXT("drums"))
	{
		const int32 SampleIndex = FMath::Abs(Lane) % FMath::Max(1, Samples.Num());
		const bool bHasSample = Samples.IsValidIndex(SampleIndex) && Samples[SampleIndex].Num() > 0;
		Base.Kind = bHasSample ? EKind::Sample : EKind::Shaker;
		Base.Sample = bHasSample ? SampleIndex : -1;
		Base.Gain = bHasSample ? 0.8f : 0.5f;
		static const float LaneSpread[4] = { -0.25f, 0.25f, -0.1f, 0.15f };
		Base.Pan += LaneSpread[FMath::Abs(Lane) % 4];
		Base.Send = 0.10f;
		Base.MaxT = 4.f;
	}
	else if (Id == TEXT("bass"))     { Base.Kind = EKind::Bass;     Base.Gain = 0.85f; Base.MaxT = FMath::Max(MaxSeconds, 1.2f); Base.Send = 0.06f; Base.ReleaseTau = 0.06f; }
	else if (Id == TEXT("lights"))   { Base.Kind = EKind::Bell;     Base.Gain = 0.30f; Base.MaxT = FMath::Max(MaxSeconds, 2.5f); Base.Send = 0.35f; Base.ReleaseTau = 0.6f; bFoldHigh = true; }
	else if (Id == TEXT("theremin")) { Base.Kind = EKind::Theremin; Base.Gain = 0.26f; Base.Send = 0.30f; Base.ReleaseTau = 0.15f; Base.bGlide = true; }
	else if (Id == TEXT("piano"))    { Base.Kind = EKind::Piano;    Base.Gain = 0.36f; Base.MaxT = FMath::Max(MaxSeconds, 3.f); Base.Send = 0.25f; Base.ReleaseTau = 0.3f; MaxNotes = 5; }
	else if (Id == TEXT("viola") || Id == TEXT("violin"))
	{
		Base.Kind = EKind::Bowed; Base.Gain = 0.24f; Base.Send = 0.30f; Base.ReleaseTau = 0.18f; Base.bGlide = true;
	}
	else if (Id == TEXT("shaker"))   { Base.Kind = EKind::Shaker;   Base.Gain = 0.35f; Base.MaxT = 0.25f + 0.14f * FMath::Clamp(Lane, 0, 2); Base.Send = 0.12f; }
	else                             { Base.Kind = EKind::Pluck;    Base.Gain = 0.5f;  Base.MaxT = FMath::Max(MaxSeconds, 1.5f); Base.Send = 0.2f; MaxNotes = 4; }

	Base.Gain *= 0.35f + 0.65f * Base.Bright;

	// The notes to sound: the main one first, then the rest of the chord (no repeats).
	TArray<int32, TInlineAllocator<8>> Pitches;
	for (int32 M : Midi)
	{
		if (M < 0) continue;
		int32 P = FMath::Clamp(M, 20, 108);
		if (bFoldHigh) { while (P > 96) P -= 12; while (P < 72) P += 12; }
		Pitches.AddUnique(P);
		if (Pitches.Num() >= MaxNotes) break;
	}
	if (Pitches.Num() == 0) Pitches.Add(60);

	TArray<FNote> Out;
	const float ChordGain = 1.f / FMath::Sqrt((float)Pitches.Num());
	for (int32 P : Pitches)
	{
		FNote N = Base;
		N.Freq = MidiToHz((float)P);
		N.Gain = Base.Gain * ChordGain;
		Out.Add(N);
	}
	return Out;
}

void UMusicMachineSynth::NoteOn(int32 Column, FName Instrument, int32 Lane, TArrayView<const int32> Midi, float Velocity, float MaxSeconds)
{
	TArray<FNote> NewNotes = BuildNotes(Column, Instrument, Lane, Midi, Velocity, MaxSeconds);
	SynthCommand([this, NewNotes = MoveTemp(NewNotes)]()
	{
		for (const FNote& N : NewNotes) StartVoice(N);
	});
}

void UMusicMachineSynth::StartVoice(const FNote& N)
{
	if (Voices.Num() == 0) return;

	// Theremin and strings slide a note that's still sounding to the new pitch (legato) instead of restarting.
	if (N.bGlide)
	{
		for (FVoice& V : Voices)
		{
			if (V.bActive && V.ReleaseT < 0.f && V.N.Column == N.Column && V.N.Kind == N.Kind
				&& (N.Kind == EKind::Theremin || V.N.Lane == N.Lane))
			{
				V.N.Freq = N.Freq;
				V.N.Gain = N.Gain;
				V.MaxT = (float)V.T + N.MaxT;
				return;
			}
		}
	}

	FVoice& V = Allocate();
	V.bActive = true;
	V.N = N;
	V.Freq = N.Freq;
	V.T = 0.0;
	V.MaxT = N.MaxT;
	V.ReleaseT = -1.f;
	V.Lp = V.Lp2 = V.HpIn = V.HpOut = 0.f;
	V.GlideCoef = 1.f - FMath::Exp(-1.f / (Rate * 0.035f));
	FMemory::Memzero(V.Phase, sizeof(V.Phase));
	const float Angle = (FMath::Clamp(N.Pan, -1.f, 1.f) + 1.f) * PI * 0.25f;  // equal-power pan
	V.PanL = FMath::Cos(Angle);
	V.PanR = FMath::Sin(Angle);
	const float TwoPi = 2.f * PI;
	const float Nyquist = Rate * 0.45f;

	switch (N.Kind)
	{
	case EKind::Pluck:
	case EKind::Bass:
	{
		// Karplus-Strong: a burst of soft noise in a delay line one period long.
		const bool bBass = N.Kind == EKind::Bass;
		V.DelayLen = FMath::Clamp(FMath::RoundToInt(Rate / N.Freq), 2, MaxDelay);
		V.DelayPos = 0;
		float Smooth = 0.f;
		const float Soft = bBass ? 0.25f + 0.15f * N.Bright : 0.45f + 0.3f * N.Bright;
		for (int32 i = 0; i < V.DelayLen; ++i)
		{
			Smooth += Soft * (Rng.FRandRange(-1.f, 1.f) - Smooth);
			V.Delay[i] = Smooth;
		}
		V.Damping = bBass ? 0.9975f : 0.996f;
		V.LpCoef = 1.f - FMath::Exp(-TwoPi * (bBass ? 1500.f : 4500.f) / Rate);
		break;
	}
	case EKind::Piano:
	{
		// Slightly stretched partials (like real strings), upper ones fading faster; louder = brighter.
		const float Low = FMath::Sqrt(FMath::Max(N.Freq, 30.f) / 262.f);
		for (int32 k = 0; k < Partials; ++k)
		{
			const float H = (float)(k + 1);
			const float Fk = N.Freq * H * FMath::Sqrt(1.f + 0.0004f * H * H);
			V.PartInc[k] = TwoPi * Fk / Rate;
			V.PartAmp[k] = Fk < Nyquist ? FMath::Pow(H, -(1.7f - 0.6f * N.Bright)) : 0.f;
			V.PartDecay[k] = (0.45f + 0.55f * H) * Low;
		}
		break;
	}
	case EKind::Bell:
	{
		// Glockenspiel bar: inharmonic partials, the upper ones short.
		static const float Ratio[3] = { 1.f, 2.756f, 5.404f };
		static const float Amp[3] = { 1.f, 0.30f, 0.10f };
		static const float Decay[3] = { 1.4f, 4.f, 10.f };
		for (int32 k = 0; k < Partials; ++k)
		{
			const bool bUsed = k < 3 && N.Freq * Ratio[k] < Nyquist;
			V.PartInc[k] = bUsed ? TwoPi * N.Freq * Ratio[k] / Rate : 0.f;
			V.PartAmp[k] = bUsed ? Amp[k] : 0.f;
			V.PartDecay[k] = bUsed ? Decay[k] : 0.f;
		}
		break;
	}
	case EKind::Bowed:
		V.LpCoef = 1.f - FMath::Exp(-TwoPi * FMath::Min(N.Freq * 5.f + 500.f, 6000.f) / Rate);
		break;
	case EKind::Shaker:
		V.Bursts = FMath::Clamp(N.Lane + 1, 1, 3);
		break;
	case EKind::Sample:
		V.SamplePos = 0.0;
		V.SampleStep = SampleRates.IsValidIndex(N.Sample) ? SampleRates[N.Sample] / Rate : 1.0;
		break;
	default:
		break;
	}
}

void UMusicMachineSynth::ReleaseVoices(int32 Column, int32 Lane)
{
	for (FVoice& V : Voices)
	{
		if (V.bActive && V.ReleaseT < 0.f && V.N.Column == Column && (Lane < 0 || V.N.Lane == Lane)
			&& V.N.Kind != EKind::Sample && V.N.Kind != EKind::Shaker)
		{
			V.ReleaseT = (float)V.T;
		}
	}
}

void UMusicMachineSynth::NoteOff(int32 Column, int32 Lane)
{
	SynthCommand([this, Column, Lane]() { ReleaseVoices(Column, Lane); });
}

float UMusicMachineSynth::Render(FVoice& V, float Dt)
{
	const float T = (float)V.T;
	if (V.ReleaseT < 0.f && T >= V.MaxT)
	{
		V.ReleaseT = T;
	}
	float Rel = 1.f;
	if (V.ReleaseT >= 0.f)
	{
		Rel = FMath::Exp(-(T - V.ReleaseT) / V.N.ReleaseTau);
		if (Rel < 0.001f)
		{
			V.bActive = false;
			return 0.f;
		}
	}
	if (V.N.bGlide)
	{
		V.Freq += (V.N.Freq - V.Freq) * V.GlideCoef;
	}

	float Out = 0.f;
	const float TwoPi = 2.f * PI;
	auto Wrap = [TwoPi](float& P) { if (P >= TwoPi) P -= TwoPi; };
	switch (V.N.Kind)
	{
	case EKind::Pluck:
	case EKind::Bass:
	{
		const int32 Next = (V.DelayPos + 1) % V.DelayLen;
		float X = V.Delay[V.DelayPos];
		V.Delay[V.DelayPos] = V.Damping * 0.5f * (V.Delay[V.DelayPos] + V.Delay[Next]);
		V.DelayPos = Next;
		if (V.N.Kind == EKind::Bass)
		{
			// A round sine underneath for body
			X = 0.8f * X + 0.45f * FMath::Sin(V.Phase[0]) * FMath::Exp(-T * 1.1f);
			V.Phase[0] += TwoPi * V.Freq * Dt;
			Wrap(V.Phase[0]);
		}
		V.Lp += V.LpCoef * (X - V.Lp);
		Out = V.Lp * FMath::Min(1.f, T * 400.f);
		break;
	}
	case EKind::Piano:
	{
		float Sum = 0.f;
		for (int32 k = 0; k < Partials; ++k)
		{
			if (V.PartAmp[k] <= 0.f) continue;
			const float A = V.PartAmp[k] * FMath::Exp(-T * V.PartDecay[k]);
			// Two strings per note, a hair apart: the gentle beating makes it sound like a piano, not an organ.
			Sum += A * (FMath::Sin(V.Phase[k]) + FMath::Sin(V.Phase[k + Partials]));
			V.Phase[k] += V.PartInc[k];
			V.Phase[k + Partials] += V.PartInc[k] * 1.0011f;
			Wrap(V.Phase[k]);
			Wrap(V.Phase[k + Partials]);
		}
		// Felt hammer thump
		const float Hammer = Rng.FRandRange(-1.f, 1.f) * FMath::Exp(-T * 220.f) * 0.3f * V.N.Bright;
		V.Lp += 0.25f * (Hammer - V.Lp);
		Out = (0.5f * Sum + V.Lp) * FMath::Min(1.f, T * 700.f);
		break;
	}
	case EKind::Bell:
	{
		for (int32 k = 0; k < 3; ++k)
		{
			if (V.PartAmp[k] <= 0.f) continue;
			Out += V.PartAmp[k] * FMath::Sin(V.Phase[k]) * FMath::Exp(-T * V.PartDecay[k]);
			V.Phase[k] += V.PartInc[k];
			Wrap(V.Phase[k]);
		}
		Out *= FMath::Min(1.f, T * 900.f);
		break;
	}
	case EKind::Bowed:
	{
		// Two slightly detuned saws (an ensemble), warm low-pass, vibrato that fades in.
		const float VibAmt = FMath::Clamp((T - 0.25f) * 3.f, 0.f, 1.f);
		const float Vib = 1.f + 0.0045f * VibAmt * FMath::Sin(TwoPi * 5.6f * T);
		float X = 0.f;
		for (int32 k = 0; k < 2; ++k)
		{
			const float Inc = V.Freq * Vib * Dt * (k == 0 ? 1.003f : 0.997f);
			X += 2.f * V.Phase[k] - 1.f - PolyBlep(V.Phase[k], Inc);
			V.Phase[k] += Inc;
			if (V.Phase[k] >= 1.f) V.Phase[k] -= 1.f;
		}
		X = 0.5f * X + 0.03f * Rng.FRandRange(-1.f, 1.f);  // a little bow noise
		V.Lp += V.LpCoef * (X - V.Lp);
		V.Lp2 += V.LpCoef * (V.Lp - V.Lp2);
		Out = 1.5f * V.Lp2 * (1.f - FMath::Exp(-T / 0.09f));
		break;
	}
	case EKind::Theremin:
	{
		const float VibAmt = FMath::Clamp((T - 0.12f) * 4.f, 0.f, 1.f);
		const float Vib = 1.f + 0.007f * VibAmt * FMath::Sin(TwoPi * 5.5f * T);
		Out = FMath::Sin(V.Phase[0]) + 0.10f * FMath::Sin(2.f * V.Phase[0]) + 0.04f * FMath::Sin(3.f * V.Phase[0]);
		V.Phase[0] += TwoPi * V.Freq * Vib * Dt;
		Wrap(V.Phase[0]);
		Out *= 1.f - FMath::Exp(-T / 0.05f);
		break;
	}
	case EKind::Shaker:
	{
		float Env = 0.f;
		for (int32 b = 0; b < V.Bursts; ++b)
		{
			const float Tb = T - 0.14f * b;
			if (Tb >= 0.f) Env += FMath::Exp(-Tb * 35.f) * FMath::Min(1.f, Tb * 2000.f);
		}
		const float Noise = Rng.FRandRange(-1.f, 1.f) * Env;
		V.HpOut = 0.96f * (V.HpOut + Noise - V.HpIn);  // keep only the bright rattle
		V.HpIn = Noise;
		Out = V.HpOut;
		break;
	}
	case EKind::Sample:
	{
		if (!Samples.IsValidIndex(V.N.Sample))
		{
			V.bActive = false;
			return 0.f;
		}
		const TArray<float>& S = Samples[V.N.Sample];
		const int32 I = (int32)V.SamplePos;
		if (I + 1 >= S.Num())
		{
			V.bActive = false;
			return 0.f;
		}
		const float F = (float)(V.SamplePos - I);
		Out = S[I] + (S[I + 1] - S[I]) * F;
		V.SamplePos += V.SampleStep;
		break;
	}
	}
	return Out * V.N.Gain * Rel;
}

void UMusicMachineSynth::Generate(float* Out, int32 Frames)
{
	const float Dt = 1.f / Rate;
	FMemory::Memzero(Out, Frames * 2 * sizeof(float));
	if (Send.Num() < Frames) Send.SetNumUninitialized(Frames);
	FMemory::Memzero(Send.GetData(), Frames * sizeof(float));

	for (FVoice& V : Voices)
	{
		if (!V.bActive) continue;
		for (int32 i = 0; i < Frames && V.bActive; ++i)
		{
			const float S = Render(V, Dt);
			Out[2 * i] += S * V.PanL;
			Out[2 * i + 1] += S * V.PanR;
			Send[i] += S * V.N.Send;
			V.T += Dt;
		}
	}

	// Room reverb
	const float Feedback = 0.80f, Damp = 0.35f, InGain = 0.06f, Wet = 1.f;
	for (int32 i = 0; i < Frames; ++i)
	{
		const float In = Send[i] * InGain;
		for (int32 Ch = 0; Ch < 2; ++Ch)
		{
			float Acc = 0.f;
			for (FDelayLine& C : Combs[Ch])
			{
				const float Y = C.Buf[C.Pos];
				C.Store = Y * (1.f - Damp) + C.Store * Damp;
				C.Buf[C.Pos] = In + C.Store * Feedback;
				if (++C.Pos >= C.Buf.Num()) C.Pos = 0;
				Acc += Y;
			}
			for (FDelayLine& A : Allpasses[Ch])
			{
				const float B = A.Buf[A.Pos];
				A.Buf[A.Pos] = Acc + B * 0.5f;
				if (++A.Pos >= A.Buf.Num()) A.Pos = 0;
				Acc = B - Acc;
			}
			Out[2 * i + Ch] += Acc * Wet;
		}
	}

	// Master: volume, DC blocker, soft limit (never clips)
	for (int32 i = 0; i < Frames; ++i)
	{
		for (int32 Ch = 0; Ch < 2; ++Ch)
		{
			const float X = Out[2 * i + Ch] * Volume;
			DcOut[Ch] = X - DcIn[Ch] + 0.995f * DcOut[Ch];
			DcIn[Ch] = X;
			const float Y = DcOut[Ch];
			Out[2 * i + Ch] = Y / FMath::Sqrt(1.f + Y * Y);
		}
	}
}

int32 UMusicMachineSynth::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
	Generate(OutAudio, NumSamples / 2);
	return NumSamples;
}

void UMusicMachineSynth::RenderTestFile(const FString& Path)
{
	int32 TestRate = 48000;
	Init(TestRate);
	Volume = 0.9f;

	// Each instrument in turn, about the way it's played in the song.
	struct FTest { const TCHAR* Id; int32 Column; int32 Lane; TArray<int32> Midi; float Hold; };
	const TArray<FTest> Tests = {
		{ TEXT("drums"), 0, 0, { 49 }, 0.f }, { TEXT("drums"), 0, 1, { 46 }, 0.f }, { TEXT("drums"), 0, 2, { 50 }, 0.f }, { TEXT("drums"), 0, 3, { 45 }, 0.f },
		{ TEXT("bass"), 1, 0, { 28 }, 0.6f }, { TEXT("bass"), 1, 5, { 30 }, 0.6f }, { TEXT("bass"), 1, 2, { 33 }, 0.6f },
		{ TEXT("lights"), 2, 0, { 93 }, 1.0f }, { TEXT("lights"), 2, 1, { 105 }, 1.0f },
		{ TEXT("theremin"), 3, 0, { 74 }, 0.5f }, { TEXT("theremin"), 3, 0, { 77 }, 0.5f }, { TEXT("theremin"), 3, 0, { 81 }, 0.8f },
		{ TEXT("piano"), 4, 0, { 50, 62, 66, 69 }, 1.2f }, { TEXT("piano"), 4, 3, { 55, 67, 71, 74 }, 1.2f },
		{ TEXT("viola"), 5, 0, { 57 }, 0.5f }, { TEXT("viola"), 5, 0, { 60 }, 0.8f },
		{ TEXT("violin"), 6, 2, { 72 }, 0.5f }, { TEXT("violin"), 6, 2, { 74 }, 0.5f }, { TEXT("violin"), 6, 3, { 79 }, 0.9f },
		{ TEXT("shaker"), 7, 0, { 54 }, 0.f }, { TEXT("shaker"), 7, 1, { 82 }, 0.f },
		{ TEXT("player9"), 8, 0, { 52, 59, 64, 67 }, 1.f },
	};

	TArray<float> Audio;
	const int32 Block = 256;
	TArray<float> Buf;
	Buf.SetNumUninitialized(Block * 2);
	auto Run = [&](float Seconds)
	{
		for (int32 n = 0; n < FMath::RoundToInt(Seconds * TestRate / Block); ++n)
		{
			Generate(Buf.GetData(), Block);
			Audio.Append(Buf);
		}
	};
	for (int32 i = 0; i < Tests.Num(); ++i)
	{
		const FTest& T = Tests[i];
		for (const FNote& N : BuildNotes(T.Column, FName(T.Id), T.Lane, T.Midi, 0.9f, FMath::Max(T.Hold, 0.3f)))
		{
			StartVoice(N);
		}
		const bool bLegato = Tests.IsValidIndex(i + 1) && Tests[i + 1].Column == T.Column && (T.Column == 3 || T.Column == 5 || T.Column == 6);
		Run(T.Hold > 0.f ? T.Hold : 0.45f);
		if (!bLegato) ReleaseVoices(T.Column, -1);
		if (!Tests.IsValidIndex(i + 1) || Tests[i + 1].Column != T.Column) Run(0.6f);
	}
	Run(2.f);

	float Peak = 0.f;
	for (float S : Audio) Peak = FMath::Max(Peak, FMath::Abs(S));

	// 16-bit stereo WAV
	TArray<uint8> Wav;
	auto U32 = [&Wav](uint32 V) { for (int32 b = 0; b < 4; ++b) Wav.Add((V >> (8 * b)) & 0xFF); };
	auto U16 = [&Wav](uint16 V) { Wav.Add(V & 0xFF); Wav.Add(V >> 8); };
	auto Tag = [&Wav](const char* S) { for (int32 b = 0; b < 4; ++b) Wav.Add((uint8)S[b]); };
	Tag("RIFF"); U32(36 + Audio.Num() * 2); Tag("WAVE");
	Tag("fmt "); U32(16); U16(1); U16(2); U32(TestRate); U32(TestRate * 4); U16(4); U16(16);
	Tag("data"); U32(Audio.Num() * 2);
	for (float S : Audio) U16((uint16)(int16)FMath::Clamp(FMath::RoundToInt(S * 32767.f), -32768, 32767));
	FFileHelper::SaveArrayToFile(Wav, *Path);
	UE_LOG(LogTemp, Log, TEXT("Synth test: %s, %.1f s, peak %.2f"), *Path, Audio.Num() / 2.f / TestRate, Peak);
}
