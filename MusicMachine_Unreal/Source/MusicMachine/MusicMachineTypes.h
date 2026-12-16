#pragma once

#include "CoreMinimal.h"
#include "MusicMachineTypes.generated.h"

/** How well a note was played. */
UENUM(BlueprintType)
enum class EMMJudgement : uint8
{
	None,
	Perfect,
	Good,
	Miss
};

/** How a MIDI note picks its lane inside an instrument's column. */
UENUM(BlueprintType)
enum class EMMLaneMatch : uint8
{
	/** The note must be listed in a lane's Notes (other notes are left out). For drum pads. */
	Exact,
	/** Lane i takes notes from its first Note up to the next lane's first Note. For strings, light sensors. */
	Range,
	/** The lane whose Notes are nearest in note name, ignoring the octave. For chord buttons. */
	NearestNoteName
};

/** One input on a student's instrument (a pad, a button, a string, a sensor). */
USTRUCT(BlueprintType)
struct FMMLane
{
	GENERATED_BODY()

	/** Shown under the striker. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine")
	FString Name;

	/** MIDI notes for this lane (see Lane Match). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine")
	TArray<int32> Notes;
};

/** One instrument in the band, as set up in Project Settings > Game > Music Machine. */
USTRUCT(BlueprintType)
struct FMMInstrumentConfig
{
	GENERATED_BODY()

	/** Must match MM_INSTRUMENT in that student's Processing sketch (e.g. "drums"). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine")
	FName Id;

	/** Shown at the top of the column. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine")
	FString Label;

	/** The player's name, for when no board or sketch has sent one. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine")
	FString Player;

	/**
	 * Which MIDI track this instrument plays: a track number (0, 1, 2 ...) or part of the track's name
	 * (e.g. "Bass"). Leave empty on every instrument to hand out the MIDI's tracks in order.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine")
	FString MidiTrack;

	/** Only chart these MIDI note numbers from the track (e.g. 49, 46, 50, 45 for the drum pads). Empty = all notes. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine")
	TArray<int32> OnlyNotes;

	/** Notes closer together than this are dropped (fast runs get thinned). Raise it for an easier part. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine", meta = (ClampMin = "0"))
	float MinGapMs = 300.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine")
	FLinearColor Color = FLinearColor::White;

	/**
	 * The instrument's inputs, left to right, in the order of the lane number its board sends
	 * (mmHit(lane, ...)). Empty = one lane.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine")
	TArray<FMMLane> Lanes;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine")
	EMMLaneMatch LaneMatch = EMMLaneMatch::Range;

	/**
	 * Notes that start together become separate gems in their own lanes (drums: crash + hat together).
	 * Off = a chord becomes one note (the lowest, or the highest with Chord Top Note).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine")
	bool bAllowTogether = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine")
	bool bChordTopNote = false;

	/**
	 * When above 0, the lane number the board sends is a set of held buttons (bit 0 = button 1 ...),
	 * like the bass's 3 chord buttons. The column then shows this many button lanes, and lane 0
	 * (nothing held) is drawn as a bar across all of them.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine", meta = (ClampMin = "0", ClampMax = "8"))
	int32 ButtonBits = 0;

	/** Only the right lane (or button combination) counts on this instrument, even when Strict Lanes is off. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Machine")
	bool bRightLaneOnly = false;

	/** Lanes drawn on the highway. */
	int32 NumDisplayLanes() const { return ButtonBits > 0 ? ButtonBits : FMath::Max(1, Lanes.Num()); }

	/** Pads that can be hit together (drums) are only hit; every other instrument can hold its notes. */
	bool HasHolds() const { return !bAllowTogether; }

	/** Lanes a note can be in (the lane numbers the board sends). */
	int32 NumLanes() const { return ButtonBits > 0 ? (1 << ButtonBits) : FMath::Max(1, Lanes.Num()); }
};

/** One note the band is asked to play. */
USTRUCT(BlueprintType)
struct FMMChartNote
{
	GENERATED_BODY()

