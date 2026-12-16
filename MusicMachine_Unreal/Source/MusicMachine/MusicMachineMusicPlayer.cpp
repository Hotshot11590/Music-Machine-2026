#include "MusicMachineMusicPlayer.h"
#include "MusicMachineMidiPlayer.h"

#include "HAL/RunnableThread.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <mmsystem.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogMusicMachineMusic, Log, All);

namespace
{
	// Sends a command to Windows' media player (MCI). Returns true on success.
	bool SendMci(const FString& Command)
	{
#if PLATFORM_WINDOWS
		const MCIERROR Err = mciSendStringW(*Command, nullptr, 0, nullptr);
		if (Err != 0)
		{
			WCHAR Msg[256] = {};
			mciGetErrorStringW(Err, Msg, 256);
			UE_LOG(LogMusicMachineMusic, Warning, TEXT("MCI '%s' failed: %s"), *Command, Msg);
			return false;
		}
		return true;
#else
		return false;
#endif
	}

	std::atomic<int32> AliasCounter{ 0 };
}

FMMMusicPlayer::FMMMusicPlayer()
{
#if PLATFORM_WINDOWS
	// Windows' media player (MCI) leaves out notes of busy songs. -mmmci goes back to it.
	const bool bUseMidiPlayer = !FParse::Param(FCommandLine::Get(), TEXT("mmmci"));
#else
	const bool bUseMidiPlayer = true;
#endif
	if (bUseMidiPlayer) MidiPlayer = MakeUnique<FMMMidiPlayer>();

	Wake = FPlatformProcess::GetSynchEventFromPool(false);
	Thread = FRunnableThread::Create(this, TEXT("MusicMachineMusic"), 0, MidiPlayer ? TPri_Highest : TPri_Normal);
}

FMMMusicPlayer::~FMMMusicPlayer()
{
	bQuit = true;
	if (Wake) Wake->Trigger();
	if (Thread)
	{
		Thread->WaitForCompletion();
		delete Thread;
		Thread = nullptr;
	}
	if (Wake)
	{
		FPlatformProcess::ReturnSynchEventToPool(Wake);
		Wake = nullptr;
	}
}

void FMMMusicPlayer::Enqueue(TFunction<void()>&& Command)
{
	Commands.Enqueue(MoveTemp(Command));
	if (Wake) Wake->Trigger();
}

void FMMMusicPlayer::Open(const FString& Path)
{
	const int32 Gen = ++RequestedGen;
	Enqueue([this, Path, Gen]()
	{
		CloseNow();
		if (Path.IsEmpty() || Gen != RequestedGen.load())
		{
			return;  // closed, or a newer file was asked for already: skip the slow open
		}
		const double Start = FPlatformTime::Seconds();
		if (MidiPlayer)
		{
			if (MidiPlayer->Open(Path))
			{
				bOpen = true;
				ReadyGen = Gen;
				UE_LOG(LogMusicMachineMusic, Log, TEXT("Music ready: %s (%.1f s to open)"), *FPaths::GetCleanFilename(Path), FPlatformTime::Seconds() - Start);
				return;
			}
			FailedGen = Gen;
			UE_LOG(LogMusicMachineMusic, Warning, TEXT("Music unavailable: %s"), *Path);
			return;
		}
		FString WinPath = Path;
		FPaths::MakePlatformFilename(WinPath);
		Alias = FString::Printf(TEXT("mmsong%d"), ++AliasCounter);
		if (SendMci(FString::Printf(TEXT("open \"%s\" type sequencer alias %s"), *WinPath, *Alias)))
		{
			bOpen = true;
			if (SendMci(FString::Printf(TEXT("set %s time format milliseconds"), *Alias)))
			{
				ReadyGen = Gen;
				UE_LOG(LogMusicMachineMusic, Log, TEXT("Music ready: %s (%.1f s to open)"), *FPaths::GetCleanFilename(Path), FPlatformTime::Seconds() - Start);
				return;
			}
		}
		FailedGen = Gen;
		UE_LOG(LogMusicMachineMusic, Warning, TEXT("Music unavailable: %s"), *Path);
	});
}

void FMMMusicPlayer::PlayAt(double ZeroClock)
{
	Enqueue([this, ZeroClock]()
	{
		if (!bOpen) return;
		if (MidiPlayer)
		{
			MidiPlayer->PlayAt(ZeroClock);
			return;
		}
		const int32 Ms = FMath::Max(0, FMath::RoundToInt((FPlatformTime::Seconds() - ZeroClock) * 1000.0));
		SendMci(FString::Printf(TEXT("play %s from %d"), *Alias, Ms));
	});
}

void FMMMusicPlayer::StopPlaying()
{
	Enqueue([this]()
	{
		if (!bOpen) return;
		if (MidiPlayer) MidiPlayer->Stop();
		else SendMci(FString::Printf(TEXT("stop %s"), *Alias));
	});
}

void FMMMusicPlayer::CloseNow()
{
	if (bOpen)
	{
		if (MidiPlayer) MidiPlayer->Close();
		else SendMci(FString::Printf(TEXT("close %s"), *Alias));
	}
	bOpen = false;
	ReadyGen = 0;
}

uint32 FMMMusicPlayer::Run()
{
	while (!bQuit)
	{
		TFunction<void()> Command;
		while (!bQuit && Commands.Dequeue(Command))
		{
			Command();
		}
		// Sleep until the next note is due or a command comes in.
		const double NextNote = MidiPlayer ? MidiPlayer->Update() : -1.0;
		if (!bQuit) Wake->Wait(NextNote < 0.0 ? 250 : (uint32)FMath::Clamp(FMath::CeilToInt(NextNote * 1000.0), 1, 250));
	}
	CloseNow();
	return 0;
}
