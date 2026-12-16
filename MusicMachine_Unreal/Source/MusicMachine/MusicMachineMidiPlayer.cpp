#include "MusicMachineMidiPlayer.h"

#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <mmsystem.h>
#include "Windows/HideWindowsPlatformTypes.h"
#elif PLATFORM_MAC
#include <AudioToolbox/AudioToolbox.h>
#endif

DEFINE_LOG_CATEGORY_STATIC(LogMusicMachineMidi, Log, All);

// ---------------------------------------------------------------- the computer's synth

#if PLATFORM_MAC

PRAGMA_DISABLE_DEPRECATION_WARNINGS  // AUGraph is old but still the simplest way to reach the DLS synth

/** Apple's built-in General MIDI synth, one per MIDI port so every track keeps its own instrument. */
struct FMMMidiPlayer::FSynth
{
	struct FPortSynth { AUGraph Graph = nullptr; AudioUnit Unit = nullptr; };
	TArray<FPortSynth> Ports;

	bool Open(int32 Count)
	{
		for (int32 i = 0; i < Count; ++i)
		{
			FPortSynth Port;
			const OSStatus Err = OpenPort(Port);
			if (Err != noErr)
			{
				UE_LOG(LogMusicMachineMidi, Warning, TEXT("Apple's synth did not open for port %d (error %d)"), i, (int32)Err);
				if (Port.Graph) DisposeAUGraph(Port.Graph);
				break;  // the ports that did open play everything
			}
			Ports.Add(Port);
		}
		return Ports.Num() > 0;
	}

	~FSynth()
	{
		for (FPortSynth& Port : Ports)
		{
			AUGraphStop(Port.Graph);
			DisposeAUGraph(Port.Graph);
		}
	}

	void Send(uint8 Port, uint8 Status, uint8 Data1, uint8 Data2)
	{
		MusicDeviceMIDIEvent(Ports[FMath::Min<int32>(Port, Ports.Num() - 1)].Unit, Status, Data1, Data2, 0);
	}

private:
	static OSStatus OpenPort(FPortSynth& Port)
	{
		AudioComponentDescription SynthType = {};
		SynthType.componentType = kAudioUnitType_MusicDevice;
		SynthType.componentSubType = kAudioUnitSubType_DLSSynth;
		SynthType.componentManufacturer = kAudioUnitManufacturer_Apple;
		AudioComponentDescription OutputType = {};
		OutputType.componentType = kAudioUnitType_Output;
		OutputType.componentSubType = kAudioUnitSubType_DefaultOutput;
		OutputType.componentManufacturer = kAudioUnitManufacturer_Apple;

		AUNode SynthNode = 0, OutputNode = 0;
		OSStatus Err = NewAUGraph(&Port.Graph);
		if (Err == noErr) Err = AUGraphAddNode(Port.Graph, &SynthType, &SynthNode);
		if (Err == noErr) Err = AUGraphAddNode(Port.Graph, &OutputType, &OutputNode);
		if (Err == noErr) Err = AUGraphOpen(Port.Graph);
		if (Err == noErr) Err = AUGraphConnectNodeInput(Port.Graph, SynthNode, 0, OutputNode, 0);
		if (Err == noErr) Err = AUGraphNodeInfo(Port.Graph, SynthNode, nullptr, &Port.Unit);
		if (Err == noErr) Err = AUGraphInitialize(Port.Graph);
		if (Err == noErr) Err = AUGraphStart(Port.Graph);
		return Err;
	}
};

PRAGMA_ENABLE_DEPRECATION_WARNINGS

#elif PLATFORM_WINDOWS

/**
 * Windows' built-in synth has a single port, so every track shares its 16 channels. It only sounds a few dozen notes at
 * once and drops the last channels first, so Setup/Song/clean_song.py puts the players' instruments on the first ones.
 */
struct FMMMidiPlayer::FSynth
{
	HMIDIOUT Out = nullptr;

	bool Open(int32 Count)
	{
		const MMRESULT Err = midiOutOpen(&Out, MIDI_MAPPER, 0, 0, CALLBACK_NULL);
		if (Err != MMSYSERR_NOERROR)
		{
			Out = nullptr;
			UE_LOG(LogMusicMachineMidi, Warning, TEXT("Windows' MIDI synth did not open (error %u)"), (uint32)Err);
		}
		return Out != nullptr;
	}

	~FSynth()
	{
		if (Out)
		{
			midiOutReset(Out);
			midiOutClose(Out);
		}
	}

	void Send(uint8 Port, uint8 Status, uint8 Data1, uint8 Data2)
	{
		midiOutShortMsg(Out, uint32(Status) | (uint32(Data1) << 8) | (uint32(Data2) << 16));
	}
};

#else