	/** Seconds from the start of the song. */
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine")
	float Time = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Music Machine")
	float Duration = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Music Machine")
	int32 Midi = -1;

	/** Index into the instrument list. */
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine")
	int32 Column = 0;

	/** Which input of the instrument plays it (the lane number its board sends). */
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine")
	int32 Lane = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Music Machine")
	EMMJudgement Result = EMMJudgement::None;

	/** Every note of the chord this note stands for (the note itself first). Played by the built-in synth. */
	TArray<int32> Chord;

	// ---- holding it (all times are song times)

	/** Long enough to be drawn with a trail. */
	bool bTrail = false;
	/** Long enough that letting go early costs part of its credit. Shorter ones can be tapped. */
	bool bLong = false;
	/** How long it has to be held: to its end, or until the instrument's next note if that comes first. */
	float HoldEnd = 0.f;
	/** When the next note that uses the same lane starts (its trail stops just before that). */
	float NextInLane = 1e9f;
	/** The next note on its lane when it starts right as this one ends: holding on plays that one too. */
	int32 Joined = INDEX_NONE;

	/** The lane that played it (not always its own: see bStrictLanes), and since when. That lane holds it. */
	int32 PlayedLane = INDEX_NONE;
	float HeldFrom = 0.f;
	/** Its lane is being held right now: the trail glows. */
	bool bHolding = false;
	/** Let go too early: the rest of the trail is dark. */
	bool bLetGo = false;
	/** Its hold is over and counted. */
	bool bHoldDone = false;
	/** Scored by holding on from the note before, and not pressed again yet. */
	bool bHeldInto = false;
	/** Held into, but this sender hasn't shown yet that it sends releases. Its first release settles it. */
	bool bUnsure = false;
};

/** Live state of one instrument: connection and score. */
USTRUCT(BlueprintType)
struct FMMInstrumentState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") FString PlayerName;
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") FString FromAddress;
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") int32 Combo = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") int32 BestCombo = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") int32 Perfects = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") int32 Goods = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") int32 Misses = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") int32 ExtraHits = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") int32 TotalNotes = 0;
	/** Credit lost by letting go of long notes early, in notes (a whole note let go at once loses 0.5). */
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") float HoldLost = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") bool bHeld = false;
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") EMMJudgement LastJudgement = EMMJudgement::None;

	/** Real-time clock (FPlatformTime::Seconds) of the last message / hit / judgement. */
	double LastSeen = -1e9;
	double LastHit = -1e9;
	double LastJudgementTime = -1e9;

	/** Last hello from the ESP32 board itself over Wi-Fi (MusicMachineWiFi.h) / from a Processing sketch. */
	double LastBoardSeen = -1e9;
	double LastSketchSeen = -1e9;
	FString BoardAddress;
	/** When it last went from not connected to connected (for the "connected!" banner). */
	double ConnectedTime = -1e9;

	/** Per display lane: when it was last hit (strikers light up), and which lanes are held down. */
	TArray<double> LaneHitTime;
	uint32 HeldLanes = 0;
	/** Lane of the last judged note (where the hit flame shows); -1 = the whole column. */
	int32 LastJudgedLane = -1;

	bool IsBoardOnline(double Now) const { return Now - LastBoardSeen < 3.0; }
	bool IsSketchOnline(double Now) const { return Now - LastSketchSeen < 3.0; }
};

/** A track found in the loaded MIDI file (shown on screen to help set up MidiTrack). */
USTRUCT(BlueprintType)
struct FMMTrackInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") int32 Index = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") FString Name;
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") int32 NoteCount = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") int32 LowestNote = 127;
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") int32 HighestNote = 0;
	/** Column this track feeds, or -1. */
	UPROPERTY(BlueprintReadOnly, Category = "Music Machine") int32 Column = -1;
};
