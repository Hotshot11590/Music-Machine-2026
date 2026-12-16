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
	void SlowerNotes();
	void FasterNotes();
	void ToggleMusic();
	void FakeHit(int32 Column, bool bPressed);
};

/** No pawn, no level needed: just the HUD and the controls. Set as the project's default game mode. */
UCLASS()
class MUSICMACHINE_API AMusicMachineGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AMusicMachineGameMode();
};
