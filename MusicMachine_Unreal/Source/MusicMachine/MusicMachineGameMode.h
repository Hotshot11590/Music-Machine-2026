#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "MusicMachineGameMode.generated.h"

/** Keyboard controls for whoever runs the Music Machine. */
UCLASS()
class MUSICMACHINE_API AMusicMachinePlayerController : public APlayerController
{
	GENERATED_BODY()

protected:
	virtual void SetupInputComponent() override;

private:
	void ToggleSong();
	void RestartSong();
	void ToggleTracks();
	void ToggleInfo();
	void SlowerNotes();
	void FasterNotes();
	void ToggleMusic();
	void FakeHit(int32 Column, bool bPressed);

	// Keyboard practice (see UMusicMachineSubsystem::HasPractice)
	void NextPractice();
	void PracticeKey(int32 Key, bool bPressed);
	int32 KeyLane[7] = { -1, -1, -1, -1, -1, -1, -1 };  // the lane each held key is playing, or -1
	int32 Frets = 0;                                     // bass: the fret keys held down
};

/** No pawn, no level needed: just the HUD and the controls. Set as the project's default game mode. */
UCLASS()
class MUSICMACHINE_API AMusicMachineGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AMusicMachineGameMode();
};
