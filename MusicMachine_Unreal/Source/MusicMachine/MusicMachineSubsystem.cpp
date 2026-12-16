#include "MusicMachineSubsystem.h"

#include "MusicMachineSettings.h"
#include "MusicMachineSynth.h"
#include "Sockets.h"
#include "SocketSubsystem.h"
#include "IPAddress.h"
#include "Engine/World.h"
#include "OSCManager.h"
#include "OSCServer.h"
#include "OSCMessage.h"
#include "OSCAddress.h"
#include "HarmonixMidi/MidiFile.h"
#include "HarmonixMidi/MidiTrack.h"
#include "HarmonixMidi/MidiEvent.h"
#include "HarmonixMidi/MidiMsg.h"
#include "HarmonixMidi/SongMaps.h"
#include "HarmonixMidi/MidiConstants.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/CommandLine.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"

DEFINE_LOG_CATEGORY_STATIC(LogMusicMachine, Log, All);

namespace
{
	/** Which of the instrument's lanes a MIDI note belongs to, or INDEX_NONE to leave it out. */
	int32 LaneForNote(const FMMInstrumentConfig& Cfg, int32 Note)
	{
		if (Cfg.Lanes.Num() == 0)
		{
			return 0;
		}
		switch (Cfg.LaneMatch)
		{
		case EMMLaneMatch::Exact:
			for (int32 i = 0; i < Cfg.Lanes.Num(); ++i)
			{
				if (Cfg.Lanes[i].Notes.Contains(Note)) return i;
			}
			return INDEX_NONE;

		case EMMLaneMatch::Range:
		{
			int32 Lane = 0;
			for (int32 i = 0; i < Cfg.Lanes.Num(); ++i)
			{
				if (Cfg.Lanes[i].Notes.Num() > 0 && Note >= Cfg.Lanes[i].Notes[0]) Lane = i;
			}
			return Lane;
		}

		case EMMLaneMatch::NearestNoteName:
		default:
		{
			int32 Best = 0, BestScore = MAX_int32;
			for (int32 i = 0; i < Cfg.Lanes.Num(); ++i)
			{
				for (int32 LaneNote : Cfg.Lanes[i].Notes)
				{
					const int32 Semis = FMath::Abs(Note - LaneNote) % 12;
					const int32 Score = FMath::Min(Semis, 12 - Semis) * 1000 + FMath::Abs(Note - LaneNote);
					if (Score < BestScore) { BestScore = Score; Best = i; }
				}
			}
			return Best;
		}
		}
	}

}

void UMusicMachineSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	bMusicEnabled = UMusicMachineSettings::Get()->bPlayMusic;
	Lookahead = UMusicMachineSettings::Get()->LookaheadSeconds;
	Music = MakeUnique<FMMMusicPlayer>();
	LoadSong();
	StartOsc();
}

void UMusicMachineSubsystem::Deinitialize()
{
	Music.Reset();  // closes the MIDI (waits if it is still opening)
	if (OscServer)
	{
		OscServer->Stop();
		OscServer = nullptr;
	}
	if (ReplySocket)
	{
		ReplySocket->Close();
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(ReplySocket);
		ReplySocket = nullptr;
	}
	Super::Deinitialize();
}

void UMusicMachineSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	// The built-in synth lives on a helper actor so it has a world to play in.
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	AActor* Host = InWorld.SpawnActor<AActor>(Params);
	if (!Host)
	{
		UE_LOG(LogMusicMachine, Warning, TEXT("Hit sounds: couldn't create the synth's actor"));
		return;
	}
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	if (FParse::Param(FCommandLine::Get(), TEXT("mmsynthtest")))
	{
		// -mmsynthtest: write every instrument's sound to Saved/MusicMachineSynthTest.wav
		UMusicMachineSynth* Test = NewObject<UMusicMachineSynth>(this);
		Test->LoadSamples(S->DrumSamples);
		Test->RenderTestFile(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("MusicMachineSynthTest.wav")));
	}
	Synth = NewObject<UMusicMachineSynth>(Host);
	Synth->LoadSamples(S->DrumSamples);
	Synth->RegisterComponent();
	Synth->Start();
	Synth->SetVolume(S->HitSoundVolume);
	UE_LOG(LogMusicMachine, Log, TEXT("Hit sounds: synth %s (audio device %s)"),
		Synth->IsPlaying() ? TEXT("playing") : TEXT("NOT playing"), InWorld.GetAudioDevice() ? TEXT("ok") : TEXT("missing"));
}

bool UMusicMachineSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UMusicMachineSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UMusicMachineSubsystem, STATGROUP_Tickables);
}

// ---------------------------------------------------------------- network

void UMusicMachineSubsystem::StartOsc()
{
	const int32 Port = UMusicMachineSettings::Get()->OscPort;
	OscServer = UOSCManager::CreateOSCServer(TEXT("0.0.0.0"), Port, false, false, TEXT("MusicMachine"), this);
	if (!OscServer)
	{
		NetworkStatus = FString::Printf(TEXT("Could not create the OSC server on port %d"), Port);
		return;
	}
	OscServer->OnOscMessageReceived.AddDynamic(this, &UMusicMachineSubsystem::HandleOscMessage);
	OscServer->Listen();
	NetworkStatus = OscServer->IsActive()
		? FString::Printf(TEXT("Listening on port %d"), Port)
		: FString::Printf(TEXT("Port %d is busy (close OSC_Monitor or anything else using it)"), Port);
	UE_LOG(LogMusicMachine, Log, TEXT("%s"), *NetworkStatus);

	ReplySocket = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->CreateSocket(NAME_DGram, TEXT("MusicMachineReply"), false);
}

void UMusicMachineSubsystem::SendReply(const FString& IPAddress, int32 Port, const FString& Address, const TArray<FString>& Strings)
{
	if (!ReplySocket || Port <= 0)
	{
		return;
	}
	// OSC: address, type tags, then the strings; each padded with zeros to a multiple of 4 bytes.
	TArray<uint8> Packet;
	auto Put = [&Packet](const FString& S)
	{
		const FTCHARToUTF8 Utf8(*S);
		Packet.Append((const uint8*)Utf8.Get(), Utf8.Length());
		const int32 Pad = 4 - (Utf8.Length() % 4);
		Packet.AddZeroed(Pad);
	};
	Put(Address);
	Put(TEXT(",") + FString::ChrN(Strings.Num(), TEXT('s')));
	for (const FString& S : Strings)
	{
		Put(S);
	}

	ISocketSubsystem* SS = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	TSharedRef<FInternetAddr> To = SS->CreateInternetAddr();
	bool bValid = false;
	To->SetIp(*IPAddress, bValid);
	To->SetPort(Port);
	int32 Sent = 0;
	if (bValid)
	{
		ReplySocket->SendTo(Packet.GetData(), Packet.Num(), Sent, *To);
	}
}

