#pragma once

#include "CoreMinimal.h"

/**
 * Plays a MIDI file by sending its notes, one by one and on time, to the computer's built-in synth.
 * This is how the song plays on a Mac (Apple's DLS synth). Windows uses MCI instead, but starting the
 * game with -mmmidiplayer makes Windows use this too, which is how it gets tested without a Mac.
 *
 * Not thread safe: everything is called from the music thread (FMMMusicPlayer).
 */
class FMMMidiPlayer
{
public:
	FMMMidiPlayer();
	~FMMMidiPlayer();

	/** Reads the file and gets the synth ready. */
	bool Open(const FString& Path);
	void Close();

	/** Starts (or jumps) so that music time 0 is at ZeroClock, an FPlatformTime::Seconds() value. */
	void PlayAt(double ZeroClock);
	void Stop();

	/** Sends everything that is due. Returns the seconds until the next note, or a negative number when nothing is playing. */
	double Update();

private:
	struct FEvent
	{
		double Time = 0.0;  // seconds
		uint8 Port = 0;     // each port has its own 16 channels
		uint8 Status = 0, Data1 = 0, Data2 = 0;

		bool IsNote() const { return (Status & 0xF0) == 0x80 || (Status & 0xF0) == 0x90; }
	};

	bool ReadFile(const FString& Path);
	void Send(const FEvent& Event);
	/** Silences every channel. */
	void AllOff();
	/**
	 * Silences everything and sets the instruments and volumes up for the start of the song. That is
	 * hundreds of messages, so it's done ahead of time: the first notes would wait for them.
	 */
	void Rewind();

	TArray<FEvent> Events;  // sorted by time; the first NumSetup are the setup at time 0
	int32 NumSetup = 0;
	bool bRewound = false;  // the synth is set up for the start
	int32 NumPorts = 1;
	int32 Next = 0;         // first event not sent yet
	double Zero = 0.0;      // clock time of music time 0
	bool bPlaying = false;

	// How late the notes went out, for the log
	double WorstLate = 0.0, TotalLate = 0.0;
	int32 NotesSent = 0;

	/** The computer's synth (different on each platform). */
	struct FSynth;
	TUniquePtr<FSynth> Synth;
};
