#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "MusicMachineSynth.generated.h"

/**
 * A small built-in synth that plays the band's hits when a board sends straight over Wi-Fi
 * (no laptop running the student's Processing sketch to make the sound).
 * Each instrument gets its own voice: drum samples, plucked bass, glockenspiel, piano (full chords),
 * bowed strings and theremin (with glide), shaker. Stereo: each instrument has its own place
 * left to right, and everything goes through a small room reverb. Generated on the audio thread.
 */
UCLASS()
class MUSICMACHINE_API UMusicMachineSynth : public USynthComponent
{
	GENERATED_BODY()

public:
	UMusicMachineSynth(const FObjectInitializer& ObjectInitializer);

	/** Loads the drum samples (call before Start). Paths are relative to the Content folder. */
	void LoadSamples(const TArray<FString>& ContentPaths);

	/**
	 * Starts a note. Instrument picks the sound (drums, bass, lights, ...). Midi[0] is the main note;
	 * piano and guitar also play the rest (the chord). MaxSeconds caps held notes.
	 */
	void NoteOn(int32 Column, FName Instrument, int32 Lane, TArrayView<const int32> Midi, float Velocity, float MaxSeconds);

	/** Releases held notes (strings, theremin, lights) on that column and lane. Lane -1 = all lanes. */
	void NoteOff(int32 Column, int32 Lane);

	void SetVolume(float InVolume);

	/** Renders one note of every instrument to a WAV file (no audio device needed), to check the sounds. */
	void RenderTestFile(const FString& Path);

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;

private:
	enum class EKind : uint8 { Pluck, Bass, Bell, Piano, Bowed, Theremin, Shaker, Sample };

	static constexpr int32 MaxVoices = 40;
	static constexpr int32 MaxDelay = 2400;  // pluck delay line: enough for ~20 Hz at 48 kHz
	static constexpr int32 Partials = 6;

	struct FNote
	{
		EKind Kind = EKind::Pluck;
		int32 Column = 0;
		int32 Lane = 0;
		float Freq = 440.f;
		float Gain = 0.5f;
		float MaxT = 2.f;
		float ReleaseTau = 0.1f;
		float Pan = 0.f;      // -1 left, 1 right
		float Send = 0.2f;    // reverb
		float Bright = 1.f;   // 0..1, from velocity
		int32 Sample = -1;
		bool bGlide = false;  // theremin / strings: slide an already sounding note to the new pitch
	};

	struct FVoice
	{
		bool bActive = false;
		FNote N;
		float Freq = 440.f;
		float GlideCoef = 1.f;
		double T = 0.0;            // seconds since note on
		float MaxT = 2.f;
		float ReleaseT = -1.f;     // when it was released, or -1
		float PanL = 0.7f, PanR = 0.7f;
		float Phase[Partials * 2] = {};
		float PartAmp[Partials] = {};
		float PartDecay[Partials] = {};
		float PartInc[Partials] = {};
		float Lp = 0.f, Lp2 = 0.f, HpIn = 0.f, HpOut = 0.f, LpCoef = 0.2f;
		int32 Bursts = 1;
		// pluck
		float Delay[MaxDelay];
		int32 DelayLen = 100;
		int32 DelayPos = 0;
		float Damping = 0.996f;
		// sample
		double SamplePos = 0.0;
		double SampleStep = 1.0;
	};

	struct FDelayLine
	{
		TArray<float> Buf;
		int32 Pos = 0;
		float Store = 0.f;
	};

	TArray<FNote> BuildNotes(int32 Column, FName Instrument, int32 Lane, TArrayView<const int32> Midi, float Velocity, float MaxSeconds) const;
	void StartVoice(const FNote& Note);
	void ReleaseVoices(int32 Column, int32 Lane);
	float Render(FVoice& V, float Dt);
	FVoice& Allocate();
	void Generate(float* OutStereo, int32 Frames);
	void SetupReverb();

	// Audio thread only.
	TArray<FVoice> Voices;
	FRandomStream Rng;
	float Rate = 48000.f;
	float Volume = 0.9f;
	TArray<float> Send;
	FDelayLine Combs[2][4];
	FDelayLine Allpasses[2][2];
	float DcIn[2] = {}, DcOut[2] = {};

	// Loaded on the game thread before Start, read-only afterwards.
	TArray<TArray<float>> Samples;
	TArray<float> SampleRates;
};