void UMusicMachineSubsystem::HandleOscMessage(const FOSCMessage& Message, const FString& IPAddress, int32 Port)
{
	// Addresses look like /mm/<instrument>/<hit|release|hello>
	TArray<FString> Parts;
	Message.GetAddress().GetFullPath().ParseIntoArray(Parts, TEXT("/"));
	if (Parts.Num() != 3 || Parts[0] != TEXT("mm"))
	{
		return;
	}
	const FName Instrument(*Parts[1]);
	const FString& What = Parts[2];
	const int32 Column = FindColumn(Instrument);

	if (Column == INDEX_NONE)
	{
		UnknownInstruments.Add(FString::Printf(TEXT("'%s' from %s"), *Parts[1], *IPAddress), FPlatformTime::Seconds());
		if (What == TEXT("hello"))
		{
			SendReply(IPAddress, Port, TEXT("/mm/unknown"), { Parts[1] });
		}
		return;
	}

	FMMInstrumentState& State = States[Column];
	const double Now = FPlatformTime::Seconds();
	const bool bWasConnected = Now - State.LastSeen < 3.0;
	if (!bWasConnected && !IsAuto(Column))
	{
		ClearHolds(Column);
		SettleUnsure(Column, false);
		Releases[Column] = EReleases::Unknown;
	}
	State.LastSeen = Now;
	State.FromAddress = IPAddress;

	if (What == TEXT("hello"))
	{
		// Sketches send hello(name); boards on Wi-Fi send hello(name, "board").
		FString Name, Kind;
		if (UOSCManager::GetString(Message, 0, Name))
		{
			State.PlayerName = Name;
		}
		const bool bBoard = UOSCManager::GetString(Message, 1, Kind) && Kind == TEXT("board");
		if (bBoard)
		{
			if (!State.IsBoardOnline(Now) && State.IsSketchOnline(Now))
			{
				// The board takes over from its laptop sketch, whose releases don't count from here on.
				ClearHolds(Column);
				Releases[Column] = EReleases::Unknown;
			}
			if (!State.IsBoardOnline(Now) || State.BoardAddress != IPAddress)
			{
				UE_LOG(LogMusicMachine, Log, TEXT("%s board on Wi-Fi (%s) at %s"), *Instrument.ToString(), *Name, *IPAddress);
			}
			State.LastBoardSeen = Now;
			State.BoardAddress = IPAddress;
		}
		else
		{
			State.LastSketchSeen = Now;
		}
		SendReply(IPAddress, Port, TEXT("/mm/welcome"), { UMusicMachineSettings::Get()->Instruments[Column].Label, TEXT("Music Machine") });
	}
	if (!bWasConnected)
	{
		UE_LOG(LogMusicMachine, Log, TEXT("%s connected (%s) from %s"), *Instrument.ToString(), *State.PlayerName, *IPAddress);
		State.ConnectedTime = Now;
		// A little "you're in" chord in the instrument's own sound (not during a song).
		if (Synth && !bPlaying && UMusicMachineSettings::Get()->bPlayHitSounds)
		{
			static const int32 Chime[] = { 60, 64, 67, 72 };
			Synth->NoteOn(Column, Instrument, 0, MakeArrayView(Chime), 0.6f, 0.9f);
		}
	}

	const EHitSource Source = (State.IsBoardOnline(Now) && IPAddress == State.BoardAddress) ? EHitSource::Board : EHitSource::Sketch;
	if (What == TEXT("hit"))
	{
		int32 Lane = 0, Midi = -1;
		float Velocity = 1.f;
		UOSCManager::GetInt32(Message, 0, Lane);
		UOSCManager::GetInt32(Message, 1, Midi);
		UOSCManager::GetFloat(Message, 2, Velocity);
		Hit(Column, Lane, Midi, Velocity, IPAddress, Source);
	}
	else if (What == TEXT("release"))
	{
		int32 Lane = 0;
		UOSCManager::GetInt32(Message, 0, Lane);
		Release(Column, Lane, Source);
	}
}

int32 UMusicMachineSubsystem::FindColumn(FName Instrument) const
{
	const TArray<FMMInstrumentConfig>& Instruments = UMusicMachineSettings::Get()->Instruments;
	for (int32 i = 0; i < Instruments.Num(); ++i)
	{
		if (Instruments[i].Id == Instrument)
		{
			return i;
		}
	}
	// The name on the screen works too: a board that calls itself GUITAR is player9.
	const FString Name = Instrument.ToString();
	for (int32 i = 0; i < Instruments.Num(); ++i)
	{
		if (Instruments[i].Label.Equals(Name, ESearchCase::IgnoreCase))
		{
			return i;
		}
	}
	return INDEX_NONE;
}

// ---------------------------------------------------------------- playing

void UMusicMachineSubsystem::RegisterHit(FName Instrument, int32 Lane, int32 Midi, float Velocity, const FString& From)
{
	const int32 Column = FindColumn(Instrument);
	if (Column != INDEX_NONE)
	{
		Hit(Column, Lane, Midi, Velocity, From, EHitSource::Keyboard);
	}
}

void UMusicMachineSubsystem::RegisterRelease(FName Instrument, int32 Lane)
{
	const int32 Column = FindColumn(Instrument);
	if (Column != INDEX_NONE)
	{
		Release(Column, Lane, EHitSource::Keyboard);
	}
}

void UMusicMachineSubsystem::Hit(int32 Column, int32 Lane, int32 Midi, float Velocity, const FString& From, EHitSource Source)
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	const double Now = FPlatformTime::Seconds();
	FMMInstrumentState& State = States[Column];

	// A board sending over Wi-Fi and its laptop sketch would both report the same press: the board wins.
	if (Source == EHitSource::Sketch && State.IsBoardOnline(Now))
	{
		return;
	}
	const FMMInstrumentConfig& Cfg = S->Instruments[Column];
	const int32 NumLanes = Cfg.NumLanes();
	const int32 ChartLane = ((Lane % NumLanes) + NumLanes) % NumLanes;
	const uint32 Mask = DisplayMask(Cfg, ChartLane);

	int32 TakenOver = INDEX_NONE;
	if (Source != EHitSource::Auto)
	{
		if (IsAuto(Column))
		{
			// Somebody is playing it now: start fresh with them. The note that just played is theirs to hold.
			if (Auto[Column].Lane == ChartLane) TakenOver = Holds[Column][ChartLane].Note;
			LetGoAuto(Column);
			ClearHolds(Column);
			Releases[Column] = EReleases::Unknown;
		}
		State.LastSeen = Now;
		Auto[Column].bPerson = true;
		Auto[Column].Missed = 0;
	}
	State.LastHit = Now;
	State.bHeld = true;
	State.HeldLanes |= Mask;
	if (State.LaneHitTime.Num() != Cfg.NumDisplayLanes()) State.LaneHitTime.Init(-1e9, Cfg.NumDisplayLanes());
	for (int32 d = 0; d < State.LaneHitTime.Num(); ++d)
	{
		if (Mask & (1u << d)) State.LaneHitTime[d] = Now;
	}

	const FName Instrument = Cfg.Id;
	UE_LOG(LogMusicMachine, Log, TEXT("hit %s lane %d note %d vel %.2f from %s"), *Instrument.ToString(), Lane, Midi, Velocity, *From);
	OnHit.Broadcast(Instrument, Lane, Midi, Velocity);

	FLaneHold& Hold = Holds[Column][ChartLane];
	const double HitTime = JudgeTime();
	if (Hold.bDown && Releases[Column] == EReleases::Unknown)
	{
		SetReleases(Column, EReleases::Never);  // pressed twice and never let go: this sender doesn't send releases
	}
	int32 Matched = INDEX_NONE;
	if (bPlaying)
	{
		UpdateHolds(Column, HitTime);
		Matched = Judge(Column, ChartLane, HitTime);
		if (Matched == INDEX_NONE && Notes.IsValidIndex(TakenOver) && HitTime - Notes[TakenOver].Time <= S->GoodWindowMs / 1000.0) Matched = TakenOver;
	}

	// Sound: the laptop sketch makes it when one is running; otherwise the built-in synth does.
	// An instrument that plays by itself is already in the song, unless its part was left out for a player.
	const bool bSound = Synth && (Source == EHitSource::Auto ? IsPartMuted(Column)
		: S->bPlayHitSounds && (Source == EHitSource::Keyboard || (Source == EHitSource::Board && !State.IsSketchOnline(Now))));

	// This lane is down now, and holds the note it just hit. Between notes, a quick let-go-and-press
	// (a bow changing direction) goes on holding the note it already had.
	Hold.bDown = true;
	Hold.bSound = bSound;
	Hold.SoundLane = Lane;
	if (Notes.IsValidIndex(Matched) && Cfg.HasHolds())
	{
		FMMChartNote& N = Notes[Matched];
		if (Hold.Note != Matched)
		{
			if (Hold.Note != INDEX_NONE) EndHold(Hold.Note, HitTime);
			Hold.Note = Matched;
			N.HeldFrom = HitTime;
			for (FLaneHold& Other : Holds[Column])
			{
				if (&Other == &Hold || Other.Note != Matched) continue;
				Other.Note = INDEX_NONE;  // this lane plays it now
				Other.bStarting = false;
			}
		}
		Hold.bStarting = false;
		N.bUnsure = false;
		N.PlayedLane = ChartLane;
		N.bHolding = !N.bHoldDone;
	}
	if (bSound)
	{
		if (Notes.IsValidIndex(Matched))
		{
			PlayChartNote(Column, Lane, Notes[Matched], FMath::Max(Velocity, 0.8f));  // played right: full and clear
		}
		else
		{
			// Between notes: still in key, but quieter so it doesn't cover the band.
			const int32 Pitch = PitchForHit(Column, Matched, Midi);
			Synth->NoteOn(Column, Instrument, Lane, MakeArrayView(&Pitch, 1), bPlaying ? Velocity * 0.45f : Velocity, 1.f);
		}
	}
}

