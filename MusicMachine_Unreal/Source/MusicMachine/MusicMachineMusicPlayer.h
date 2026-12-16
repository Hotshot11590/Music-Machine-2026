#pragma once

#include "CoreMinimal.h"
#include "HAL/Runnable.h"
#include "Containers/Queue.h"
#include <atomic>

class FRunnableThread;
class FEvent;
class FMMMidiPlayer;

/**
 * Plays a MIDI file through the computer's built-in MIDI synth, on its own thread: opening a big MIDI
 * file takes Windows several seconds, and the game must not freeze while it does. Every call just
 * queues a command, so they are all instant.
 * Windows plays the file itself (MCI). On a Mac the game sends the notes (FMMMidiPlayer).
 */
class FMMMusicPlayer : public FRunnable
{
public:
	FMMMusicPlayer();
	virtual ~FMMMusicPlayer() override;

	/** Opens a MIDI file, closing the one before. An empty path just closes. */
	void Open(const FString& Path);
	/**
	 * Starts playing so that music time 0 lines up with ZeroClock (an FPlatformTime::Seconds() value).
	 * The position is worked out when the command actually runs, so it stays in sync even if a file
	 * was still opening.
	 */
	void PlayAt(double ZeroClock);
	void StopPlaying();

	/** The last file asked for is open and can play. */
	bool IsReady() const { const int32 Gen = RequestedGen.load(); return Gen != 0 && ReadyGen.load() == Gen; }
	/** The last file asked for is still being opened. */
	bool IsLoading() const { const int32 Gen = RequestedGen.load(); return Gen != 0 && ReadyGen.load() != Gen && FailedGen.load() != Gen; }

	// FRunnable
	virtual uint32 Run() override;

private:
	void Enqueue(TFunction<void()>&& Command);
	void CloseNow();  // music thread only

	TQueue<TFunction<void()>, EQueueMode::Mpsc> Commands;
	FEvent* Wake = nullptr;
	FRunnableThread* Thread = nullptr;
	std::atomic<bool> bQuit{ false };
	std::atomic<int32> RequestedGen{ 0 };  // which Open() is the latest
	std::atomic<int32> ReadyGen{ 0 };      // which Open() is open now
	std::atomic<int32> FailedGen{ 0 };     // which Open() failed

	// Music thread only
	TUniquePtr<FMMMidiPlayer> MidiPlayer;  // null: MCI plays the file
	FString Alias;
	bool bOpen = false;
};
