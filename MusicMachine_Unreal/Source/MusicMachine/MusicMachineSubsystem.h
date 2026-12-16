#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MusicMachineTypes.h"
#include "MusicMachineMusicPlayer.h"
#include "MusicMachineSubsystem.generated.h"

class UOSCServer;
class UMusicMachineSynth;
class FSocket;
struct FOSCMessage;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FMMOnHit, FName, Instrument, int32, Lane, int32, Midi, float, Velocity);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMMOnJudged, FName, Instrument, EMMJudgement, Judgement);

/**
 * The Music Machine: listens for the students' OSC messages, runs the song clock,
 * and scores every hit against the chart loaded from the MIDI file.
 * Lives with the game world; the HUD (AMusicMachineHUD) draws it.
 */
UCLASS()
class MUSICMACHINE_API UMusicMachineSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// USubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	// FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Starts the song from the top (with the countdown). */
	UFUNCTION(BlueprintCallable, Category = "Music Machine")
	void StartSong();

	UFUNCTION(BlueprintCallable, Category = "Music Machine")
	void StopSong();

	UFUNCTION(BlueprintCallable, Category = "Music Machine")
	void ToggleSong();

	/** Reloads the MIDI file (after changing it or the track settings). */
	UFUNCTION(BlueprintCallable, Category = "Music Machine")
	void ReloadSong();

	/** Same as a hit arriving over OSC. Used by the 1-9 test keys. */
	UFUNCTION(BlueprintCallable, Category = "Music Machine")
	void RegisterHit(FName Instrument, int32 Lane, int32 Midi, float Velocity, const FString& From);

	UFUNCTION(BlueprintCallable, Category = "Music Machine")
	void RegisterRelease(FName Instrument, int32 Lane);

	/** Seconds into the song. Negative during the countdown. */
	UFUNCTION(BlueprintPure, Category = "Music Machine")
	double GetSongTime() const;

	UFUNCTION(BlueprintPure, Category = "Music Machine")
	bool IsPlaying() const { return bPlaying; }

	UFUNCTION(BlueprintPure, Category = "Music Machine")
	float GetSongLength() const { return SongLength; }

	UFUNCTION(BlueprintPure, Category = "Music Machine")
	int32 FindColumn(FName Instrument) const;

	/**
	 * Keyboard practice: play one instrument on the computer keyboard, no board needed. On Windows the
	 * start menu does this, so there it's only on with -mmpractice; everywhere else the game does it.
	 */
	static bool HasPractice();
	/** The column the keyboard plays, or INDEX_NONE. */
	int32 GetPracticeColumn() const { return PracticeColumn; }
	void SetPracticeColumn(int32 Column);

	/** This instrument is being played right now: by its board, its laptop sketch, the keyboard, or by itself (AutoPlay). */
	bool IsOnline(int32 Column) const { return HasPerson(Column) || IsAuto(Column); }
	/** Somebody is on this instrument. */
	bool HasPerson(int32 Column) const { return States.IsValidIndex(Column) && FPlatformTime::Seconds() - States[Column].LastSeen < 3.0; }
	/** This instrument plays by itself right now. */
	bool IsAuto(int32 Column) const;

	/** Music on/off (M key). */
	UFUNCTION(BlueprintCallable, Category = "Music Machine")
	void ToggleMusic();

	UFUNCTION(BlueprintPure, Category = "Music Machine")
	bool IsMusicOn() const { return bMusicEnabled && Music.IsValid() && (Music->IsReady() || Music->IsLoading()); }
	/** What the M key is set to, even while the music is still opening. */
	bool IsMusicEnabled() const { return bMusicEnabled; }
	/** The music file is still opening (it takes a few seconds). */
	bool IsMusicLoading() const { return Music.IsValid() && Music->IsLoading(); }

	/** Seconds of upcoming notes on screen (bigger = slower notes). - and = keys. */
	float GetLookahead() const { return Lookahead; }
	void AdjustLookahead(float Factor);

	/** Song times (seconds) of every beat; every 4th is a bar line. */
	const TArray<float>& GetBeatTimes() const { return BeatTimes; }

	const TArray<FMMChartNote>& GetNotes() const { return Notes; }
	const TArray<FMMInstrumentState>& GetStates() const { return States; }
	const TArray<FMMTrackInfo>& GetTracks() const { return Tracks; }
	const FString& GetSongStatus() const { return SongStatus; }
	const FString& GetNetworkStatus() const { return NetworkStatus; }
	/** True when this instrument's part is left out of the music because its player is connected. */
	bool IsPartMuted(int32 Column) const { return PartMuted.IsValidIndex(Column) && PartMuted[Column]; }
	const TMap<FString, double>& GetUnknownInstruments() const { return UnknownInstruments; }
	bool IsFinished() const { return bFinished; }

	UPROPERTY(BlueprintAssignable, Category = "Music Machine")
	FMMOnHit OnHit;

	UPROPERTY(BlueprintAssignable, Category = "Music Machine")
	FMMOnJudged OnJudged;