void UMusicMachineSubsystem::PlayChartNote(int32 Column, int32 Lane, const FMMChartNote& Note, float Velocity)
{
	if (!Synth) return;
	TArray<int32, TInlineAllocator<8>> Pitches;
	Pitches.Add(Note.Midi);
	for (int32 P : Note.Chord) Pitches.AddUnique(P);
	Synth->NoteOn(Column, UMusicMachineSettings::Get()->Instruments[Column].Id, Lane, Pitches, Velocity, FMath::Clamp(Note.Duration + 0.1f, 0.25f, 4.f));
}

void UMusicMachineSubsystem::Release(int32 Column, int32 Lane, EHitSource Source)
{
	FMMInstrumentState& State = States[Column];
	if (Source == EHitSource::Sketch && State.IsBoardOnline(FPlatformTime::Seconds()))
	{
		return;
	}
	const FMMInstrumentConfig& Cfg = UMusicMachineSettings::Get()->Instruments[Column];
	const int32 NumLanes = Cfg.NumLanes();
	const int32 ChartLane = ((Lane % NumLanes) + NumLanes) % NumLanes;
	const double UpTime = JudgeTime();
	if (bPlaying) UpdateHolds(Column, UpTime);
	SetReleases(Column, EReleases::Sends);
	FLaneHold& Hold = Holds[Column][ChartLane];
	if (Hold.bDown)  // boards send each release twice, in case Wi-Fi loses one: the first one counts
	{
		Hold.bDown = false;
		Hold.UpAt = UpTime;
	}
	State.HeldLanes &= ~DisplayMask(Cfg, ChartLane);
	State.bHeld = State.HeldLanes != 0;
	if (Synth)
	{
		Synth->NoteOff(Column, Lane);
	}
}

int32 UMusicMachineSubsystem::PitchForHit(int32 Column, int32 MatchedNote, int32 SentMidi) const
{
	if (Notes.IsValidIndex(MatchedNote) && Notes[MatchedNote].Midi >= 0)
	{
		return Notes[MatchedNote].Midi;  // the note the song wants: always sounds right
	}
	if (SentMidi >= 0)
	{
		return SentMidi;
	}
	// No pitch sent (buttons, light sensors): use this instrument's chart note nearest to now.
	if (!NotesByColumn.IsValidIndex(Column))
	{
		return 60;
	}
	const double T = GetSongTime();
	int32 Best = INDEX_NONE;
	double BestDelta = TNumericLimits<double>::Max();
	for (int32 Index : NotesByColumn[Column])
	{
		const double Delta = FMath::Abs(Notes[Index].Time - T);
		if (Delta < BestDelta)
		{
			Best = Index;
			BestDelta = Delta;
		}
		else if (Notes[Index].Time > T)
		{
			break;
		}
	}
	return Notes.IsValidIndex(Best) && Notes[Best].Midi >= 0 ? Notes[Best].Midi : 60;
}

uint32 UMusicMachineSubsystem::DisplayMask(const FMMInstrumentConfig& Cfg, int32 Lane)
{
	if (Cfg.ButtonBits > 0)
	{
		// Held buttons as bits; nothing held (open strum) lights every button lane.
		const uint32 All = (1u << Cfg.ButtonBits) - 1;
		return Lane == 0 ? All : (uint32(Lane) & All);
	}
	return 1u << FMath::Clamp(Lane, 0, 31);
}

int32 UMusicMachineSubsystem::Judge(int32 Column, int32 Lane, double HitTime)
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	const double Good = S->GoodWindowMs / 1000.0;
	const double Perfect = S->PerfectWindowMs / 1000.0;

	// The closest unplayed note on the lane that was played; failing that, on any lane of this instrument.
	int32 Best = INDEX_NONE, BestOther = INDEX_NONE;
	double BestDelta = TNumericLimits<double>::Max(), BestOtherDelta = TNumericLimits<double>::Max();
	for (int32 Index : NotesByColumn[Column])
	{
		const FMMChartNote& N = Notes[Index];
		if (N.Time > HitTime + Good) break;
		// A note that was held into can still be pressed, a bit late. It's already scored, so that only uses up the press.
		const bool bMine = N.Lane == Lane || (N.bHolding && N.PlayedLane == Lane);
		if (N.Result != EMMJudgement::None && !(N.bHeldInto && bMine)) continue;
		if (N.bHolding && !bMine) continue;  // another lane is holding on into it
		const double Delta = FMath::Abs(N.Time - HitTime);
		if (Delta > Good) continue;
		if (bMine)
		{
			if (Delta < BestDelta) { Best = Index; BestDelta = Delta; }
		}
		else if (Delta < BestOtherDelta)
		{
			BestOther = Index;
			BestOtherDelta = Delta;
		}
	}

	EMMJudgement J = EMMJudgement::None;
	if (Best != INDEX_NONE)
	{
		J = BestDelta <= Perfect ? EMMJudgement::Perfect : EMMJudgement::Good;
	}
	else if (BestOther != INDEX_NONE && !S->bStrictLanes && !S->Instruments[Column].bRightLaneOnly)
	{
		Best = BestOther;  // right time, wrong pad / button: still counts, but only as Good
		J = EMMJudgement::Good;
	}
	if (Best == INDEX_NONE)
	{
		States[Column].ExtraHits++;  // playing between notes isn't punished
		return INDEX_NONE;
	}
	if (Notes[Best].bHeldInto)
	{
		Notes[Best].bHeldInto = false;
		return Best;
	}
	SetJudgement(Notes[Best], J);
	return Best;
}

void UMusicMachineSubsystem::SetJudgement(FMMChartNote& Note, EMMJudgement J)
{
	Note.Result = J;
	const FName Instrument = UMusicMachineSettings::Get()->Instruments[Note.Column].Id;
	UE_LOG(LogMusicMachine, Log, TEXT("judged %s lane %d note at %.2f: %s%s"), *Instrument.ToString(), Note.Lane, Note.Time,
		J == EMMJudgement::Perfect ? TEXT("PERFECT") : J == EMMJudgement::Good ? TEXT("GOOD") : TEXT("MISS"), Note.bHeldInto ? TEXT(" (held into)") : TEXT(""));
	FMMInstrumentState& State = States[Note.Column];
	State.LastJudgement = J;
	State.LastJudgementTime = FPlatformTime::Seconds();
	State.LastJudgedLane = Note.Lane;
	if (J == EMMJudgement::Miss)
	{
		State.Misses++;
		State.Combo = 0;
	}
	else
	{
		J == EMMJudgement::Perfect ? State.Perfects++ : State.Goods++;
		State.Combo++;
		State.BestCombo = FMath::Max(State.BestCombo, State.Combo);
	}
	OnJudged.Broadcast(Instrument, J);
}