struct FMMMidiPlayer::FSynth
{
	bool Open(int32 Count) { return false; }
	void Send(uint8 Port, uint8 Status, uint8 Data1, uint8 Data2) {}
};

#endif

// ---------------------------------------------------------------- playing

FMMMidiPlayer::FMMMidiPlayer() = default;
FMMMidiPlayer::~FMMMidiPlayer() { Close(); }

bool FMMMidiPlayer::Open(const FString& Path)
{
	Close();
	if (!ReadFile(Path))
	{
		return false;
	}
	Synth = MakeUnique<FSynth>();
	if (!Synth->Open(NumPorts))
	{
		Synth.Reset();
		return false;
	}
	Rewind();
	return true;
}

void FMMMidiPlayer::Close()
{
	if (bPlaying) AllOff();
	bPlaying = false;
	bRewound = false;
	Synth.Reset();
	Events.Reset();
	NumSetup = 0;
}

void FMMMidiPlayer::Send(const FEvent& Event)
{
	Synth->Send(Event.Port, Event.Status, Event.Data1, Event.Data2);
}

void FMMMidiPlayer::AllOff()
{
	for (int32 Port = 0; Port < NumPorts; ++Port)
	{
		for (uint8 Channel = 0; Channel < 16; ++Channel)
		{
			Synth->Send(Port, 0xB0 | Channel, 64, 0);   // sustain pedal up
			Synth->Send(Port, 0xB0 | Channel, 123, 0);  // all notes off
			Synth->Send(Port, 0xB0 | Channel, 120, 0);  // all sound off
		}
	}
}

void FMMMidiPlayer::Rewind()
{
	AllOff();
	for (int32 i = 0; i < NumSetup; ++i) Send(Events[i]);
	bRewound = true;
}

void FMMMidiPlayer::PlayAt(double ZeroClock)
{
	if (!Synth) return;
	if (bPlaying || !bRewound) Rewind();
	bRewound = false;
	Zero = ZeroClock;
	// Starting in the middle (M key): send the instruments, volumes and bends that came before, without
	// the notes. A start that is only a moment late still plays the notes it just missed.
	const double Now = FPlatformTime::Seconds() - Zero;
	for (Next = NumSetup; Next < Events.Num() && Events[Next].Time < Now - 0.15; ++Next)
	{
		if (!Events[Next].IsNote()) Send(Events[Next]);
	}
	WorstLate = TotalLate = 0.0;
	NotesSent = 0;
	bPlaying = true;
	UE_LOG(LogMusicMachineMidi, Log, TEXT("Music playing from %.2f s"), FMath::Max(0.0, Now));
}

void FMMMidiPlayer::Stop()
{
	if (bPlaying && Synth)
	{
		UE_LOG(LogMusicMachineMidi, Log, TEXT("Music stopped at %.2f s: %d notes sent, %.1f ms late on average, %.1f ms at most"),
			FPlatformTime::Seconds() - Zero, NotesSent, TotalLate * 1000.0 / FMath::Max(1, NotesSent), WorstLate * 1000.0);
		Rewind();
	}
	bPlaying = false;
}

double FMMMidiPlayer::Update()
{
	if (!bPlaying) return -1.0;
	for (; Next < Events.Num(); ++Next)
	{
		const FEvent& Event = Events[Next];
		const double Wait = Event.Time - (FPlatformTime::Seconds() - Zero);
		if (Wait > 0.0) return Wait;
		Send(Event);
		if (Event.IsNote())
		{
			++NotesSent;
			WorstLate = FMath::Max(WorstLate, -Wait);
			TotalLate -= Wait;
		}
	}
	Stop();  // the end of the song
	return -1.0;
}

// ---------------------------------------------------------------- reading the file

