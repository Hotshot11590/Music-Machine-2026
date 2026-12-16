#include "MusicMachineSettings.h"

namespace
{
	FMMInstrumentConfig MakeInstrument(const TCHAR* Id, const TCHAR* Label, const TCHAR* MidiTrack, const FLinearColor& Color)
	{
		FMMInstrumentConfig C;
		C.Id = FName(Id);
		C.Label = Label;
		C.MidiTrack = MidiTrack;
		C.Color = Color;
		return C;
	}

	FMMLane Lane(const TCHAR* Name, TArray<int32> Notes)
	{
		FMMLane L;
		L.Name = Name;
		L.Notes = MoveTemp(Notes);
		return L;
	}
}

UMusicMachineSettings::UMusicMachineSettings()
{
	// Ids match OSC_GUIDE.md in the class repo. MIDI track names are from the Rainbow Road
	// (Mario Kart World) full arrangement in Content/MusicFiles/song.mid.
	// Each instrument's lanes are its real inputs, in the order of the lane number its board sends
	// (see MusicMachine_Boards/README.md in the class repo).

	// Drums (Briggans): 4 touch pads. Kick and snare have no pad, so they're left out.
	FMMInstrumentConfig Drums = MakeInstrument(TEXT("drums"), TEXT("Drums"), TEXT("Drum Kit"), FLinearColor(1.00f, 0.36f, 0.48f));
	Drums.LaneMatch = EMMLaneMatch::Exact;
	Drums.Lanes = { Lane(TEXT("Crash"), { 49, 57, 55, 52 }), Lane(TEXT("Hat"), { 46, 42, 44 }),
		Lane(TEXT("Hi Tom"), { 50, 48, 47 }), Lane(TEXT("Lo Tom"), { 45, 43, 41 }) };
	Drums.bAllowTogether = true;

	// Bass (Cantrell): 3 chord buttons + a strum stick. The lane it sends is the held buttons as bits;
	// each combination plays one root note.
	FMMInstrumentConfig Bass = MakeInstrument(TEXT("bass"), TEXT("Bass"), TEXT("Electric Bass"), FLinearColor(1.00f, 0.62f, 0.25f));
	Bass.LaneMatch = EMMLaneMatch::NearestNoteName;
	Bass.ButtonBits = 3;
	Bass.bRightLaneOnly = true;  // the right frets have to be held. Harder still: Bass.MinGapMs = 180 adds the fast runs
	Bass.Lanes = { Lane(TEXT("E"), { 28 }), Lane(TEXT("G"), { 31 }), Lane(TEXT("A"), { 33 }), Lane(TEXT("C"), { 36 }),
		Lane(TEXT("B"), { 35 }), Lane(TEXT("F#"), { 30 }), Lane(TEXT("D"), { 38 }), Lane(TEXT("E"), { 40 }) };

	// Glock (Fune): three moles with a light sensor each. Low, middle and high glockenspiel notes.
	FMMInstrumentConfig Glock = MakeInstrument(TEXT("glock"), TEXT("GLOCK"), TEXT("Glockenspiel"), FLinearColor(1.00f, 0.89f, 0.36f));
	Glock.Lanes = { Lane(TEXT("Mole 1"), { 0 }), Lane(TEXT("Mole 2"), { 98 }), Lane(TEXT("Mole 3"), { 103 }) };
	Glock.bChordTopNote = true;

	// Theremin: one button, pitch from the hand.
	FMMInstrumentConfig Theremin = MakeInstrument(TEXT("theremin"), TEXT("Theremin"), TEXT("Ondes Martenot"), FLinearColor(0.36f, 0.88f, 0.54f));
	Theremin.bChordTopNote = true;
	Theremin.Player = TEXT("Ian Pagel");

	// Piano (Groves): 7 chord buttons, each named by its chord.
	FMMInstrumentConfig Piano = MakeInstrument(TEXT("piano"), TEXT("Piano"), TEXT("Grand Piano"), FLinearColor(0.36f, 0.78f, 1.00f));
	Piano.LaneMatch = EMMLaneMatch::NearestNoteName;
	Piano.Lanes = { Lane(TEXT("D"), { 62 }), Lane(TEXT("E"), { 64 }), Lane(TEXT("F#"), { 66 }), Lane(TEXT("G"), { 67 }),
		Lane(TEXT("A"), { 57 }), Lane(TEXT("B"), { 59 }), Lane(TEXT("C#"), { 61 }) };

	// Viola (Lin): 3 buttons for the low, middle and high notes of the part.
	FMMInstrumentConfig Viola = MakeInstrument(TEXT("viola"), TEXT("Viola"), TEXT("Violas"), FLinearColor(0.55f, 0.45f, 1.00f));
	Viola.Lanes = { Lane(TEXT("Low"), { 0 }), Lane(TEXT("Mid"), { 60 }), Lane(TEXT("High"), { 66 }) };
	Viola.bChordTopNote = true;

	// Violin (Salazar): 4 string buttons. A note goes on the string it would be played on.
	FMMInstrumentConfig Violin = MakeInstrument(TEXT("violin"), TEXT("Violin"), TEXT("Violins"), FLinearColor(0.85f, 0.45f, 1.00f));
	Violin.Lanes = { Lane(TEXT("G"), { 0 }), Lane(TEXT("D"), { 62 }), Lane(TEXT("A"), { 69 }), Lane(TEXT("E"), { 76 }) };
	Violin.bChordTopNote = true;

	// Shaker (McKenzie): shake = lane 0, shake while holding the button = lane 1.
	FMMInstrumentConfig Shaker = MakeInstrument(TEXT("shaker"), TEXT("Shaker"), TEXT("Shaker"), FLinearColor(1.00f, 0.55f, 0.80f));
	Shaker.LaneMatch = EMMLaneMatch::Exact;
	Shaker.Lanes = { Lane(TEXT("Shake"), { 54 }), Lane(TEXT("Hold"), { 82 }) };

	// Guitar: 3 lanes along the touch strip, for the low, middle and high notes of the part.
	// The classical part plays through the song; the electric one only comes in after 4:00.
	FMMInstrumentConfig Guitar = MakeInstrument(TEXT("player9"), TEXT("Guitar"), TEXT("Classical Guitar"), FLinearColor(0.60f, 0.95f, 0.95f));
	Guitar.Lanes = { Lane(TEXT("Low"), { 0 }), Lane(TEXT("Mid"), { 63 }), Lane(TEXT("High"), { 69 }) };
	Guitar.bChordTopNote = true;

	Instruments = { Drums, Bass, Glock, Theremin, Piano, Viola, Violin, Shaker, Guitar };
}