// ---------------------------------------------------------------- held notes

namespace
{
	constexpr float TrailNote = 0.25f;     // notes this long have a trail
	constexpr float LongNote = 0.5f;       // notes this long have to be held for full credit; shorter ones can be tapped
	constexpr float JoinGap = 0.15f;       // a note this soon after the last one on its lane can be held into
	constexpr float BounceTime = 0.15f;    // letting go and pressing again this quickly goes on with the same hold
	constexpr float EarlyRelease = 0.2f;   // letting go this close to the end counts as holding it all
	constexpr float StartCredit = 0.5f;    // hitting the start is half of a long note, holding it the other half

	bool WasHit(const FMMChartNote& N) { return N.Result == EMMJudgement::Perfect || N.Result == EMMJudgement::Good; }
}

double UMusicMachineSubsystem::JudgeTime() const
{
	return GetSongTime() - UMusicMachineSettings::Get()->LatencyOffsetMs / 1000.0;
}

void UMusicMachineSubsystem::LinkNotes()
{
	const TArray<FMMInstrumentConfig>& Instruments = UMusicMachineSettings::Get()->Instruments;
	for (int32 Column = 0; Column < NotesByColumn.Num(); ++Column)
	{
		const FMMInstrumentConfig& Cfg = Instruments[Column];
		if (!Cfg.HasHolds()) continue;
		const TArray<int32>& Col = NotesByColumn[Column];
		for (int32 k = 0; k < Col.Num(); ++k)
		{
			FMMChartNote& N = Notes[Col[k]];
			const float End = N.Time + N.Duration;
			N.HoldEnd = k + 1 < Col.Num() ? FMath::Min(End, Notes[Col[k + 1]].Time) : End;
			N.bTrail = N.Duration >= TrailNote;
			N.bLong = N.HoldEnd - N.Time >= LongNote;
			const uint32 Mask = DisplayMask(Cfg, N.Lane);
			bool bTrail = false, bLane = false;
			for (int32 j = k + 1; j < Col.Num() && !(bTrail && bLane); ++j)
			{
				const FMMChartNote& Next = Notes[Col[j]];
				if (Next.Time > End + 1.f) break;
				if (!bTrail && (DisplayMask(Cfg, Next.Lane) & Mask))
				{
					N.NextInLane = Next.Time;
					bTrail = true;
				}
				if (!bLane && Next.Lane == N.Lane)
				{
					if (Next.Time <= End + JoinGap) N.Joined = Col[j];
					bLane = true;
				}
			}
		}
	}
}

void UMusicMachineSubsystem::UpdateHolds(int32 Column, double T)
{
	// A note that was held into is scored once its Perfect time is over: until then, pressing it again is better.
	const double ScoreAfter = FMath::Min(UMusicMachineSettings::Get()->PerfectWindowMs / 1000.f, JoinGap);
	for (FLaneHold& H : Holds[Column])
	{
		while (H.Note != INDEX_NONE)
		{
			FMMChartNote& N = Notes[H.Note];
			if (H.bStarting && T >= N.Time + ScoreAfter)
			{
				H.bStarting = false;
				if (N.Result == EMMJudgement::None)
				{
					if (Releases[Column] == EReleases::Sends)
					{
						N.bHeldInto = true;
						SetJudgement(N, EMMJudgement::Good);
					}
					else
					{
						N.bUnsure = true;
					}
				}
			}
			if (!H.bStarting && !WasHit(N) && !N.bUnsure)
			{
				N.bHolding = false;
				H.Note = INDEX_NONE;
				break;
			}

			// Still down (or let go only just now) when the next note on this lane starts: that one is held too.
			const double HeldTo = H.bDown ? T : H.UpAt;
			if (!H.bStarting && N.Joined != INDEX_NONE && HeldTo >= Notes[N.Joined].Time)
			{
				const int32 NextIndex = N.Joined;
				FMMChartNote& Next = Notes[NextIndex];
				EndHold(H.Note, Next.Time);
				H.Note = INDEX_NONE;
				if (Next.Result == EMMJudgement::None && Releases[Column] != EReleases::Never)
				{
					H.Note = NextIndex;
					H.bStarting = true;
					Next.bHolding = true;
					Next.HeldFrom = Next.Time;
					Next.PlayedLane = int32(&H - Holds[Column].GetData());
					if (H.bDown && H.bSound && Releases[Column] == EReleases::Sends)
					{
						PlayChartNote(Column, H.SoundLane, Next, 0.8f);
					}
				}
				continue;
			}

			if (!H.bStarting && !H.bDown && T - H.UpAt > BounceTime)
			{
				EndHold(H.Note, H.UpAt);
				H.Note = INDEX_NONE;
			}
			else if (T >= N.HoldEnd && !H.bStarting)
			{
				EndHold(H.Note, N.HoldEnd);
				if (N.Joined == INDEX_NONE) H.Note = INDEX_NONE;
			}
			break;
		}
	}
}

void UMusicMachineSubsystem::EndHold(int32 Index, double At)
{
	FMMChartNote& N = Notes[Index];
	N.bHolding = false;
	if (N.bHoldDone) return;
	N.bHoldDone = true;
	if (!N.bLong) return;

	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	const FName Instrument = S->Instruments[N.Column].Id;
	const float* Limit = S->HoldLimitSeconds.Find(Instrument);
	if (At >= N.HoldEnd - EarlyRelease || (Limit && At - N.HeldFrom >= *Limit))
	{
		return;  // held all of it
	}
	const float Length = FMath::Max(N.HoldEnd - N.Time, 0.01f);
	const float Held = FMath::Clamp((float)At - FMath::Max(N.Time, N.HeldFrom), 0.f, Length);
	const float Lost = (1.f - StartCredit) * (1.f - Held / Length);
	N.bLetGo = true;
	States[N.Column].HoldLost += Lost;
	UE_LOG(LogMusicMachine, Log, TEXT("let go %s note at %.2f: held %.2f of %.2f s, credit %.2f"), *Instrument.ToString(), N.Time, Held, Length, 1.f - Lost);
}

void UMusicMachineSubsystem::SetReleases(int32 Column, EReleases Known)
{
	if (Releases[Column] == Known) return;
	Releases[Column] = Known;
	SettleUnsure(Column, Known == EReleases::Sends);
}

void UMusicMachineSubsystem::SettleUnsure(int32 Column, bool bCount)
{
	FMMInstrumentState& State = States[Column];
	for (int32 Index : NotesByColumn[Column])
	{
		FMMChartNote& N = Notes[Index];
		if (!N.bUnsure) continue;
		N.bUnsure = false;
		if (bCount)
		{
			if (N.Result == EMMJudgement::Miss) State.Misses--;
			N.Result = EMMJudgement::Good;
			N.bHeldInto = true;
			State.Goods++;
			State.Combo++;
			State.BestCombo = FMath::Max(State.BestCombo, State.Combo);
			UE_LOG(LogMusicMachine, Log, TEXT("judged %s lane %d note at %.2f: GOOD (held into, settled now)"), *UMusicMachineSettings::Get()->Instruments[Column].Id.ToString(), N.Lane, N.Time);
		}
		else if (N.Result == EMMJudgement::Miss)
		{
			State.Combo = 0;
		}
	}
}

void UMusicMachineSubsystem::ClearHolds(int32 Column)
{
	for (FLaneHold& H : Holds[Column])
	{
		if (Notes.IsValidIndex(H.Note)) Notes[H.Note].bHolding = false;
		H = FLaneHold();
	}
	if (States[Column].HeldLanes != 0 && Synth) Synth->NoteOff(Column, -1);
	States[Column].HeldLanes = 0;
	States[Column].bHeld = false;
}