private:
	enum class EHitSource : uint8 { Keyboard, Board, Sketch, Auto };

	UFUNCTION()
	void HandleOscMessage(const FOSCMessage& Message, const FString& IPAddress, int32 Port);

	void Hit(int32 Column, int32 Lane, int32 Midi, float Velocity, const FString& From, EHitSource Source);
	void Release(int32 Column, int32 Lane, EHitSource Source);
	/** The pitch to sound for a hit: the matched chart note, else the sent note, else the nearest chart note. */
	int32 PitchForHit(int32 Column, int32 MatchedNote, int32 SentMidi) const;
	/** Answers a hello so the sketch / board knows it's connected (and where to send from now on). */
	void SendReply(const FString& IPAddress, int32 Port, const FString& Address, const TArray<FString>& Strings);

	void StartOsc();
	void LoadSong();
	bool LoadMidiChart(const FString& Path);
	void BuildDemoChart();
	void ResetScores();
	/** Returns the index of the note it scored, or INDEX_NONE. */
	int32 Judge(int32 Column, int32 Lane, double HitTime);
	/** The song's own note, with its whole chord. */
	void PlayChartNote(int32 Column, int32 Lane, const FMMChartNote& Note, float Velocity);

	// ---- held notes

	/** Whether an instrument's sender tells us when a note ends (some older boards never do). */
	enum class EReleases : uint8 { Unknown, Sends, Never };

	/** One lane (the number the board sends) as its player holds it. */
	struct FLaneHold
	{
		bool bDown = false;
		double UpAt = -1e9;        // song time it was let go
		int32 Note = INDEX_NONE;   // the note it is holding
		bool bStarting = false;    // held into Note, which isn't scored yet: pressing it again can still be Perfect
		bool bSound = false;       // its hits make a sound here
		int32 SoundLane = 0;
	};

	// ---- instruments that play by themselves (AutoPlay in the settings)

	struct FAutoPlayer
	{
		bool bOn = false;          // it's in the AutoPlay list
		bool bPerson = false;      // somebody is playing it instead
		int32 Missed = 0;          // notes in a row they let go by
		int32 Next = 0;            // its next note (index into NotesByColumn)
		double PressAt = -1.0;     // when it plays that note; below 0 = not decided yet
		int32 Lane = INDEX_NONE;   // the lane it is holding
		double ReleaseAt = 0.0;
	};
	/** Plays the notes that are due, through Hit and Release like a player. */
	void TickAuto(int32 Column, double T);
	void LetGoAuto(int32 Column);

	/** Song time for judging: hits arrive a little late over Wi-Fi. */
	double JudgeTime() const;
	/** Works out how long each note is held and which notes follow on from each other (after loading). */
	void LinkNotes();
	/** Brings every hold of a column up to this song time: notes held into, let go, or held to the end. */
	void UpdateHolds(int32 Column, double T);
	/** The note was held until this time: counts what letting go early costs. */
	void EndHold(int32 Index, double At);
	/** Now we know if this sender sends releases. */
	void SetReleases(int32 Column, EReleases Known);
	/** The notes held into while we didn't know that: they count after all, or they were misses. */
	void SettleUnsure(int32 Column, bool bCount);
	/** Lets go of everything on a column without scoring it. */
	void ClearHolds(int32 Column);
	void SetJudgement(FMMChartNote& Note, EMMJudgement J);
	/** Display lanes (bits) that a hit on this lane lights up. */
	static uint32 DisplayMask(const FMMInstrumentConfig& Cfg, int32 Lane);

	/** Which columns have their part covered by a connected player (e.g. "0,4,"); fills OutMuted. */
	FString CoveredParts(double Now, TArray<bool>* OutMuted) const;
	/** Leaves the parts of connected players out of the music (in a copy of the MIDI), so their hits play the part. */
	void UpdateBackingTrack();
	void MusicStop();

	UPROPERTY()
	TObjectPtr<UOSCServer> OscServer;

	UPROPERTY()
	TObjectPtr<UMusicMachineSynth> Synth;

	FSocket* ReplySocket = nullptr;

	FString MusicPath;
	FString BackingPath;           // the MIDI the music plays: MusicPath, or a copy with parts muted
	FString BackingKey;            // which columns are muted in BackingPath
	TArray<int32> ColumnTrack;     // MIDI track of each column, or INDEX_NONE
	TArray<bool> PartMuted;        // per column: muted in the music right now
	TUniquePtr<FMMMusicPlayer> Music;  // opens and plays the MIDI on its own thread
	int32 BackingCount = 0;            // numbers the backing copies (the one playing stays locked)
	FString PendingKey;                // CoveredParts() seen lately, before the song starts
	double PendingSince = 0.0;
	double NextBackingCheck = 0.0;
	bool bMusicOpenPending = false;    // LoadSong ran; open the music on the next Tick
	bool bMusicEnabled = true;     // M key
	bool bMusicPlaying = false;
	int32 PracticeColumn = INDEX_NONE;

	TArray<float> BeatTimes;
	float Lookahead = 4.f;

	TArray<FMMChartNote> Notes;          // sorted by time
	TArray<TArray<int32>> NotesByColumn; // indices into Notes, per column
	TArray<int32> NextMissCheck;         // per column: first note that might still be missed
	TArray<FMMInstrumentState> States;   // per column
	TArray<TArray<FLaneHold>> Holds;     // per column, per lane
	TArray<EReleases> Releases;          // per column, since it connected
	TArray<bool> WasOnline;              // per column, to notice when a player drops out
	TArray<FAutoPlayer> Auto;            // per column
	TArray<FMMTrackInfo> Tracks;
	TMap<FString, double> UnknownInstruments; // "id from ip" -> last seen

	FString SongStatus;
	FString NetworkStatus;
	float SongLength = 0.f;
	bool bPlaying = false;
	bool bFinished = false;
	double SongStartClock = 0.0;  // FPlatformTime::Seconds() when song time was 0
	double StoppedSongTime = 0.0;
};
