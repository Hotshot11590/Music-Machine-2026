#include "MusicMachineGameMode.h"

#include "MusicMachineHUD.h"
#include "MusicMachineSettings.h"
#include "MusicMachineSubsystem.h"
#include "Components/InputComponent.h"
#include "InputCoreTypes.h"

AMusicMachineGameMode::AMusicMachineGameMode()
{
	DefaultPawnClass = nullptr;
	HUDClass = AMusicMachineHUD::StaticClass();
	PlayerControllerClass = AMusicMachinePlayerController::StaticClass();
}

void AMusicMachinePlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	InputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &AMusicMachinePlayerController::ToggleSong);
	InputComponent->BindKey(EKeys::R, IE_Pressed, this, &AMusicMachinePlayerController::RestartSong);
	InputComponent->BindKey(EKeys::T, IE_Pressed, this, &AMusicMachinePlayerController::ToggleTracks);
	InputComponent->BindKey(EKeys::M, IE_Pressed, this, &AMusicMachinePlayerController::ToggleMusic);
	// Note speed: - slower, = faster (also the keypad - and +).
	InputComponent->BindKey(EKeys::Hyphen, IE_Pressed, this, &AMusicMachinePlayerController::SlowerNotes);
	InputComponent->BindKey(EKeys::Subtract, IE_Pressed, this, &AMusicMachinePlayerController::SlowerNotes);
	InputComponent->BindKey(EKeys::Equals, IE_Pressed, this, &AMusicMachinePlayerController::FasterNotes);
	InputComponent->BindKey(EKeys::Add, IE_Pressed, this, &AMusicMachinePlayerController::FasterNotes);

	const FKey Numbers[9] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five,
		EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
	for (int32 i = 0; i < 9; ++i)
	{
		for (EInputEvent Event : { IE_Pressed, IE_Released })
		{
			FInputKeyBinding Binding(FInputChord(Numbers[i]), Event);
			Binding.KeyDelegate.GetDelegateForManualSet().BindWeakLambda(this, [this, i, Event]()
			{
				FakeHit(i, Event == IE_Pressed);
			});
			InputComponent->KeyBindings.Add(Binding);
		}
	}
}

void AMusicMachinePlayerController::ToggleSong()
{
	if (UMusicMachineSubsystem* MM = GetWorld()->GetSubsystem<UMusicMachineSubsystem>()) MM->ToggleSong();
}

void AMusicMachinePlayerController::RestartSong()
{
	if (UMusicMachineSubsystem* MM = GetWorld()->GetSubsystem<UMusicMachineSubsystem>()) MM->StartSong();
}

void AMusicMachinePlayerController::ToggleMusic()
{
	if (UMusicMachineSubsystem* MM = GetWorld()->GetSubsystem<UMusicMachineSubsystem>()) MM->ToggleMusic();
}

void AMusicMachinePlayerController::SlowerNotes()
{
	if (UMusicMachineSubsystem* MM = GetWorld()->GetSubsystem<UMusicMachineSubsystem>()) MM->AdjustLookahead(1.25f);
}

void AMusicMachinePlayerController::FasterNotes()
{
	if (UMusicMachineSubsystem* MM = GetWorld()->GetSubsystem<UMusicMachineSubsystem>()) MM->AdjustLookahead(0.8f);
}

void AMusicMachinePlayerController::ToggleTracks()
{
	if (AMusicMachineHUD* HUD = GetHUD<AMusicMachineHUD>()) HUD->bShowTracks = !HUD->bShowTracks;
}

void AMusicMachinePlayerController::FakeHit(int32 Column, bool bPressed)
{
	UMusicMachineSubsystem* MM = GetWorld()->GetSubsystem<UMusicMachineSubsystem>();
	const TArray<FMMInstrumentConfig>& Instruments = UMusicMachineSettings::Get()->Instruments;
	if (!MM || !Instruments.IsValidIndex(Column)) return;
	if (bPressed) MM->RegisterHit(Instruments[Column].Id, 0, -1, 1.f, TEXT("keyboard"));
	else MM->RegisterRelease(Instruments[Column].Id, 0);
}