// ---------------------------------------------------------------- instruments that play by themselves

bool UMusicMachineSubsystem::IsAuto(int32 Column) const
{
	if (!Auto.IsValidIndex(Column) || !Auto[Column].bOn || Auto[Column].bPerson || Column == PracticeColumn) return false;
	// Keyboard practice from the start menu: they picked this instrument to play it themselves.
	return !(HasPerson(Column) && States[Column].PlayerName == TEXT("Keyboard"));
}

void UMusicMachineSubsystem::LetGoAuto(int32 Column)
{
	const int32 Lane = Auto[Column].Lane;
	if (Lane == INDEX_NONE) return;
	Auto[Column].Lane = INDEX_NONE;
	Release(Column, Lane, EHitSource::Auto);
}

void UMusicMachineSubsystem::TickAuto(int32 Column, double T)
{
	FAutoPlayer& A = Auto[Column];
	if (!A.bOn) return;
	const bool bPlays = IsAuto(Column);
	if (!bPlays || T >= A.ReleaseAt) LetGoAuto(Column);

	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	const double Perfect = S->PerfectWindowMs / 1000.0, Good = S->GoodWindowMs / 1000.0;
	const TArray<int32>& Col = NotesByColumn[Column];
	for (; A.Next < Col.Num(); ++A.Next, A.PressAt = -1.0)
	{
		const FMMChartNote& N = Notes[Col[A.Next]];
		if (A.PressAt < 0.0)
		{
			// Nobody is exactly on time: usually a little early or late, now and then enough to only be Good.
			const bool bLoose = FMath::FRand() < 0.07f;
			const double Off = bLoose ? FMath::Min(Perfect * 1.25, (Perfect + Good) * 0.5) : Perfect * 0.5 * FMath::FRand();
			A.PressAt = FMath::Max(0.0, N.Time + (FMath::RandBool() ? Off : -Off));
		}
		if (T < A.PressAt) return;
		if (!bPlays || N.Result != EMMJudgement::None || T > N.Time + Good) continue;
		if (FMath::FRand() < 0.03f) continue;  // and nobody gets every note

		LetGoAuto(Column);
		Hit(Column, N.Lane, N.Midi, 1.f, TEXT("auto"), EHitSource::Auto);
		// Holds it like a player: to its end, or lets go just in time for the next one.
		double Up = N.Time + N.Duration;
		if (A.Next + 1 < Col.Num()) Up = FMath::Min(Up, Notes[Col[A.Next + 1]].Time - 0.13);
		A.Lane = N.Lane;
		A.ReleaseAt = FMath::Max(Up, T + 0.08);
	}
}

void UMusicMachineSubsystem::AdjustLookahead(float Factor)
{
	Lookahead = FMath::Clamp(Lookahead * Factor, 1.5f, 10.f);
}

bool UMusicMachineSubsystem::HasPractice()
{
#if PLATFORM_WINDOWS
	static const bool bOn = FParse::Param(FCommandLine::Get(), TEXT("mmpractice"));
	return bOn;
#else
	return true;
#endif
}

void UMusicMachineSubsystem::SetPracticeColumn(int32 Column)
{
	const double Now = FPlatformTime::Seconds();
	if (States.IsValidIndex(PracticeColumn))
	{
		// Let go of everything, and free the column unless a real board is on it too.
		FMMInstrumentState& Old = States[PracticeColumn];
		ClearHolds(PracticeColumn);
		Releases[PracticeColumn] = EReleases::Unknown;
		if (!Old.IsBoardOnline(Now) && !Old.IsSketchOnline(Now))
		{
			Old.LastSeen = -1e9;
			Old.ConnectedTime = -1e9;
			Old.PlayerName.Reset();
		}
	}
	PracticeColumn = States.IsValidIndex(Column) ? Column : INDEX_NONE;
	if (PracticeColumn != INDEX_NONE)
	{
		FMMInstrumentState& State = States[PracticeColumn];
		State.PlayerName = TEXT("Keyboard");
		State.LastSeen = Now;
		State.ConnectedTime = Now;
		Releases[PracticeColumn] = EReleases::Sends;
	}
}

void UMusicMachineSubsystem::Tick(float DeltaTime)
{
	if (States.IsValidIndex(PracticeColumn))
	{
		States[PracticeColumn].LastSeen = FPlatformTime::Seconds();  // the keyboard never drops out
	}
	for (int32 Column = 0; Column < States.Num(); ++Column)
	{
		if (IsAuto(Column) && States[Column].PlayerName.IsEmpty()) States[Column].PlayerName = UMusicMachineSettings::Get()->Instruments[Column].Player;
		const bool bOnline = HasPerson(Column);
		if (bOnline == WasOnline[Column]) continue;
		WasOnline[Column] = bOnline;
		if (bOnline) continue;
		if (IsAuto(Column)) continue;  // they weren't playing: it goes on by itself
		Auto[Column].bPerson = false;
		// Dropped out: nothing is held any more. A note it was holding counts up to its last message.
		const double LastSeen = JudgeTime() - (FPlatformTime::Seconds() - States[Column].LastSeen);
		for (const FLaneHold& H : Holds[Column])
		{
			if (bPlaying && H.Note != INDEX_NONE) EndHold(H.Note, LastSeen);
		}
		ClearHolds(Column);
		SettleUnsure(Column, false);
		Releases[Column] = EReleases::Unknown;
	}
	if (bMusicOpenPending && Music)
	{
		bMusicOpenPending = false;
		Music->Open(BackingPath.IsEmpty() ? MusicPath : BackingPath);
	}
	if (!bPlaying)
	{
		// Between songs: get the music ready for whoever is connected, so Space can start it right away
		// (opening a MIDI file takes a few seconds). Wait until the line-up has held still for a moment.
		const double Now = FPlatformTime::Seconds();
		if (Now >= NextBackingCheck)
		{
			NextBackingCheck = Now + 0.5;
			const FString Key = CoveredParts(Now, nullptr);
			if (Key != PendingKey)
			{
				PendingKey = Key;
				PendingSince = Now;
			}
			else if (Key != BackingKey && Now - PendingSince >= 1.5)
			{
				UpdateBackingTrack();
			}
		}
		return;
	}
	// Start the music when the countdown reaches the start point.
	const UMusicMachineSettings* Settings = UMusicMachineSettings::Get();
	const double MusicTime = GetSongTime() - Settings->MusicOffsetMs / 1000.0;
	if (!bMusicPlaying && bMusicEnabled && Music && Music->IsReady() && MusicTime >= FMath::Max(0.0, (double)Settings->StartAtSeconds))
	{
		// Music time 0 is at this clock time; the music thread works out the position when it plays.
		Music->PlayAt(SongStartClock + Settings->MusicOffsetMs / 1000.0);
		bMusicPlaying = true;  // even if it fails, don't retry every frame
	}

	const double T = JudgeTime();
	const double Good = Settings->GoodWindowMs / 1000.0;

	// Notes that slid past the window without a hit are misses, but only for someone who is playing:
	// nobody is on an empty lane, so its notes just go by.
	for (int32 Column = 0; Column < NotesByColumn.Num(); ++Column)
	{
		TickAuto(Column, T);
		const bool bPlayer = IsOnline(Column);
		UpdateHolds(Column, T);
		const TArray<int32>& Col = NotesByColumn[Column];
		int32& Next = NextMissCheck[Column];
		while (Next < Col.Num() && Notes[Col[Next]].Time + Good < T)
		{
			FMMChartNote& N = Notes[Col[Next]];
			if (bPlayer && N.Result == EMMJudgement::None)
			{
				if (N.bUnsure)
				{
					N.Result = EMMJudgement::Miss;  // held into, as far as we know: don't call it a miss on screen yet
					States[Column].Misses++;
				}
				else
				{
					SetJudgement(N, EMMJudgement::Miss);
				}
				// Whoever took over has stopped playing: it goes on by itself.
				if (Auto[Column].bOn && Auto[Column].bPerson && !N.bUnsure && ++Auto[Column].Missed >= 3) Auto[Column].bPerson = false;
			}
			++Next;
		}
	}

	if (GetSongTime() > SongLength + 2.0)
	{
		StopSong();
		bFinished = true;
	}
}

