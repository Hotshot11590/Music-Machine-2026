#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "Engine/EngineTypes.h"
#include "Fonts/SlateFontInfo.h"
#include "MusicMachineHUD.generated.h"

class UMusicMachineSubsystem;
class UTexture2D;
class UFont;

/**
 * The Music Machine screen, in the style of rhythm games: a perspective note highway with one lane
 * per instrument, glowing gems, strikers and hit flames,
 * streak call-outs and a results screen. Each instrument column is split into its real inputs. Everything is drawn in code (no assets needed); textures are generated at startup.
 */
UCLASS()
class MUSICMACHINE_API AMusicMachineHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void DrawHUD() override;

	/** Show the MIDI track list (T key). */
	bool bShowTracks = false;

	/** Show the address, the music and the keys, for setting up (I key). */
	bool bShowInfo = false;

private:
	enum class EAlign : uint8 { Left, Center, Right };

	// Highway projection: depth D is 0 at the strike line and 1 at the far end (LookaheadSeconds away).
	// Each instrument is a column; a column is split into the instrument's lanes (pads, buttons, strings).
	struct FHighway
	{
		float Cx = 0, StrikeY = 0, HorizonY = 0, BaseW = 0, K = 3.f, MinD = -0.085f;
		/** Column edges across the highway, 0 to 1 (Columns + 1 values). */
		TArray<float> Edges;
		/** Lanes drawn in each column. */
		TArray<int32> SubLanes;
		int32 Columns() const { return SubLanes.Num(); }
		float Scale(float D) const { return 1.f / (1.f + K * D); }
		float Y(float D) const { return HorizonY + (StrikeY - HorizonY) * Scale(D); }
		float Width(float D) const { return BaseW * Scale(D); }
		/** X of a point across the highway: U = 0 left edge, 1 right edge. */
		float X(float D, float U) const { return Cx + (U - 0.5f) * Width(D); }
		/** U of a point inside column C: F = 0 its left edge, 1 its right edge. */
		/** Gap between instruments, as a fraction of the highway width. */
		float Gap = 0.f;
		float ColU(int32 C, float F) const { return FMath::Lerp(Edges[C] + Gap * 0.5f, Edges[C + 1] - Gap * 0.5f, F); }
		float ColW(float D, int32 C) const { return Width(D) * (Edges[C + 1] - Edges[C] - Gap); }
		float ColX(float D, int32 C) const { return X(D, ColU(C, 0.5f)); }
		float SubW(float D, int32 C) const { return ColW(D, C) / SubLanes[C]; }
		float SubX(float D, int32 C, int32 Sub) const { return X(D, ColU(C, (Sub + 0.5f) / SubLanes[C])); }
	};

	// Layers
	void DrawBackground(float W, float H, double Now, float BeatPulse);
	void DrawHighway(UMusicMachineSubsystem& MM, const FHighway& Hw, double T, double Now, float BeatPulse);
	void DrawNotes(UMusicMachineSubsystem& MM, const FHighway& Hw, double T, double Now);
	void DrawStrikers(UMusicMachineSubsystem& MM, const FHighway& Hw, double Now);
	void DrawBandList(UMusicMachineSubsystem& MM, float X, float Y, float W, double Now);
	void DrawTopBar(UMusicMachineSubsystem& MM, float W, double Now, float Song);
	void DrawInfo(UMusicMachineSubsystem& MM, double Now);
	void DrawToast(UMusicMachineSubsystem& MM, float Cx, double Now);
	void DrawOverlay(UMusicMachineSubsystem& MM, float Cx, float W, float H, double Now);
	void DrawResults(UMusicMachineSubsystem& MM, float W, float H, double Now);
	/** Title screen: the three steps to connect, and how many are connected. */
	void DrawConnectHelp(UMusicMachineSubsystem& MM, float Cx, float PY, double Now);
	double FirstDrawTime = -1.0;
	void DrawTrackList(UMusicMachineSubsystem& MM, float W, float H);
	void UpdatePopups(UMusicMachineSubsystem& MM, double Now);

	// Primitives. Colors are written as screen (sRGB) colors; positions and sizes are for a screen
	// 900 high and multiplied by Ui to fit the real one.
	float Ui = 1.f;
	void Quad(const FVector2D& TL, const FVector2D& TR, const FVector2D& BR, const FVector2D& BL,
		const FLinearColor& Top, const FLinearColor& Bottom, bool bAdditive = false);
	void Rect(float X, float Y, float W, float H, const FLinearColor& Color, bool bAdditive = false);
	void FlushShapes();
	void Tile(UTexture2D* Tex, const FVector2D& Center, const FVector2D& Size, const FLinearColor& Color, bool bAdditive = false);
	void Text(const FString& Str, float X, float Y, float Size, const FLinearColor& Color, EAlign Align = EAlign::Left,
		bool bBold = true, float Outline = 0.f, float Shadow = 2.f);
	FVector2D Measure(const FString& Str, float Size, bool bBold, float Outline = 0.f) const;
	/** The biggest text size, from Size down to MinSize, that fits in MaxWidth. */
	float FitText(const FString& Str, float Size, float MinSize, float MaxWidth, bool bBold) const;
	FSlateFontInfo Font(float Size, bool bBold, float Outline) const;

	UTexture2D* MakeTexture(int32 W, int32 H, TFunctionRef<FLinearColor(float U, float V)> Pixel, const TCHAR* Name);

	UPROPERTY() TObjectPtr<UFont> RobotoFont;
	UPROPERTY() TObjectPtr<UTexture2D> GlowTex;
	UPROPERTY() TObjectPtr<UTexture2D> GemTex;
	UPROPERTY() TObjectPtr<UTexture2D> RingTex;
	UPROPERTY() TObjectPtr<UTexture2D> DiscTex;

	TArray<FCanvasUVTri> AlphaTris;
	TArray<FCanvasUVTri> AddTris;

	struct FBgStar { FVector2D Pos; float Size; float Phase; float Speed; };
	TArray<FBgStar> BgStars;

	struct FPopup { FString Text; FLinearColor Color; double Start; };
	TArray<FPopup> Popups;
	TArray<int32> PrevCombo;

	double LastDraw = 0.0;
	/** 0 = start screen layout, 1 = song layout (highway in the middle, no band list). */
	float SongView = 0.f;
	/** Per column: 1 = full color, 0 = dim because nobody is on it during a song. */
	TArray<float> Lit;
	FString Toast;
	double ToastTime = -1e9;
	float ToastLook = -1.f;
	bool bToastMusic = true;

	FString LocalIp;
	bool bLocalIpIsHotspot = false;
	double NextIpCheck = 0.0;
	/** The address shown in the setup info (I key): the Mobile hotspot's (192.168.137.1) when it's on, else the main one. */
	void UpdateLocalIp();
};