bool FMMMidiPlayer::ReadFile(const FString& Path)
{
	TArray<uint8> D;
	if (!FFileHelper::LoadFileToArray(D, *Path) || D.Num() < 14 || FMemory::Memcmp(D.GetData(), "MThd", 4) != 0)
	{
		UE_LOG(LogMusicMachineMidi, Warning, TEXT("Not a MIDI file: %s"), *Path);
		return false;
	}
	auto BE16 = [&D](int32 P) { return (int32(D[P]) << 8) | int32(D[P + 1]); };
	auto BE32 = [&D](int32 P) { return (uint32(D[P]) << 24) | (uint32(D[P + 1]) << 16) | (uint32(D[P + 2]) << 8) | uint32(D[P + 3]); };
	// A variable-length number. Stops at End, so a damaged file can't read past its track.
	auto Vlq = [&D](int32& P, int32 End)
	{
		uint32 V = 0;
		while (P < End)
		{
			const uint8 B = D[P++];
			V = (V << 7) | (B & 0x7F);
			if (!(B & 0x80)) break;
		}
		return V;
	};

	const int32 Division = BE16(12);
	if (Division <= 0 || (Division & 0x8000))
	{
		UE_LOG(LogMusicMachineMidi, Warning, TEXT("MIDI file with a timing type that isn't supported: %s"), *Path);
		return false;
	}

	// Everything with its time in ticks first: the tempo changes can be in any track.
	struct FRaw { int64 Tick; FEvent Event; };
	struct FTempo { int64 Tick; double SecondsPerTick; };
	TArray<FRaw> Raw;
	TArray<FTempo> Tempos;
	NumPorts = 1;

	int64 Pos = 8 + (int64)BE32(4);
	while (Pos + 8 <= D.Num())
	{
		const int64 TrackEnd = Pos + 8 + (int64)BE32((int32)Pos + 4);
		const int32 End = (int32)FMath::Min<int64>(TrackEnd, D.Num());
		if (FMemory::Memcmp(D.GetData() + Pos, "MTrk", 4) == 0)
		{
			int32 P = (int32)Pos + 8;
			int64 Tick = 0;
			uint8 Status = 0, Port = 0;
			while (P < End)
			{
				Tick += Vlq(P, End);
				if (P >= End) break;
				const uint8 B = D[P];
				if (B == 0xFF || B == 0xF0 || B == 0xF7)  // meta or system exclusive: a length, then data
				{
					const uint8 Type = (B == 0xFF && P + 1 < End) ? D[P + 1] : 0;
					P += (B == 0xFF) ? 2 : 1;
					const int64 Len = Vlq(P, End);
					if (P + Len > End) break;
					if (B == 0xFF && Type == 0x51 && Len == 3)
					{
						const int32 Micros = (int32(D[P]) << 16) | (int32(D[P + 1]) << 8) | int32(D[P + 2]);
						Tempos.Add({ Tick, Micros / 1000000.0 / Division });
					}
					else if (B == 0xFF && Type == 0x21 && Len == 1)
					{
						Port = FMath::Min<uint8>(D[P], 15);
						NumPorts = FMath::Max<int32>(NumPorts, Port + 1);
					}
					P += (int32)Len;
					continue;
				}
				if (B & 0x80) { Status = B; ++P; }
				const uint8 Type = Status & 0xF0;
				const int32 Bytes = (Type == 0xC0 || Type == 0xD0) ? 1 : 2;
				if (Type < 0x80 || Type == 0xF0 || P + Bytes > End) break;  // damaged track
				FRaw& R = Raw.AddDefaulted_GetRef();
				R.Tick = Tick;
				R.Event.Port = Port;
				R.Event.Status = Status;
				R.Event.Data1 = D[P] & 0x7F;
				R.Event.Data2 = Bytes == 2 ? (D[P + 1] & 0x7F) : 0;
				P += Bytes;
			}
		}
		Pos = TrackEnd;
	}

	// Stable: events at the same moment stay in track order (the instrument comes before its first note).
	// At the very start, all the setup comes before the notes.
	Raw.StableSort([](const FRaw& A, const FRaw& B)
	{
		if (A.Tick != B.Tick) return A.Tick < B.Tick;
		return A.Tick == 0 && !A.Event.IsNote() && B.Event.IsNote();
	});
	NumSetup = 0;
	while (NumSetup < Raw.Num() && Raw[NumSetup].Tick == 0 && !Raw[NumSetup].Event.IsNote()) ++NumSetup;
	Tempos.StableSort([](const FTempo& A, const FTempo& B) { return A.Tick < B.Tick; });

	double SecondsPerTick = 0.5 / Division;  // 120 BPM until the first tempo
	double Time = 0.0;
	int64 LastTick = 0;
	int32 NextTempo = 0, Notes = 0;
	Events.Reset(Raw.Num());
	for (FRaw& R : Raw)
	{
		for (; NextTempo < Tempos.Num() && Tempos[NextTempo].Tick <= R.Tick; ++NextTempo)
		{
			Time += (Tempos[NextTempo].Tick - LastTick) * SecondsPerTick;
			LastTick = Tempos[NextTempo].Tick;
			SecondsPerTick = Tempos[NextTempo].SecondsPerTick;
		}
		Time += (R.Tick - LastTick) * SecondsPerTick;
		LastTick = R.Tick;
		R.Event.Time = Time;
		if ((R.Event.Status & 0xF0) == 0x90 && R.Event.Data2 > 0) ++Notes;
		Events.Add(R.Event);
	}
	UE_LOG(LogMusicMachineMidi, Log, TEXT("%s: %d notes, %d events, %d ports, %.1f s"),
		*FPaths::GetCleanFilename(Path), Notes, Events.Num(), NumPorts, Time);
	return Notes > 0;
}