double UMusicMachineSubsystem::GetSongTime() const
{
	return bPlaying ? FPlatformTime::Seconds() - SongStartClock : StoppedSongTime;
}

void UMusicMachineSubsystem::StartSong()
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	MusicStop();
	UpdateBackingTrack();
	ResetScores();
	SongStartClock = FPlatformTime::Seconds() + S->LeadInSeconds - S->StartAtSeconds;
	bPlaying = true;
	bFinished = false;

	// Notes before the start point don't count.
	for (int32 Column = 0; Column < NotesByColumn.Num(); ++Column)
	{
		int32 Count = 0;
		for (int32 Index : NotesByColumn[Column])
		{
			if (Notes[Index].Time >= S->StartAtSeconds) Count++;
		}
		States[Column].TotalNotes = Count;
		int32& Next = NextMissCheck[Column];
		Next = 0;
		while (Next < NotesByColumn[Column].Num() && Notes[NotesByColumn[Column][Next]].Time < S->StartAtSeconds) ++Next;
		Auto[Column].Next = Next;
	}
	UE_LOG(LogMusicMachine, Log, TEXT("Song started"));
}

void UMusicMachineSubsystem::StopSong()
{
	StoppedSongTime = GetSongTime();
	bPlaying = false;
	MusicStop();
	for (int32 Column = 0; Column < Holds.Num(); ++Column)
	{
		ClearHolds(Column);
		SettleUnsure(Column, false);
		Auto[Column].Lane = INDEX_NONE;
		const FMMInstrumentState& St = States[Column];
		if (St.Perfects + St.Goods + St.Misses > 0)
		{
			UE_LOG(LogMusicMachine, Log, TEXT("result %s: %d perfect, %d good, %d missed, best streak %d, %.2f lost by letting go early"),
				*UMusicMachineSettings::Get()->Instruments[Column].Id.ToString(), St.Perfects, St.Goods, St.Misses, St.BestCombo, St.HoldLost);
		}
	}
}

// ---------------------------------------------------------------- music

FString UMusicMachineSubsystem::CoveredParts(double Now, TArray<bool>* OutMuted) const
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	FString Key;
	if (OutMuted) OutMuted->Init(false, States.Num());
	if (!S->bMuteConnectedParts || MusicPath.IsEmpty())
	{
		return Key;
	}
	// Players whose sound is covered: a laptop sketch, or a board on Wi-Fi with the built-in synth on.
	for (int32 c = 0; c < States.Num() && c < S->Instruments.Num(); ++c)
	{
		const bool bCovered = States[c].IsSketchOnline(Now) || (States[c].IsBoardOnline(Now) && S->bPlayHitSounds);
		if (!bCovered || IsAuto(c) || !ColumnTrack.IsValidIndex(c) || ColumnTrack[c] == INDEX_NONE) continue;
		if (OutMuted) (*OutMuted)[c] = true;
		Key += FString::Printf(TEXT("%d,"), c);
	}
	return Key;
}

void UMusicMachineSubsystem::UpdateBackingTrack()
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	TArray<bool> Muted;
	const FString Key = CoveredParts(FPlatformTime::Seconds(), &Muted);
	PendingKey = Key;
	if (Key == BackingKey)
	{
		return;  // the music already has the right parts
	}
	BackingKey = Key;
	BackingPath.Reset();
	PartMuted.Init(false, States.Num());

	TMap<int32, TSet<int32>> Mute;  // MIDI track -> notes to silence (empty = all)
	for (int32 c = 0; c < Muted.Num() && c < S->Instruments.Num(); ++c)
	{
		if (!Muted[c]) continue;
		TSet<int32>& PadNotes = Mute.FindOrAdd(ColumnTrack[c]);
		const FMMInstrumentConfig& Cfg = S->Instruments[c];
		if (Cfg.LaneMatch == EMMLaneMatch::Exact)
		{
			// Drums: only the pads (kick and snare keep playing)
			for (const FMMLane& L : Cfg.Lanes) PadNotes.Append(L.Notes);
		}
	}

	if (!Key.IsEmpty() && !MusicPath.IsEmpty())
	{
		TArray<uint8> D;
		if (FFileHelper::LoadFileToArray(D, *MusicPath) && D.Num() > 14 && FMemory::Memcmp(D.GetData(), "MThd", 4) == 0)
		{
			auto BE32 = [&D](int32 P) { return (uint32(D[P]) << 24) | (uint32(D[P + 1]) << 16) | (uint32(D[P + 2]) << 8) | uint32(D[P + 3]); };
			auto Vlq = [&D](int32& P, int32 End) { uint32 V = 0; while (P < End) { const uint8 B = D[P++]; V = (V << 7) | (B & 0x7F); if (!(B & 0x80)) break; } return V; };
			int32 Pos = 8 + BE32(4), Track = 0, Silenced = 0;
			while (Pos + 8 <= D.Num())
			{
				const bool bTrack = FMemory::Memcmp(D.GetData() + Pos, "MTrk", 4) == 0;
				const int32 Len = (int32)BE32(Pos + 4);
				const int32 End = FMath::Min(Pos + 8 + Len, D.Num());
				if (bTrack)
				{
					if (const TSet<int32>* MuteNotes = Mute.Find(Track))
					{
						// Walk the events; a note-on with velocity 0 is silent, so the file keeps its exact layout.
						int32 P = Pos + 8;
						uint8 Status = 0;
						while (P < End)
						{
							Vlq(P, End);
							if (P >= End) break;
							const uint8 B = D[P];
							if (B == 0xFF) { P += 2; const uint32 L = Vlq(P, End); P += L; continue; }
							if (B == 0xF0 || B == 0xF7) { P += 1; const uint32 L = Vlq(P, End); P += L; continue; }
							if (B & 0x80) { Status = B; ++P; }
							const uint8 Type = Status & 0xF0;
							const int32 Bytes = (Type == 0xC0 || Type == 0xD0) ? 1 : 2;
							if (Type == 0x90 && P + 1 < End && D[P + 1] > 0 && (MuteNotes->Num() == 0 || MuteNotes->Contains(D[P])))
							{
								D[P + 1] = 0;
								++Silenced;
							}
							P += Bytes;
						}
					}
					++Track;
				}
				Pos += 8 + Len;
			}
			// A new name each time: the copy that is playing stays locked by the MIDI player.
			const FString Out = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / FString::Printf(TEXT("MusicMachine/backing_%d.mid"), ++BackingCount));
			if (FFileHelper::SaveArrayToFile(D, *Out))
			{
				BackingPath = Out;
				PartMuted = Muted;
				UE_LOG(LogMusicMachine, Log, TEXT("Music: connected players' parts left out (%d notes silenced)"), Silenced);
			}
		}
	}
	if (Music)
	{
		Music->Open(BackingPath.IsEmpty() ? MusicPath : BackingPath);
		bMusicOpenPending = false;
	}
}

void UMusicMachineSubsystem::MusicStop()
{
	if (Music && bMusicPlaying)
	{
		Music->StopPlaying();
	}
	bMusicPlaying = false;
}

