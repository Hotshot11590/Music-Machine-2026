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
	InputComponent->BindKey(EKeys::I, IE_Pressed, this, &AMusicMachinePlayerController::ToggleInfo);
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

	if (UMusicMachineSubsystem::HasPractice())
	{
		InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &AMusicMachinePlayerController::NextPractice);
		const FKey Keys[] = { EKeys::A, EKeys::S, EKeys::D, EKeys::F, EKeys::G, EKeys::H, EKeys::J };
		static_assert(UE_ARRAY_COUNT(Keys) == UE_ARRAY_COUNT(KeyLane));
		for (int32 i = 0; i < UE_ARRAY_COUNT(Keys); ++i)
		{
			for (EInputEvent Event : { IE_Pressed, IE_Released })
			{
				FInputKeyBinding Binding(FInputChord(Keys[i]), Event);
				Binding.KeyDelegate.GetDelegateForManualSet().BindWeakLambda(this, [this, i, Event]()
				{
					PracticeKey(i, Event == IE_Pressed);
				});
				InputComponent->KeyBindings.Add(Binding);
			}
		}
	}
}

// Tab goes through the instruments, then turns practice off.
void AMusicMachinePlayerController::NextPractice()
{
	UMusicMachineSubsystem* MM = GetWorld()->GetSubsystem<UMusicMachineSubsystem>();
	if (!MM) return;
	const int32 Next = MM->GetPracticeColumn() + 1;
	MM->SetPracticeColumn(Next < UMusicMachineSettings::Get()->Instruments.Num() ? Next : INDEX_NONE);
	for (int32& Lane : KeyLane) Lane = -1;
	Frets = 0;
}

void AMusicMachinePlayerController::PracticeKey(int32 Key, bool bPressed)
{
	UMusicMachineSubsystem* MM = GetWorld()->GetSubsystem<UMusicMachineSubsystem>();
	const TArray<FMMInstrumentConfig>& Instruments = UMusicMachineSettings::Get()->Instruments;
	if (!MM || !Instruments.IsValidIndex(MM->GetPracticeColumn())) return;
	const FMMInstrumentConfig& Cfg = Instruments[MM->GetPracticeColumn()];

	int32 Lane = Key;
	if (Cfg.ButtonBits > 0)
	{
		// Bass: hold the frets (A S D), then strum with the last key (J).
		const bool bStrum = Key == UE_ARRAY_COUNT(KeyLane) - 1;
		if (!bStrum)
		{
			if (Key < Cfg.ButtonBits) Frets = bPressed ? (Frets | (1 << Key)) : (Frets & ~(1 << Key));
			return;
		}
		Lane = Frets;
	}
	else if (Key >= Cfg.NumLanes())
	{
		return;
	}

	if (bPressed)
	{
		KeyLane[Key] = Lane;
		MM->RegisterHit(Cfg.Id, Lane, -1, 1.f, TEXT("keyboard"));
	}
	else if (KeyLane[Key] >= 0)
	{
		MM->RegisterRelease(Cfg.Id, KeyLane[Key]);
		KeyLane[Key] = -1;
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

void AMusicMachinePlayerController::ToggleInfo()
{
	if (AMusicMachineHUD* HUD = GetHUD<AMusicMachineHUD>()) HUD->bShowInfo = !HUD->bShowInfo;
}

void AMusicMachinePlayerController::FakeHit(int32 Column, bool bPressed)
{
	UMusicMachineSubsystem* MM = GetWorld()->GetSubsystem<UMusicMachineSubsystem>();
	const TArray<FMMInstrumentConfig>& Instruments = UMusicMachineSettings::Get()->Instruments;
	if (!MM || !Instruments.IsValidIndex(Column)) return;
	if (bPressed) MM->RegisterHit(Instruments[Column].Id, 0, -1, 1.f, TEXT("keyboard"));
	else MM->RegisterRelease(Instruments[Column].Id, 0);
}
