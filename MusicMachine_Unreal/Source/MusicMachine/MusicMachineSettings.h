#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "MusicMachineTypes.h"
#include "MusicMachineSettings.generated.h"

/** Project Settings > Game > Music Machine. Saved in Config/DefaultGame.ini. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Music Machine"))
class MUSICMACHINE_API UMusicMachineSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UMusicMachineSettings();

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	static const UMusicMachineSettings* Get() { return GetDefault<UMusicMachineSettings>(); }

	/** UDP port the students' MusicMachineOSC tab sends to (MM_PORT). */
	UPROPERTY(Config, EditAnywhere, Category = "Network")
	int32 OscPort = 8000;

	/** The Wi-Fi the boards join (baked into their firmware). Shown on screen so people know what to connect to. */
	UPROPERTY(Config, EditAnywhere, Category = "Network")
	FString WifiName = TEXT("MusicMachine");

	UPROPERTY(Config, EditAnywhere, Category = "Network")
	FString WifiPassword = TEXT("rainbowroad");

	/** The song, relative to the Content folder. If it's missing, a demo chart is used. */
	UPROPERTY(Config, EditAnywhere, Category = "Song")
	FString SongFile = TEXT("MusicFiles/song.mid");

	/** Shown on screen. */
	UPROPERTY(Config, EditAnywhere, Category = "Song")
	FString SongTitle = TEXT("Rainbow Road");

	UPROPERTY(Config, EditAnywhere, Category = "Song")
	FString SongArtist = TEXT("Mario Kart World");

	/** Play the MIDI file through the computer's speakers (Windows' built-in MIDI synth). M toggles it in game. */
	UPROPERTY(Config, EditAnywhere, Category = "Song")
	bool bPlayMusic = true;

	/** Shift the music against the notes. Positive = music starts later. */
	UPROPERTY(Config, EditAnywhere, Category = "Song")
	float MusicOffsetMs = 0.f;

	/** Tempo of the demo chart (only used when there's no MIDI file). */
	UPROPERTY(Config, EditAnywhere, Category = "Song")
	float DemoBpm = 158.f;

	/** Countdown before the first note. */
	UPROPERTY(Config, EditAnywhere, Category = "Song", meta = (ClampMin = "0"))
	float LeadInSeconds = 3.f;

	/** Start the song this many seconds in (to skip an intro or rehearse a section). */
	UPROPERTY(Config, EditAnywhere, Category = "Song", meta = (ClampMin = "0"))
	float StartAtSeconds = 0.f;

	/** A hit this close to the note (either side) is Perfect. */
	UPROPERTY(Config, EditAnywhere, Category = "Judging", meta = (ClampMin = "0"))
	float PerfectWindowMs = 115.f;

	/** A hit this close is Good. Further away doesn't count for that note. */
	UPROPERTY(Config, EditAnywhere, Category = "Judging", meta = (ClampMin = "0"))
	float GoodWindowMs = 260.f;

	/**
	 * Off: a hit on the wrong lane of the right instrument still counts (as Good) when no note is due on
	 * the lane it was played on. On: only the right lane counts.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Judging")
	bool bStrictLanes = false;

	/**
	 * Instruments whose board ends a note by itself, so nobody can hold it longer: a plucked bass note dies
	 * away after 1.6 seconds. Holding it this many seconds counts as the whole note.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Judging")
	TMap<FName, float> HoldLimitSeconds = { { TEXT("bass"), 1.5f } };

	/** Subtracted from every hit's time, to make up for Wi-Fi and USB delay. Raise it if everyone hits late. */
	UPROPERTY(Config, EditAnywhere, Category = "Judging")
	float LatencyOffsetMs = 0.f;

	/**
	 * Play a sound for hits from boards that send over Wi-Fi with no laptop sketch running (and for the
	 * 1-9 test keys). When a student's Processing sketch is running, the sketch makes the sound instead.
	 * Off: the song plays every part, so the hits would double it. Turn on together with bMuteConnectedParts.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Sound")
	bool bPlayHitSounds = false;

	UPROPERTY(Config, EditAnywhere, Category = "Sound", meta = (ClampMin = "0", ClampMax = "2"))
	float HitSoundVolume = 0.9f;

	/**
	 * Like Guitar Hero: when a song starts, the parts of players who are connected are left out of the
	 * music, so what they play IS the part (instead of doubling it). Drums only lose the pad sounds.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Sound")
	bool bMuteConnectedParts = false;

	/** Drum samples (WAV) for the 4 drum lanes, relative to the Content folder. */
	UPROPERTY(Config, EditAnywhere, Category = "Sound")
	TArray<FString> DrumSamples = { TEXT("MusicFiles/Samples/crash.wav"), TEXT("MusicFiles/Samples/openhat.wav"), TEXT("MusicFiles/Samples/tomhi.wav"), TEXT("MusicFiles/Samples/tomlo.wav") };

	/**
	 * How many seconds of upcoming notes are visible on screen. Bigger = notes scroll slower and you see
	 * them coming for longer. The - and = keys change it while playing.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Display", meta = (ClampMin = "0.5"))
	float LookaheadSeconds = 4.f;

	/** One column per instrument, left to right. Keys 1-9 fake a hit on columns 1-9 for testing. */
	UPROPERTY(Config, EditAnywhere, Category = "Instruments")
	TArray<FMMInstrumentConfig> Instruments;

	/**
	 * Instruments that play by themselves when there's nobody to play them: their ids, with commas between
	 * them, or "none". Somebody who plays one (board, sketch or keyboard) takes over from the first hit.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Instruments")
	FString AutoPlay = TEXT("theremin");
};