void UMusicMachineSubsystem::ToggleMusic()
{
	bMusicEnabled = !bMusicEnabled;
	if (!bMusicEnabled) MusicStop();  // Tick restarts it at the right spot when turned back on
}

void UMusicMachineSubsystem::ToggleSong()
{
	if (bPlaying) StopSong(); else StartSong();
}

void UMusicMachineSubsystem::ResetScores()
{
	for (FMMInstrumentState& S : States)
	{
		S.Combo = S.BestCombo = S.Perfects = S.Goods = S.Misses = S.ExtraHits = 0;
		S.LastJudgement = EMMJudgement::None;
		S.LastJudgementTime = -1e9;
		S.HoldLost = 0.f;
	}
	for (FMMChartNote& N : Notes)
	{
		N.Result = EMMJudgement::None;
		N.bHolding = N.bLetGo = N.bHoldDone = N.bHeldInto = N.bUnsure = false;
		N.PlayedLane = INDEX_NONE;
	}
	for (int32 Column = 0; Column < Holds.Num(); ++Column) ClearHolds(Column);
	for (FAutoPlayer& A : Auto)
	{
		A.Next = A.Missed = 0;
		A.PressAt = -1.0;
		A.Lane = INDEX_NONE;
	}
	StoppedSongTime = 0.0;
}

// ---------------------------------------------------------------- the chart

void UMusicMachineSubsystem::ReloadSong()
{
	StopSong();
	LoadSong();
}

void UMusicMachineSubsystem::LoadSong()
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	const int32 NumColumns = S->Instruments.Num();

	// Keep connection info across reloads.
	States.SetNum(NumColumns);
	Holds.Reset();
	Holds.SetNum(NumColumns);
	for (int32 Column = 0; Column < NumColumns; ++Column) Holds[Column].SetNum(S->Instruments[Column].NumLanes());
	Releases.Init(EReleases::Unknown, NumColumns);
	WasOnline.Init(false, NumColumns);
	TArray<FString> AutoIds;
	S->AutoPlay.ParseIntoArray(AutoIds, TEXT(","));
	for (FString& Id : AutoIds) Id.TrimStartAndEndInline();
	Auto.Init(FAutoPlayer(), NumColumns);
	for (int32 Column = 0; Column < NumColumns; ++Column) Auto[Column].bOn = AutoIds.Contains(S->Instruments[Column].Id.ToString());
	Notes.Reset();
	Tracks.Reset();
	BeatTimes.Reset();
	MusicPath.Reset();
	BackingPath.Reset();
	BackingKey.Reset();
	PartMuted.Init(false, NumColumns);

	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectContentDir(), S->SongFile));
	if (FPaths::FileExists(Path) && LoadMidiChart(Path))
	{
		MusicPath = Path;
	}
	else
	{
		BuildDemoChart();
		SongStatus = FString::Printf(TEXT("Demo chart (%s not found)"), *S->SongFile);
	}
	// Opened on the first Tick, on the music thread (it takes a few seconds). Not here: the engine makes a
	// throwaway world before the real map loads, and closing a half-open file would hold that up.
	bMusicOpenPending = true;
	bMusicPlaying = false;
	PendingKey.Reset();

	// Clear out old backing copies (any still open by the MIDI player just stay).
	{
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("MusicMachine");
		TArray<FString> Old;
		IFileManager::Get().FindFiles(Old, *(Dir / TEXT("backing*.mid")), true, false);
		for (const FString& F : Old) IFileManager::Get().Delete(*(Dir / F), false, false, true);
	}

	Notes.Sort([](const FMMChartNote& A, const FMMChartNote& B) { return A.Time < B.Time; });
	NotesByColumn.Reset();
	NotesByColumn.SetNum(NumColumns);
	NextMissCheck.Init(0, NumColumns);
	SongLength = 0.f;
	for (int32 i = 0; i < Notes.Num(); ++i)
	{
		NotesByColumn[Notes[i].Column].Add(i);
		SongLength = FMath::Max(SongLength, Notes[i].Time + Notes[i].Duration);
	}
	for (int32 Column = 0; Column < NumColumns; ++Column)
	{
		States[Column].TotalNotes = NotesByColumn[Column].Num();
		// Summary for the log: notes per lane, and how many were played together with another lane.
		TArray<int32> PerLane;
		PerLane.SetNumZeroed(S->Instruments[Column].NumLanes());
		int32 Together = 0;
		for (int32 k = 0; k < NotesByColumn[Column].Num(); ++k)
		{
			const FMMChartNote& N = Notes[NotesByColumn[Column][k]];
			if (PerLane.IsValidIndex(N.Lane)) PerLane[N.Lane]++;
			if (k > 0 && Notes[NotesByColumn[Column][k - 1]].Time == N.Time) Together++;
		}
		FString Lanes;
		for (int32 L : PerLane) Lanes += FString::Printf(TEXT(" %d"), L);
		UE_LOG(LogMusicMachine, Log, TEXT("%s: %d notes, per lane:%s, %d together"),
			*S->Instruments[Column].Label, NotesByColumn[Column].Num(), *Lanes, Together);
	}
	LinkNotes();
	ResetScores();
	UE_LOG(LogMusicMachine, Log, TEXT("%s: %d notes, %.1f s"), *SongStatus, Notes.Num(), SongLength);
}

bool UMusicMachineSubsystem::LoadMidiChart(const FString& Path)
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	UMidiFile* Midi = NewObject<UMidiFile>(this);
	if (Midi->LoadStdMidiFile(Path, Harmonix::Midi::Constants::GTicksPerQuarterNoteInt,
		Harmonix::Midi::Constants::EMidiTextEventEncoding::UTF8, false) != UMidiFile::ELoadResult::Success)
	{
		UE_LOG(LogMusicMachine, Warning, TEXT("Could not read MIDI file %s"), *Path);
		return false;
	}
	const FSongMaps* Maps = Midi->GetSongMaps();

	// 1. Describe every track.
	for (int32 t = 0; t < Midi->GetNumTracks(); ++t)
	{
		const FMidiTrack* Track = Midi->GetTrack(t);
		FMMTrackInfo Info;
		Info.Index = t;
		Info.Name = Track->GetName() ? *Track->GetName() : FString();
		for (const FMidiEvent& E : Track->GetEvents())
		{
			const FMidiMsg& M = E.GetMsg();
			if (M.IsNoteOn() && !M.IsNoteOff())
			{
				Info.NoteCount++;
				Info.LowestNote = FMath::Min<int32>(Info.LowestNote, M.GetStdData1());
				Info.HighestNote = FMath::Max<int32>(Info.HighestNote, M.GetStdData1());
			}
		}
		Tracks.Add(Info);
		UE_LOG(LogMusicMachine, Log, TEXT("MIDI track %d '%s': %d notes (%d-%d)"), t, *Info.Name, Info.NoteCount, Info.LowestNote, Info.HighestNote);
	}

	ColumnTrack.Init(INDEX_NONE, S->Instruments.Num());

	// 2. Decide which track feeds which column.
	TArray<int32> TrackForColumn;
	TrackForColumn.Init(INDEX_NONE, S->Instruments.Num());
	bool bAnyNamed = false;
	for (int32 c = 0; c < S->Instruments.Num(); ++c)
	{
		const FString& Want = S->Instruments[c].MidiTrack;
		if (Want.IsEmpty()) continue;
		bAnyNamed = true;
		if (Want.IsNumeric())
		{
			const int32 Index = FCString::Atoi(*Want);
			if (Tracks.IsValidIndex(Index)) TrackForColumn[c] = Index;
		}
		else
		{
			for (const FMMTrackInfo& Info : Tracks)
			{
				if (Info.Name.Contains(Want, ESearchCase::IgnoreCase)) { TrackForColumn[c] = Info.Index; break; }
			}
		}
	}
	if (!bAnyNamed)
	{
		// Nothing set up yet: hand out the tracks that have notes, in order.
		int32 c = 0;
		for (const FMMTrackInfo& Info : Tracks)
		{
			if (Info.NoteCount > 0 && c < TrackForColumn.Num()) TrackForColumn[c++] = Info.Index;
		}
	}

	// 3. Read the notes (with lengths) of a track.
	struct FRaw { float Time; float Duration; int32 Note; };
	auto ReadTrack = [&](int32 t)
	{
		TArray<FRaw> Raw;
		TMap<int32, int32> Open;  // note -> index in Raw
		for (const FMidiEvent& E : Midi->GetTrack(t)->GetEvents())
		{
			const FMidiMsg& M = E.GetMsg();
			if (!M.IsStd()) continue;
			const float TimeSec = Maps->TickToMs(E.GetTick()) / 1000.f;
			if (M.IsNoteOn() && !M.IsNoteOff())
			{
				Open.Add(M.GetStdData1(), Raw.Add({ TimeSec, 0.f, M.GetStdData1() }));
			}
			else if (M.IsNoteOff())
			{
				if (int32* Found = Open.Find(M.GetStdData1()))
				{
					Raw[*Found].Duration = TimeSec - Raw[*Found].Time;
					Open.Remove(M.GetStdData1());
				}
			}
		}
		return Raw;
	};

	TArray<TArray<FRaw>> RawByColumn;
	RawByColumn.SetNum(S->Instruments.Num());
	const int32 Assigned = TrackForColumn.FilterByPredicate([](int32 t) { return t != INDEX_NONE; }).Num();

	if (!bAnyNamed && Assigned < S->Instruments.Num())
	{
		// Fewer tracks than instruments (e.g. a melody-only MIDI): pool every note and split the
		// pitch range into one band per column, low notes on the left.
		TArray<FRaw> All;
		for (const FMMTrackInfo& Info : Tracks)
		{
			if (Info.NoteCount > 0) { All.Append(ReadTrack(Info.Index)); Tracks[Info.Index].Column = -2; }
		}
		TArray<int32> Pitches;
		for (const FRaw& R : All) Pitches.AddUnique(R.Note);
		Pitches.Sort();
		const int32 Columns = S->Instruments.Num();
		for (const FRaw& R : All)
		{
			const int32 Rank = Pitches.IndexOfByKey(R.Note);
			RawByColumn[FMath::Min(Rank * Columns / FMath::Max(Pitches.Num(), 1), Columns - 1)].Add(R);
		}
		UE_LOG(LogMusicMachine, Log, TEXT("Only %d note track(s): splitting %d notes by pitch across %d columns"), Assigned, All.Num(), Columns);
	}
	else
	{
		for (int32 c = 0; c < TrackForColumn.Num(); ++c)
		{
			if (TrackForColumn[c] == INDEX_NONE) continue;
			Tracks[TrackForColumn[c]].Column = c;
			ColumnTrack[c] = TrackForColumn[c];
			RawByColumn[c] = ReadTrack(TrackForColumn[c]);
		}
	}

	// 4. Turn each column's notes into chart notes, each in the lane (pad, button, string ...) that plays it.
	for (int32 c = 0; c < RawByColumn.Num(); ++c)
	{
		TArray<FRaw>& Raw = RawByColumn[c];
		const FMMInstrumentConfig& Config = S->Instruments[c];
		bool bUseFilter = Config.OnlyNotes.Num() > 0
			&& Raw.ContainsByPredicate([&](const FRaw& R) { return Config.OnlyNotes.Contains(R.Note); });
		// An Exact lane list that matches nothing in the track would leave the column empty: use one lane then.
		const bool bExactOk = Config.LaneMatch != EMMLaneMatch::Exact
			|| Raw.ContainsByPredicate([&](const FRaw& R) { return LaneForNote(Config, R.Note) != INDEX_NONE; });
		Raw.Sort([](const FRaw& A, const FRaw& B) { return A.Time != B.Time ? A.Time < B.Time : A.Note < B.Note; });

		constexpr float TogetherSec = 0.03f;  // notes this close count as played together
		float LastKept = -1000.f;
		for (int32 i = 0; i < Raw.Num(); )
		{
			// One group of notes that start together.
			int32 End = i;
			while (End < Raw.Num() && Raw[End].Time - Raw[i].Time <= TogetherSec) ++End;
			const float GroupTime = Raw[i].Time;

			TArray<FMMChartNote, TInlineAllocator<8>> Group;
			for (int32 k = i; k < End; ++k)
			{
				const FRaw& R = Raw[k];
				if (bUseFilter && !Config.OnlyNotes.Contains(R.Note)) continue;
				const int32 Lane = bExactOk ? LaneForNote(Config, R.Note) : 0;
				if (Lane == INDEX_NONE) continue;
				FMMChartNote N;
				N.Time = GroupTime;
				N.Duration = R.Duration;
				N.Midi = R.Note;
				N.Column = c;
				N.Lane = Lane;
				Group.Add(N);
			}
			i = End;
			if (Group.Num() == 0) continue;
			if ((GroupTime - LastKept) * 1000.f < Config.MinGapMs) continue;  // thin fast runs: easier to play
			LastKept = GroupTime;

			if (Config.bAllowTogether)
			{
				// One gem per lane (crash + hat together = two gems).
				uint32 Used = 0;
				for (const FMMChartNote& N : Group)
				{
					if (Used & (1u << (N.Lane & 31))) continue;
					Used |= 1u << (N.Lane & 31);
					Notes.Add(N);
				}
			}
			else
			{
				// A chord is one note: the lowest (bass, piano) or the top one (melodies).
				int32 Pick = 0;
				for (int32 k = 1; k < Group.Num(); ++k)
				{
					if (Config.bChordTopNote ? Group[k].Midi > Group[Pick].Midi : Group[k].Midi < Group[Pick].Midi) Pick = k;
				}
				FMMChartNote& Added = Notes.Add_GetRef(Group[Pick]);
				Added.Chord.Add(Added.Midi);
				for (const FMMChartNote& G : Group) Added.Chord.AddUnique(G.Midi);
			}
		}
	}

	// Beat times for the highway's fret lines.
	const float LastMs = Maps->TickToMs(Midi->GetLastEventTick());
	const int32 TicksPerBeat = Harmonix::Midi::Constants::GTicksPerQuarterNoteInt;
	for (int32 Tick = 0; ; Tick += TicksPerBeat)
	{
		const float Ms = Maps->TickToMs(Tick);
		if (Ms > LastMs + 4000.f || BeatTimes.Num() > 20000) break;
		BeatTimes.Add(Ms / 1000.f);
	}

	SongStatus = FPaths::GetCleanFilename(Path);
	return true;
}

void UMusicMachineSubsystem::BuildDemoChart()
{
	// A simple pattern so the screen can be tested with no MIDI file: 32 bars,
	// each column plays a different rhythm.
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	const float Beat = 60.f / FMath::Max(S->DemoBpm, 30.f);
	const int32 Columns = S->Instruments.Num();
	for (int32 BeatIndex = 0; BeatIndex < 34 * 4; ++BeatIndex)
	{
		BeatTimes.Add(BeatIndex * Beat);
		if (BeatIndex >= 32 * 4) continue;
		for (int32 c = 0; c < Columns; ++c)
		{
			const int32 Every = 1 + (c % 4);  // 1, 2, 3, 4 beats
			if ((BeatIndex + c) % Every != 0) continue;
			FMMChartNote N;
			N.Time = BeatIndex * Beat;
			N.Column = c;
			N.Lane = (BeatIndex / Every) % S->Instruments[c].NumLanes();
			N.Midi = 60 + c;
			Notes.Add(N);
		}
	}
}
