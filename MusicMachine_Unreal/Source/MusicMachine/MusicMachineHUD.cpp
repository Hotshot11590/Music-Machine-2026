#include "MusicMachineHUD.h"

#include "MusicMachineSubsystem.h"
#include "MusicMachineSettings.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "Engine/Font.h"
#include "RenderUtils.h"
#include "Styling/CoreStyle.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "SocketSubsystem.h"
#include "IPAddress.h"
#include "HAL/PlatformTime.h"
#include "Algo/BinarySearch.h"

namespace
{
	// Screen (sRGB) palette
	const FLinearColor White(1, 1, 1);
	const FLinearColor TextCol(0.96f, 0.94f, 1.f);
	const FLinearColor Dim(0.62f, 0.58f, 0.75f);
	const FLinearColor Gold(1.f, 0.83f, 0.30f);
	const FLinearColor Online(0.36f, 0.95f, 0.55f);
	const FLinearColor PanelCol(0.06f, 0.04f, 0.13f, 0.72f);

	FLinearColor ToLinear(const FLinearColor& C)
	{
		FLinearColor Out(C.ToFColor(false));
		Out.A = C.A;
		return Out;
	}

	/** The engine adds additive shapes at full strength whatever their alpha, so fade the color itself. */
	FLinearColor ShapeColor(const FLinearColor& C, bool bAdditive)
	{
		const FLinearColor L = ToLinear(C);
		const float A = FMath::Clamp(L.A, 0.f, 1.f);
		return bAdditive ? FLinearColor(L.R * A, L.G * A, L.B * A, A) : L;
	}

	FLinearColor WithAlpha(FLinearColor C, float A) { C.A = A; return C; }

	FLinearColor Rainbow(float Hue, float Sat = 0.8f, float Val = 1.f)
	{
		FLinearColor C = FLinearColor(FMath::Frac(Hue) * 360.f, Sat, Val).HSVToLinearRGB();
		C.A = 1.f;
		return C;
	}

	float Hash(float A, float B) { return FMath::Frac(FMath::Sin(A * 12.9898f + B * 78.233f) * 43758.5453f); }

	FString FormatTime(double Seconds)
	{
		const int32 S = FMath::Max(0, FMath::FloorToInt(Seconds));
		return FString::Printf(TEXT("%d:%02d"), S / 60, S % 60);
	}

	FLinearColor JudgementColor(EMMJudgement J)
	{
		switch (J)
		{
		case EMMJudgement::Perfect: return Gold;
		case EMMJudgement::Good:    return FLinearColor(0.45f, 0.85f, 1.f);
		case EMMJudgement::Miss:    return FLinearColor(1.f, 0.30f, 0.38f);
		default:                    return White;
		}
	}

	const TCHAR* JudgementText(EMMJudgement J)
	{
		switch (J)
		{
		case EMMJudgement::Perfect: return TEXT("PERFECT");
		case EMMJudgement::Good:    return TEXT("GOOD");
		case EMMJudgement::Miss:    return TEXT("MISS");
		default:                    return TEXT("");
		}
	}

	FString NoteSpeedText(float Lookahead)
	{
		return Lookahead >= 5.5f ? TEXT("very slow") : Lookahead >= 3.5f ? TEXT("slow") : Lookahead >= 2.4f ? TEXT("normal") : TEXT("fast");
	}

	float Accuracy(const FMMInstrumentState& S)
	{
		const int32 Judged = S.Perfects + S.Goods + S.Misses;
		return Judged > 0 ? FMath::Max(S.Perfects + S.Goods - S.HoldLost, 0.f) / Judged : -1.f;  // long notes let go early count in part
	}
}

// ================================================================ setup

void AMusicMachineHUD::UpdateLocalIp()
{
	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (!Sockets) return;
	// When this computer shares the MusicMachine Wi-Fi itself, the boards and laptops on it reach it at
	// that network's address, so show that one. Windows' Mobile hotspot is always 192.168.137.1, and a
	// Mac's Internet Sharing 192.168.2.1.
	TArray<TSharedPtr<FInternetAddr>> Addresses;
	FString FirstIp4;
	if (Sockets->GetLocalAdapterAddresses(Addresses))
	{
		for (const TSharedPtr<FInternetAddr>& A : Addresses)
		{
			const FString Ip = A.IsValid() ? A->ToString(false) : FString();
#if PLATFORM_MAC
			const bool bShared = Ip == TEXT("192.168.2.1");
#else
			const bool bShared = Ip.StartsWith(TEXT("192.168.137."));
#endif
			if (bShared)
			{
				LocalIp = Ip;
				bLocalIpIsHotspot = true;
				return;
			}
			if (FirstIp4.IsEmpty() && Ip.Contains(TEXT(".")) && !Ip.Contains(TEXT(":")) && !Ip.StartsWith(TEXT("169.254.")))
			{
				FirstIp4 = Ip;
			}
		}
	}
	bLocalIpIsHotspot = false;
#if PLATFORM_MAC
	// A Mac lists its IPv6 addresses too, and the boards can't use those.
	if (!FirstIp4.IsEmpty())
	{
		LocalIp = FirstIp4;
		return;
	}
#endif
	bool bCanBindAll = false;
	const TSharedRef<FInternetAddr> Host = Sockets->GetLocalHostAddr(*GLog, bCanBindAll);
	LocalIp = Host->ToString(false);
}

void AMusicMachineHUD::BeginPlay()
{
	Super::BeginPlay();

	UpdateLocalIp();

	RobotoFont = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto"));

	// Soft round glow (premultiplied, works additive or translucent)
	GlowTex = MakeTexture(64, 64, [](float U, float V)
	{
		const float R = FVector2D(U - 0.5f, V - 0.5f).Size() * 2.f;
		const float A = FMath::Pow(FMath::Clamp(1.f - R, 0.f, 1.f), 2.2f);
		return FLinearColor(A, A, A, A);
	}, TEXT("MM_Glow"));

	// Solid disc with an anti-aliased edge
	DiscTex = MakeTexture(64, 64, [](float U, float V)
	{
		const float R = FVector2D(U - 0.5f, V - 0.5f).Size() * 2.f;
		return FLinearColor(1, 1, 1, FMath::Clamp((1.f - R) / 0.06f, 0.f, 1.f));
	}, TEXT("MM_Disc"));

	// Ring for the strikers, with a faint inner fill
	RingTex = MakeTexture(128, 128, [](float U, float V)
	{
		const float R = FVector2D(U - 0.5f, V - 0.5f).Size() * 2.f;
		const float Band = FMath::Clamp(1.f - FMath::Abs(R - 0.84f) / 0.10f, 0.f, 1.f);
		const float Fill = R < 0.74f ? 0.10f : 0.f;
		return FLinearColor(1, 1, 1, FMath::Max(FMath::SmoothStep(0.f, 1.f, Band), Fill));
	}, TEXT("MM_Ring"));

	// Gem: rounded bar, lit from the top, with a bright rim (grey, tinted per lane)
	GemTex = MakeTexture(128, 56, [](float U, float V)
	{
		const float W = 128, H = 56;
		const FVector2D P((U - 0.5f) * W, (V - 0.5f) * H);
		const float HalfW = W * 0.5f - 2, HalfH = H * 0.5f - 2, Radius = HalfH * 0.85f;
		const FVector2D Q(FMath::Abs(P.X) - (HalfW - Radius), FMath::Abs(P.Y) - (HalfH - Radius));
		const float Dist = FVector2D(FMath::Max(Q.X, 0.f), FMath::Max(Q.Y, 0.f)).Size() + FMath::Min(FMath::Max(Q.X, Q.Y), 0.f) - Radius;
		const float A = FMath::Clamp(0.5f - Dist, 0.f, 1.f);
		float L = FMath::Lerp(1.0f, 0.5f, V);
		if (V < 0.38f) L += 0.35f * (1.f - V / 0.38f);   // shine
		if (Dist > -3.5f) L = 1.25f;                      // rim
		L = FMath::Min(L, 1.f);
		return FLinearColor(L, L, L, A);
	}, TEXT("MM_Gem"));

	for (int32 i = 0; i < 160; ++i)
	{
		BgStars.Add({ FVector2D(Hash(i, 1), Hash(i, 2)), 1.f + 2.5f * Hash(i, 3) * Hash(i, 3), Hash(i, 4) * 6.28f, 0.004f + 0.02f * Hash(i, 5) });
	}
}

UTexture2D* AMusicMachineHUD::MakeTexture(int32 W, int32 H, TFunctionRef<FLinearColor(float U, float V)> Pixel, const TCHAR* Name)
{
	TArray<uint8> Data;
	Data.SetNumUninitialized(W * H * 4);
	for (int32 Y = 0; Y < H; ++Y)
	{
		for (int32 X = 0; X < W; ++X)
		{
			const FColor C = Pixel((X + 0.5f) / W, (Y + 0.5f) / H).ToFColor(false);
			uint8* Px = &Data[(Y * W + X) * 4];
			Px[0] = C.B; Px[1] = C.G; Px[2] = C.R; Px[3] = C.A;
		}
	}
	UTexture2D* Tex = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8, FName(Name), TConstArrayView64<uint8>(Data.GetData(), Data.Num()));
	Tex->SRGB = true;
	Tex->Filter = TF_Bilinear;
	Tex->AddressX = TA_Clamp;
	Tex->AddressY = TA_Clamp;
	Tex->UpdateResource();
	return Tex;
}

// ================================================================ primitives

void AMusicMachineHUD::Quad(const FVector2D& TL, const FVector2D& TR, const FVector2D& BR, const FVector2D& BL,
	const FLinearColor& Top, const FLinearColor& Bottom, bool bAdditive)
{
	const FLinearColor T = ShapeColor(Top, bAdditive), B = ShapeColor(Bottom, bAdditive);
	TArray<FCanvasUVTri>& List = bAdditive ? AddTris : AlphaTris;
	FCanvasUVTri A, C;
	A.V0_Pos = TL * Ui; A.V1_Pos = TR * Ui; A.V2_Pos = BR * Ui;
	A.V0_Color = T; A.V1_Color = T; A.V2_Color = B;
	C.V0_Pos = TL * Ui; C.V1_Pos = BR * Ui; C.V2_Pos = BL * Ui;
	C.V0_Color = T; C.V1_Color = B; C.V2_Color = B;
	A.V0_UV = A.V1_UV = A.V2_UV = C.V0_UV = C.V1_UV = C.V2_UV = FVector2D(0.5f, 0.5f);
	List.Add(A);
	List.Add(C);
}


void AMusicMachineHUD::Rect(float X, float Y, float W, float H, const FLinearColor& Color, bool bAdditive)
{
	Quad(FVector2D(X, Y), FVector2D(X + W, Y), FVector2D(X + W, Y + H), FVector2D(X, Y + H), Color, Color, bAdditive);
}

void AMusicMachineHUD::FlushShapes()
{
	if (AlphaTris.Num() > 0)
	{
		FCanvasTriangleItem Item(AlphaTris, GWhiteTexture);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
		AlphaTris.Reset();
	}
	if (AddTris.Num() > 0)
	{
		FCanvasTriangleItem Item(AddTris, GWhiteTexture);
		Item.BlendMode = SE_BLEND_Additive;
		Canvas->DrawItem(Item);
		AddTris.Reset();
	}
}

void AMusicMachineHUD::Tile(UTexture2D* Tex, const FVector2D& Center, const FVector2D& Size, const FLinearColor& Color, bool bAdditive)
{
	if (!Tex || Color.A <= 0.f) return;
	FlushShapes();
	FCanvasTileItem Item((Center - Size * 0.5f) * Ui, Tex->GetResource(), Size * Ui, ShapeColor(Color, bAdditive));
	Item.BlendMode = bAdditive ? SE_BLEND_Additive : SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}


FSlateFontInfo AMusicMachineHUD::Font(float Size, bool bBold, float Outline) const
{
	FFontOutlineSettings OutlineSettings;
	if (Outline > 0.f)
	{
		OutlineSettings.OutlineSize = FMath::Max(1, FMath::RoundToInt(Outline * Ui));
		OutlineSettings.OutlineColor = FLinearColor(0.02f, 0.0f, 0.06f, 1.f);
	}
	const int32 Points = FMath::Max(6, FMath::RoundToInt(Size * Ui));
	// Canvas text needs a real UFont asset behind the font info (it draws nothing otherwise).
	if (RobotoFont)
	{
		return FSlateFontInfo(RobotoFont, Points, bBold ? FName(TEXT("Bold")) : FName(TEXT("Regular")), OutlineSettings);
	}
	return FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Points, OutlineSettings);
}


FVector2D AMusicMachineHUD::Measure(const FString& Str, float Size, bool bBold, float Outline) const
{
	if (FSlateApplication::IsInitialized())
	{
		const TSharedRef<FSlateFontMeasure> Measurer = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		return FVector2D(Measurer->Measure(Str, Font(Size, bBold, Outline))) / Ui;
	}
	return FVector2D(Str.Len() * Size * 0.6f, Size * 1.3f);
}

float AMusicMachineHUD::FitText(const FString& Str, float Size, float MinSize, float MaxWidth, bool bBold) const
{
	while (Size > MinSize && Measure(Str, Size, bBold).X > MaxWidth) Size -= 0.5f;
	return Size;
}


void AMusicMachineHUD::Text(const FString& Str, float X, float Y, float Size, const FLinearColor& Color, EAlign Align,
	bool bBold, float Outline, float Shadow)
{
	if (Str.IsEmpty() || Color.A <= 0.f) return;
	FlushShapes();
	FVector2D Pos(X, Y);
	if (Align != EAlign::Left)
	{
		const FVector2D S = Measure(Str, Size, bBold, Outline);
		Pos.X -= (Align == EAlign::Center) ? S.X * 0.5f : S.X;
	}
	FCanvasTextItem Item(Pos * Ui, FText::FromString(Str), Font(Size, bBold, Outline), ToLinear(Color));
	if (Shadow > 0.f)
	{
		Item.EnableShadow(FLinearColor(0, 0, 0, 0.7f * Color.A), FVector2D(Shadow, Shadow) * Ui);
	}
	Canvas->DrawItem(Item);
}


// ================================================================ frame

void AMusicMachineHUD::DrawHUD()
{
	Super::DrawHUD();
	UWorld* World = GetWorld();
	UMusicMachineSubsystem* MM = World ? World->GetSubsystem<UMusicMachineSubsystem>() : nullptr;
	if (!Canvas || !MM || !GlowTex)
	{
		return;
	}
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	// Everything is laid out for a screen 900 high (and at least 1280 wide) and scaled to the real one, so it
	// looks the same in a window, on a projector and on a 4K TV.
	Ui = FMath::Clamp(FMath::Min(Canvas->SizeX / 1280.f, Canvas->SizeY / 900.f), 0.6f, 8.f);
	const float W = Canvas->SizeX / Ui;
	const float H = Canvas->SizeY / Ui;
	const double Now = FPlatformTime::Seconds();
	const double T = MM->GetSongTime();
	const float Dt = LastDraw > 0.0 ? FMath::Clamp(float(Now - LastDraw), 0.f, 0.1f) : 0.f;
	LastDraw = Now;

	// Pulse on every beat while playing.
	float BeatPulse = 0.f;
	if (MM->IsPlaying())
	{
		const TArray<float>& Beats = MM->GetBeatTimes();
		const int32 Idx = Algo::UpperBound(Beats, (float)T) - 1;
		if (Beats.IsValidIndex(Idx)) BeatPulse = FMath::Exp(-(T - Beats[Idx]) * 7.0) * ((Idx % 4 == 0) ? 1.f : 0.55f);
	}

	const int32 Columns = FMath::Max(1, FMath::Min(S->Instruments.Num(), MM->GetStates().Num()));

	// During a song the lanes nobody is on go dim, so the eye stays on the players.
	bool bAnyone = false;
	for (int32 c = 0; c < Columns; ++c) bAnyone |= MM->IsOnline(c);
	while (Lit.Num() < Columns) Lit.Add(1.f);
	for (int32 c = 0; c < Columns; ++c)
	{
		const bool bLit = !MM->IsPlaying() || !bAnyone || MM->IsOnline(c);
		Lit[c] = FMath::FInterpConstantTo(Lit[c], bLit ? 1.f : 0.f, Dt, 2.5f);
	}

	// The start screen has the band list on the right. When a song starts it slides away and the highway
	// grows into the middle of the screen.
	SongView = FMath::Clamp(SongView + (MM->IsPlaying() || MM->IsFinished() ? Dt : -Dt) / 0.8f, 0.f, 1.f);
	const float Song = FMath::SmoothStep(0.f, 1.f, SongView);
	const float SideW = FMath::Clamp(W * 0.19f, 240.f, 330.f);
	const float MenuW = W - SideW - 56.f;

	// Columns with more inputs are wider.
	FHighway Hw;
	Hw.Cx = FMath::Lerp(28.f + MenuW * 0.5f, W * 0.5f, Song);
	Hw.StrikeY = H * 0.78f;
	Hw.HorizonY = H * 0.07f;
	Hw.BaseW = FMath::Lerp(FMath::Min(MenuW * 0.88f, H * 1.5f), FMath::Min(W * 0.78f, H * 1.5f), Song);
	float Total = 0.f;
	Hw.Edges.Add(0.f);
	for (int32 c = 0; c < Columns; ++c)
	{
		const int32 Sub = S->Instruments.IsValidIndex(c) ? S->Instruments[c].NumDisplayLanes() : 1;
		Hw.SubLanes.Add(Sub);
		Total += 1.9f + 0.45f * (Sub - 1);
		Hw.Edges.Add(Total);
	}
	for (float& E : Hw.Edges) E /= Total;
	Hw.Gap = 0.012f;

	UpdatePopups(*MM, Now);

	DrawBackground(W, H, Now, BeatPulse);
	DrawHighway(*MM, Hw, T, Now, BeatPulse);
	DrawNotes(*MM, Hw, T, Now);
	DrawStrikers(*MM, Hw, Now);

	if (Song < 1.f)
	{
		DrawBandList(*MM, W - 28.f - SideW + Song * (SideW + 60.f), H * 0.20f, SideW, Now);
	}
	DrawTopBar(*MM, W, Now, Song);
	DrawOverlay(*MM, Hw.Cx, W, H, Now);
	DrawToast(*MM, Hw.Cx, Now);
	if (bShowInfo) DrawInfo(*MM, Now);
	if (bShowTracks) DrawTrackList(*MM, W, H);
	FlushShapes();
}


// ================================================================ background

void AMusicMachineHUD::DrawBackground(float W, float H, double Now, float BeatPulse)
{
	Quad(FVector2D(0, 0), FVector2D(W, 0), FVector2D(W, H), FVector2D(0, H),
		FLinearColor(0.10f, 0.04f, 0.22f), FLinearColor(0.015f, 0.01f, 0.04f));

	// Nebula glows drifting slowly through the rainbow
	const float Drift = Now * 0.03;
	Tile(GlowTex, FVector2D(W * 0.12f, H * 0.32f), FVector2D(W * 0.75f, H * 0.9f), WithAlpha(Rainbow(0.83f + Drift, 0.7f, 0.55f), 0.75f + 0.25f * BeatPulse), true);
	Tile(GlowTex, FVector2D(W * 0.88f, H * 0.28f), FVector2D(W * 0.7f, H * 0.85f), WithAlpha(Rainbow(0.52f + Drift, 0.7f, 0.5f), 0.75f + 0.25f * BeatPulse), true);
	Tile(GlowTex, FVector2D(W * 0.5f, H * 0.02f), FVector2D(W * 1.1f, H * 0.45f), WithAlpha(Rainbow(0.68f + Drift, 0.6f, 0.6f), 0.8f), true);

	// Stars falling slowly toward the player
	for (const FBgStar& Sb : BgStars)
	{
		const float Y = FMath::Frac(Sb.Pos.Y + Now * Sb.Speed) * H;
		const float Twinkle = 0.45f + 0.55f * FMath::Sin(Now * 2.5f + Sb.Phase);
		Tile(DiscTex, FVector2D(Sb.Pos.X * W, Y), FVector2D(Sb.Size, Sb.Size), FLinearColor(1, 1, 1, Twinkle * 0.8f), true);
	}
}

// ================================================================ highway

void AMusicMachineHUD::DrawHighway(UMusicMachineSubsystem& MM, const FHighway& Hw, double T, double Now, float BeatPulse)
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	const TArray<FMMInstrumentConfig>& Instruments = S->Instruments;
	const float Look = MM.GetLookahead();
	const float FadeStart = 0.62f;

	auto P = [&Hw](float D, float U) { return FVector2D(Hw.X(D, U), Hw.Y(D)); };

	// Glow where the highway meets the horizon
	Tile(GlowTex, FVector2D(Hw.Cx, Hw.Y(1.f)), FVector2D(Hw.Width(1.f) * 3.f, Hw.Width(1.f) * 0.7f),
		WithAlpha(Rainbow(Now * 0.05f, 0.6f, 1.f), 0.7f + 0.3f * BeatPulse), true);

	// Column surfaces, each tinted with its instrument color, fading out in the distance
	// A very dark floor under everything: it shows through the gaps between instruments.
	const FLinearColor Floor(0.008f, 0.006f, 0.02f, 0.96f);
	Quad(P(1.f, 0.f), P(1.f, 1.f), P(FadeStart, 1.f), P(FadeStart, 0.f), WithAlpha(Floor, 0.f), Floor);
	Quad(P(FadeStart, 0.f), P(FadeStart, 1.f), P(Hw.MinD, 1.f), P(Hw.MinD, 0.f), Floor, Floor);
	for (int32 i = 0; i < Hw.Columns(); ++i)
	{
		const float U0 = Hw.ColU(i, 0.f), U1 = Hw.ColU(i, 1.f);
		const FLinearColor Dark(0.035f, 0.028f, 0.07f);
		// More of the instrument's color near the player, so every column is easy to tell apart.
		const float L = 0.25f + 0.75f * Lit[i];
		FLinearColor FarC = FMath::Lerp(Dark, Instruments[i].Color, 0.10f * L);
		FLinearColor NearC = FMath::Lerp(Dark, Instruments[i].Color, 0.24f * L);
		FarC.A = NearC.A = 0.95f;
		Quad(P(1.f, U0), P(1.f, U1), P(FadeStart, U1), P(FadeStart, U0), WithAlpha(FarC, 0.f), FarC);
		Quad(P(FadeStart, U0), P(FadeStart, U1), P(Hw.MinD, U1), P(Hw.MinD, U0), FarC, NearC);
	}

	// Beat and bar lines scrolling toward the strike line
	const TArray<float>& Beats = MM.GetBeatTimes();
	const int32 First = FMath::Max(0, Algo::LowerBound(Beats, (float)(T + Hw.MinD * Look)));
	for (int32 i = First; i < Beats.Num(); ++i)
	{
		const float D = (Beats[i] - T) / Look;
		if (D > 1.f) break;
		const bool bBar = (i % 4 == 0);
		const float Thick = (bBar ? 4.f : 2.f) * Hw.Scale(D);
		const float Fade = FMath::Clamp((1.f - D) / 0.4f, 0.f, 1.f);
		const FLinearColor C(1, 1, 1, (bBar ? 0.30f : 0.11f) * Fade);
		const float Y = Hw.Y(D);
		Quad(FVector2D(Hw.X(D, 0), Y - Thick), FVector2D(Hw.X(D, 1), Y - Thick), FVector2D(Hw.X(D, 1), Y + Thick), FVector2D(Hw.X(D, 0), Y + Thick), C, C);
	}

	// Column dividers (between instruments) and faint lane dividers (between one instrument's inputs)
	auto Divider = [&](float U, float Px, const FLinearColor& C)
	{
		const float WFar = Px * 0.5f / Hw.Width(1.f), WNear = Px / Hw.Width(Hw.MinD);
		Quad(P(1.f, U - WFar), P(1.f, U + WFar), P(Hw.MinD, U + WNear), P(Hw.MinD, U - WNear), WithAlpha(C, 0.f), C);
	};
	for (int32 c = 0; c < Hw.Columns(); ++c)
	{
		// Each instrument framed in its own color
		const FLinearColor Frame = WithAlpha(FMath::Lerp(Instruments[c].Color, White, 0.15f), 0.75f * (0.35f + 0.65f * Lit[c]));
		Divider(Hw.ColU(c, 0.f), 2.4f, Frame);
		Divider(Hw.ColU(c, 1.f), 2.4f, Frame);
		for (int32 s = 1; s < Hw.SubLanes[c]; ++s)
		{
			Divider(Hw.ColU(c, float(s) / Hw.SubLanes[c]), 1.f, WithAlpha(Instruments[c].Color, 0.22f * (0.4f + 0.6f * Lit[c])));
		}
	}

	// Rainbow rails along both edges, flowing toward the player
	const int32 Segs = 24;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const float Dir = Side == 0 ? -1.f : 1.f;
		for (int32 k = 0; k < Segs; ++k)
		{
			const float D0 = FMath::Lerp(1.f, Hw.MinD, float(k) / Segs);
			const float D1 = FMath::Lerp(1.f, Hw.MinD, float(k + 1) / Segs);
			const float Hue0 = D0 * 1.2f - Now * 0.45f, Hue1 = D1 * 1.2f - Now * 0.45f;
			const float A0 = FMath::Clamp((1.f - D0) / 0.3f, 0.f, 1.f), A1 = FMath::Clamp((1.f - D1) / 0.3f, 0.f, 1.f);
			const float U = Side;
			auto Edge = [&](float D, float Px) { return FVector2D(Hw.X(D, U) + Dir * Px * Hw.Scale(D), Hw.Y(D)); };
			// Solid rail
			Quad(Edge(D0, 0), Edge(D0, 7), Edge(D1, 7), Edge(D1, 0), WithAlpha(Rainbow(Hue0), A0), WithAlpha(Rainbow(Hue1), A1));
			// Outer glow
			Quad(Edge(D0, 7), Edge(D0, 30), Edge(D1, 30), Edge(D1, 7),
				WithAlpha(Rainbow(Hue0) * (0.35f + 0.3f * BeatPulse), A0), WithAlpha(Rainbow(Hue1) * (0.35f + 0.3f * BeatPulse), A1), true);
		}
	}

	// Strike line
	const float Y0 = Hw.StrikeY;
	Quad(FVector2D(Hw.X(0, 0), Y0 - 2), FVector2D(Hw.X(0, 1), Y0 - 2), FVector2D(Hw.X(0, 1), Y0 + 2), FVector2D(Hw.X(0, 0), Y0 + 2),
		FLinearColor(1, 1, 1, 0.65f + 0.35f * BeatPulse), FLinearColor(1, 1, 1, 0.65f + 0.35f * BeatPulse), true);
	FlushShapes();
}

// ================================================================ notes

void AMusicMachineHUD::DrawNotes(UMusicMachineSubsystem& MM, const FHighway& Hw, double T, double Now)
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	const TArray<FMMInstrumentConfig>& Instruments = S->Instruments;
	const TArray<FMMInstrumentState>& States = MM.GetStates();
	const TArray<FMMChartNote>& Notes = MM.GetNotes();
	const float Look = MM.GetLookahead();

	// Visible notes (sorted near to far)
	TArray<int32> Visible;
	const int32 First = FMath::Max(0, Algo::LowerBound(Notes, T - 12.0, [](const FMMChartNote& N, double V) { return N.Time < V; }));
	for (int32 i = First; i < Notes.Num(); ++i)
	{
		const FMMChartNote& N = Notes[i];
		const float D = (N.Time - T) / Look;
		if (D > 1.f) break;
		if (N.Column >= Hw.Columns()) continue;
		if ((N.Time + N.Duration - T) / Look < Hw.MinD) continue;
		Visible.Add(i);
	}

	// The display lanes a note sits in: one lane, or for button combinations (bass) every held button.
	// Returns 0 for an open strum (no buttons), drawn as a bar across the column.
	auto SubMask = [&](const FMMChartNote& N) -> uint32
	{
		const FMMInstrumentConfig& Cfg = Instruments[N.Column];
		if (Cfg.ButtonBits > 0) return uint32(N.Lane) & ((1u << Cfg.ButtonBits) - 1);
		return 1u << FMath::Clamp(N.Lane, 0, Hw.SubLanes[N.Column] - 1);
	};
	// Notes on a lane nobody is on are only a hint of what the music is playing.
	auto NoteAlpha = [&](int32 Column) { return 0.22f + 0.78f * Lit[Column]; };
	auto GemSize = [&](float D, int32 Column)
	{
		const float GemW = Hw.SubW(D, Column) * 0.84f;
		return FVector2D(GemW, FMath::Min(GemW * 0.6f, Hw.Width(D) * 0.024f));
	};

	// Sustain trails first, under the gems
	for (int32 i : Visible)
	{
		const FMMChartNote& N = Notes[i];
		if (!N.bTrail) continue;  // short notes and drums
		const bool bHit = N.Result == EMMJudgement::Perfect || N.Result == EMMJudgement::Good;
		const float D = (N.Time - T) / Look;
		const float Ds = FMath::Max(D, 0.f);
		// Stops a little before the next note on its lane, so every note can be seen on its own.
		const float De = FMath::Min3(float((N.Time + N.Duration - T) / Look), float((N.NextInLane - T) / Look) - 0.022f, 1.f);
		if (De <= Ds) continue;
		// Glows while the lane that played it is held. Let go: dimmer, and dark if that cost some of its credit.
		const bool bGlow = N.bHolding;
		const bool bDark = !bGlow && (N.bLetGo || (N.Result == EMMJudgement::Miss && !N.bUnsure));
		FLinearColor C = bDark ? FLinearColor(0.16f, 0.14f, 0.20f, 0.6f)
			: WithAlpha(Instruments[N.Column].Color, (bHit && !bGlow ? 0.35f : 0.75f) * NoteAlpha(N.Column));
		const FLinearColor Far = WithAlpha(C, C.A * FMath::Clamp((1.f - De) / 0.2f, 0.f, 1.f));
		const uint32 Mask = SubMask(N);
		for (int32 Sub = 0; Sub < Hw.SubLanes[N.Column]; ++Sub)
		{
			if (Mask != 0 && !(Mask & (1u << Sub))) continue;
			if (Mask == 0 && Sub != 0) break;
			auto Pt = [&](float Dd, float Side)
			{
				const float Xc = Mask == 0 ? Hw.ColX(Dd, N.Column) : Hw.SubX(Dd, N.Column, Sub);
				return FVector2D(Xc + Side * Hw.SubW(Dd, N.Column) * 0.12f, Hw.Y(Dd));
			};
			Quad(Pt(De, -1), Pt(De, 1), Pt(Ds, 1), Pt(Ds, -1), Far, C, bGlow);
		}
	}
	FlushShapes();

	// Gems, far to near so nearer ones are on top
	for (int32 k = Visible.Num() - 1; k >= 0; --k)
	{
		const FMMChartNote& N = Notes[Visible[k]];
		if (N.Result == EMMJudgement::Perfect || N.Result == EMMJudgement::Good || N.bHolding || N.bUnsure) continue;
		const float D = (N.Time - T) / Look;
		if (D < Hw.MinD) continue;
		const float Y = Hw.Y(D);
		// Fades in far away, and out again once it's past the strikers so it doesn't cover the names.
		const float Fade = FMath::Clamp((1.f - D) / 0.15f, 0.f, 1.f) * FMath::Clamp(1.f + D / 0.025f, 0.f, 1.f);
		const bool bMiss = N.Result == EMMJudgement::Miss;
		const FLinearColor C = bMiss ? FLinearColor(0.32f, 0.28f, 0.38f, 0.65f * Fade) : WithAlpha(Instruments[N.Column].Color, Fade * NoteAlpha(N.Column));
		const FVector2D Size = GemSize(D, N.Column);
		const uint32 Mask = SubMask(N);

		auto Gem = [&](const FVector2D& Pos, const FVector2D& Sz)
		{
			if (!bMiss) Tile(GlowTex, Pos, FVector2D(Sz.X * 1.7f, Sz.Y * 2.1f), WithAlpha(C * 0.55f, Fade * Lit[N.Column]), true);
			Tile(GemTex, Pos, Sz, C);
		};
		if (Mask == 0)
		{
			// Open strum: a bar across every button lane
			Gem(FVector2D(Hw.ColX(D, N.Column), Y), FVector2D(Hw.ColW(D, N.Column) * 0.92f, Size.Y * 0.62f));
			continue;
		}
		for (int32 Sub = 0; Sub < Hw.SubLanes[N.Column]; ++Sub)
		{
			if (Mask & (1u << Sub)) Gem(FVector2D(Hw.SubX(D, N.Column, Sub), Y), Size);
		}
	}
}

// ================================================================ strikers

void AMusicMachineHUD::DrawStrikers(UMusicMachineSubsystem& MM, const FHighway& Hw, double Now)
{
	const TArray<FMMInstrumentConfig>& Instruments = UMusicMachineSettings::Get()->Instruments;
	const TArray<FMMInstrumentState>& States = MM.GetStates();
	const float MaxStrikerH = Hw.Width(0) * 0.03f;
	// Every name plate sits at the same height, under the names of the inputs.
	const float NameY = Hw.StrikeY + MaxStrikerH * 0.5f + 1.f;
	const float PlateY = NameY + 31.f;
	constexpr float MissFlash = 0.5f;  // seconds

	for (int32 c = 0; c < Hw.Columns(); ++c)
	{
		const FMMInstrumentConfig& Cfg = Instruments[c];
		const FMMInstrumentState& St = States[c];
		const FLinearColor Col = Cfg.Color;
		const float L = Lit[c];
		const int32 NumSub = Hw.SubLanes[c];
		const float Wd = Hw.SubW(0, c) * 0.88f;
		const FVector2D Size(Wd, FMath::Min(Wd * 0.62f, MaxStrikerH));

		const float JAge = Now - St.LastJudgementTime;
		const bool bHitFx = JAge < 0.4 && (St.LastJudgement == EMMJudgement::Perfect || St.LastJudgement == EMMJudgement::Good);
		const bool bMissFx = JAge < MissFlash && St.LastJudgement == EMMJudgement::Miss;
		// Lanes the last judged note was in (bass: its buttons; open strum: all of them)
		uint32 JudgedMask = 1u << FMath::Clamp(St.LastJudgedLane, 0, NumSub - 1);
		if (Cfg.ButtonBits > 0)
		{
			JudgedMask = uint32(FMath::Max(St.LastJudgedLane, 0)) & ((1u << Cfg.ButtonBits) - 1);
			if (JudgedMask == 0) JudgedMask = (1u << Cfg.ButtonBits) - 1;
		}

		// Names of the inputs (pad, button, string), all in the size the longest one needs
		auto InputName = [&Cfg](int32 Sub)
		{
			return Cfg.ButtonBits > 0 ? FString::FromInt(Sub + 1) : (Cfg.Lanes.IsValidIndex(Sub) ? Cfg.Lanes[Sub].Name : FString());
		};
		float NameSize = 11.f;
		for (int32 Sub = 0; Sub < NumSub; ++Sub)
		{
			TArray<FString> Words;
			InputName(Sub).ParseIntoArrayWS(Words);
			for (const FString& Word : Words) NameSize = FitText(Word, NameSize, 7.f, Hw.SubW(0, c) - 4.f, true);
		}

		for (int32 Sub = 0; Sub < NumSub; ++Sub)
		{
			const FVector2D Pos(Hw.SubX(0, c, Sub), Hw.StrikeY);
			const double LaneHit = St.LaneHitTime.IsValidIndex(Sub) ? St.LaneHitTime[Sub] : -1e9;
			const float Press = FMath::Max((St.HeldLanes & (1u << Sub)) ? 1.f : 0.f, (float)FMath::Clamp(1.0 - (Now - LaneHit) / 0.15, 0.0, 1.0));

			// Base and ring
			Tile(DiscTex, Pos, Size * 0.92f, FLinearColor(0.02f, 0.015f, 0.05f, 0.85f));
			if (Press > 0.f)
			{
				Tile(DiscTex, Pos, Size * 0.80f, WithAlpha(Col, 0.65f * Press));
				Tile(GlowTex, Pos, Size * 2.2f, WithAlpha(Col, 0.8f * Press), true);
			}
			Tile(RingTex, Pos, Size, WithAlpha(FMath::Lerp(Col * 0.6f, White, 0.35f * Press), FMath::Lerp(0.35f, 1.f, L)));
			if (c == MM.GetPracticeColumn() && Sub < 7)
			{
				// Keyboard practice: the key for this lane, inside its striker
				const float KeySize = FMath::Clamp(Size.Y * 0.62f, 10.f, 22.f);
				FlushShapes();
				Text(FString(TEXT("ASDFGHJ")).Mid(Sub, 1), Pos.X, Pos.Y - KeySize * 0.62f, KeySize, White, EAlign::Center, true, 0.f, 1.f);
			}

			const bool bThisLane = (JudgedMask & (1u << Sub)) != 0;
			if (bMissFx && bThisLane)
			{
				// A miss has to be easy to see: the music plays on as if nothing happened.
				const float A = 1.f - JAge / MissFlash;
				Tile(GlowTex, Pos, Size * 2.4f, FLinearColor(1.f, 0.08f, 0.12f, 0.9f * A), true);
				Tile(RingTex, Pos, Size * 1.15f, FLinearColor(1.f, 0.15f, 0.2f, A));
			}

			// Hit explosion: flash, flame and sparks
			if (bHitFx && bThisLane)
			{
				const float A = 1.f - JAge / 0.4f;
				const FLinearColor Hot = FMath::Lerp(Col, White, 0.45f);
				const float Fw = FMath::Max(Wd, Hw.Width(0) * 0.045f);
				Tile(GlowTex, Pos, FVector2D(Fw * (1.4f + JAge * 3.f), Fw * (0.8f + JAge * 2.f)), WithAlpha(Hot, A), true);
				const float FlameH = Fw * (2.2f * A + 0.3f);
				Tile(GlowTex, Pos - FVector2D(0, FlameH * 0.42f), FVector2D(Fw * 0.62f, FlameH), WithAlpha(Hot, A * 0.9f), true);
				if (St.LastJudgement == EMMJudgement::Perfect)
				{
					Tile(RingTex, Pos, Size * (1.f + JAge * 2.5f), WithAlpha(White, A * 0.8f));
				}
				const float Seed = (float)FMath::Fmod(St.LastJudgementTime, 1000.0) + Sub * 7.f;
				for (int32 k = 0; k < 8; ++k)
				{
					const float Ang = -PI * (0.1f + 0.8f * Hash(Seed, k));
					const float Speed = Fw * (1.2f + 1.6f * Hash(Seed + 1, k));
					const FVector2D SPos = Pos + FVector2D(FMath::Cos(Ang), FMath::Sin(Ang)) * Speed * JAge + FVector2D(0, 300.f * JAge * JAge);
					Tile(DiscTex, SPos, FVector2D(5, 5) * A + FVector2D(1, 1), WithAlpha(Hot, A), true);
				}
			}

			// Name of the input (pad, button, string) under its striker
			if (NumSub > 1)
			{
				// "Hi Tom" goes on two lines so the letters can stay big
				TArray<FString> Words;
				InputName(Sub).ParseIntoArrayWS(Words);
				const float LineH = 12.5f;
				float WordY = NameY + (28.f - LineH * Words.Num()) * 0.5f - 2.f;
				for (const FString& Word : Words)
				{
					Text(Word, Pos.X, WordY, NameSize, WithAlpha(FMath::Lerp(Col, White, 0.4f), FMath::Lerp(0.3f, 0.9f, L)), EAlign::Center, true, 0.f, 1.f);
					WordY += LineH;
				}
			}
		}

		// Judgement word rising above the column
		const float Cx = Hw.ColX(0, c);
		const float Unit = Hw.Width(0) * 0.05f;
		const bool bMissWord = St.LastJudgement == EMMJudgement::Miss;
		const float WordTime = bMissWord ? 0.9f : 0.7f;
		if (JAge < WordTime && St.LastJudgement != EMMJudgement::None)
		{
			const float A = bMissWord ? FMath::Min(1.f, 1.6f * (1.f - JAge / WordTime)) : 1.f - JAge / WordTime;
			const float Pop = 1.f + 0.35f * FMath::Max(0.f, 1.f - JAge * 8.f);
			Text(JudgementText(St.LastJudgement), Cx, Hw.StrikeY - Unit * 1.3f - JAge * 50.f, (bMissWord ? 20.f : 16.f) * Pop,
				WithAlpha(JudgementColor(St.LastJudgement), A), EAlign::Center, true, 1.f, 0.f);
		}

		// Name plate: solid in the instrument's color when someone is on it, with their name below.
		// A faint outline when it's free.
		const bool bOnline = MM.IsOnline(c);
		const float PlateW = Hw.ColW(0, c);
		const float PlateH = 24.f;
		const FString Label = Cfg.Label.ToUpper();
		const float LabelSize = FitText(Label, 14.f, 8.f, PlateW - 8.f, true);
		const float LabelY = PlateY + (PlateH - Measure(Label, LabelSize, true).Y) * 0.5f;
		if (bOnline)
		{
			// Pulses when it just connected, flashes on a hit.
			const float Joined = (float)FMath::Clamp(1.0 - (Now - St.ConnectedTime) / 2.0, 0.0, 1.0);
			const float Flash = FMath::Max((float)FMath::Clamp(1.0 - (Now - St.LastHit) / 0.25, 0.0, 1.0),
				Joined * (0.5f + 0.5f * FMath::Sin((float)(Now - St.ConnectedTime) * 14.f)));
			if (Joined > 0.f) Tile(GlowTex, FVector2D(Cx, PlateY + PlateH * 0.5f), FVector2D(PlateW * 1.6f, PlateH * 4.f), WithAlpha(Col, Joined), true);
			Rect(Cx - PlateW * 0.5f, PlateY, PlateW, PlateH, FMath::Lerp(Col * 0.9f, White, 0.35f * Flash));
			Rect(Cx - PlateW * 0.5f, PlateY, PlateW, 2.f, WithAlpha(White, 0.35f));
			Text(Label, Cx, LabelY, LabelSize, FLinearColor(0.04f, 0.02f, 0.08f), EAlign::Center, true, 0.f, 0.f);

			FString Who = St.PlayerName;
			const float WhoSize = FitText(Who, 13.f, 8.5f, PlateW + 6.f, false);
			while (Who.Len() > 3 && Measure(Who, WhoSize, false).X > PlateW + 10.f) Who = Who.LeftChop(Who.EndsWith(TEXT("..")) ? 3 : 1).TrimEnd() + TEXT("..");
			Text(Who, Cx, PlateY + PlateH + 3.f, WhoSize, FMath::Lerp(Col, White, 0.6f), EAlign::Center, false, 0.f, 1.f);
		}
		else
		{
			const float A = FMath::Lerp(0.35f, 0.85f, L);
			Rect(Cx - PlateW * 0.5f, PlateY, PlateW, PlateH, WithAlpha(Col * 0.35f, 0.55f * A));
			Rect(Cx - PlateW * 0.5f, PlateY, PlateW, 2.f, WithAlpha(Col, 0.8f * A));
			Text(Label, Cx, LabelY, LabelSize, WithAlpha(FMath::Lerp(Col, White, 0.25f), A), EAlign::Center, true, 0.f, 1.f);
		}
	}
}


// ================================================================ side panels

void AMusicMachineHUD::DrawBandList(UMusicMachineSubsystem& MM, float X, float Y, float W, double Now)
{
	const TArray<FMMInstrumentConfig>& Instruments = UMusicMachineSettings::Get()->Instruments;
	const TArray<FMMInstrumentState>& States = MM.GetStates();

	Text(TEXT("THE BAND"), X, Y, 14.f, Dim, EAlign::Left, true, 0.f, 1.f);
	const float RowH = 46.f;
	float RY = Y + 28.f;
	for (int32 c = 0; c < FMath::Min(Instruments.Num(), States.Num()); ++c)
	{
		const FMMInstrumentConfig& Cfg = Instruments[c];
		const FMMInstrumentState& St = States[c];
		const bool bOnline = MM.IsOnline(c);
		const float Flash = FMath::Clamp(1.0 - (Now - St.LastHit) / 0.25, 0.0, 1.0);

		Rect(X, RY, W, RowH - 5.f, FMath::Lerp(PanelCol, WithAlpha(Cfg.Color * 0.35f, 0.8f), bOnline ? FMath::Max(0.45f, Flash) : Flash));
		Rect(X, RY, 5.f, RowH - 5.f, WithAlpha(Cfg.Color, bOnline ? 1.f : 0.45f));
		Text(Cfg.Label.ToUpper(), X + 16.f, RY + 2.f, 14.f, bOnline ? TextCol : Dim, EAlign::Left, true, 0.f, 1.f);
		FString Who = bOnline ? (St.PlayerName.IsEmpty() ? FString(TEXT("connected")) : St.PlayerName) : FString(TEXT("waiting for player"));
		if (bOnline)
		{
			// A laptop sketch is mentioned. A board on Wi-Fi is the normal way, so it only shows the name.
			const bool bBoard = St.IsBoardOnline(Now), bSketch = St.IsSketchOnline(Now);
			Who += bBoard && bSketch ? TEXT("  - Wi-Fi + laptop") : bBoard ? TEXT("") : bSketch ? TEXT("  - laptop") : TEXT("");
			if (MM.IsPartMuted(c)) Who += TEXT("  - plays the part");
		}
		Text(Who, X + 16.f, RY + 22.f, FitText(Who, 11.f, 8.f, W - 46.f, false), bOnline ? FMath::Lerp(Dim, White, 0.4f) : Dim * 0.75f, EAlign::Left, false, 0.f, 0.f);

		const FVector2D Dot(X + W - 17.f, RY + (RowH - 5.f) * 0.5f);
		if (bOnline) Tile(GlowTex, Dot, FVector2D(26, 26), WithAlpha(Online, 0.7f), true);
		Tile(DiscTex, Dot, FVector2D(9, 9), bOnline ? Online : WithAlpha(Dim, 0.35f));
		RY += RowH;
	}
	FlushShapes();
	Text(TEXT("Press I for setup and keys"), X + W, RY + 8.f, 11.f, Dim * 0.8f, EAlign::Right, false, 0.f, 0.f);
}

/** For whoever sets up the Music Machine (I key): the address, the music, and every key. Hidden during a show. */
void AMusicMachineHUD::DrawInfo(UMusicMachineSubsystem& MM, double Now)
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	// The hotspot can come on after the game starts, so look again now and then.
	if (Now >= NextIpCheck)
	{
		NextIpCheck = Now + 5.0;
		UpdateLocalIp();
	}

	struct FLine { FString Left, Right; };
	const TArray<FLine> Setup = {
		{ TEXT("Send to"), FString::Printf(TEXT("%s : %d"), *LocalIp, S->OscPort) },
		{ TEXT("Network"), bLocalIpIsHotspot ? FString::Printf(TEXT("%s hotspot on"), *S->WifiName) : MM.GetNetworkStatus() },
		{ TEXT("Music"), !MM.IsMusicEnabled() ? TEXT("off") : MM.IsMusicLoading() ? TEXT("loading...") : MM.IsMusicOn() ? TEXT("on") : TEXT("not available") },
		{ TEXT("Note speed"), NoteSpeedText(MM.GetLookahead()) },
	};
	TArray<FLine> Keys = {
		{ TEXT("SPACE"), TEXT("start or stop the song") },
		{ TEXT("R"), TEXT("restart") },
		{ TEXT("M"), TEXT("music on or off") },
		{ TEXT("-  ="), TEXT("slower or faster notes") },
		{ TEXT("1 to 9"), TEXT("test an instrument") },
		{ TEXT("T"), TEXT("list the song's tracks") },
		{ TEXT("I"), TEXT("hide this") },
	};
	if (UMusicMachineSubsystem::HasPractice()) Keys.Insert({ TEXT("TAB"), TEXT("play on the keyboard") }, 5);

	const float X = 28.f, Y = 92.f, PW = 350.f, Row = 23.f, Col2 = X + 118.f;
	const float PH = 34.f + Setup.Num() * Row + 44.f + Keys.Num() * Row + 14.f;
	Rect(X, Y, PW, PH, FLinearColor(0.03f, 0.02f, 0.08f, 0.94f));
	Rect(X, Y, PW, 2.f, WithAlpha(Rainbow(Now * 0.1f), 0.8f), true);
	float RY = Y + 10.f;
	auto Section = [&](const TCHAR* Title, const TArray<FLine>& Lines)
	{
		Text(Title, X + 16.f, RY, 11.f, Dim, EAlign::Left, true, 0.f, 0.f);
		RY += 24.f;
		for (const FLine& L : Lines)
		{
			Text(L.Left, X + 16.f, RY, 13.f, Gold, EAlign::Left, true, 0.f, 0.f);
			Text(L.Right, Col2, RY, FitText(L.Right, 13.f, 9.f, X + PW - Col2 - 12.f, false), TextCol, EAlign::Left, false, 0.f, 0.f);
			RY += Row;
		}
	};
	Section(TEXT("SETUP"), Setup);
	RY += 20.f;
	Section(TEXT("KEYS"), Keys);
	FlushShapes();
}

/** A short note under the clock when the note speed or the music is changed. */
void AMusicMachineHUD::DrawToast(UMusicMachineSubsystem& MM, float Cx, double Now)
{
	const float Look = MM.GetLookahead();
	const bool bMusic = MM.IsMusicEnabled();
	if (ToastLook < 0.f)
	{
		ToastLook = Look;  // first frame: nothing has changed yet
		bToastMusic = bMusic;
	}
	if (Look != ToastLook)
	{
		Toast = FString(TEXT("NOTE SPEED:  ")) + NoteSpeedText(Look).ToUpper();
		ToastTime = Now;
	}
	else if (bMusic != bToastMusic)
	{
		Toast = bMusic ? TEXT("MUSIC ON") : TEXT("MUSIC OFF");
		ToastTime = Now;
	}
	ToastLook = Look;
	bToastMusic = bMusic;

	const float A = FMath::Clamp((1.8f - float(Now - ToastTime)) / 0.4f, 0.f, 1.f);
	if (A <= 0.f) return;
	const float PW = Measure(Toast, 15.f, true).X + 40.f;
	Rect(Cx - PW * 0.5f, 58.f, PW, 34.f, FLinearColor(0.03f, 0.02f, 0.08f, 0.88f * A));
	Rect(Cx - PW * 0.5f, 90.f, PW, 2.f, WithAlpha(Gold, 0.8f * A));
	Text(Toast, Cx, 64.f, 15.f, WithAlpha(TextCol, A), EAlign::Center, true, 0.f, 0.f);
}


void AMusicMachineHUD::DrawTopBar(UMusicMachineSubsystem& MM, float W, double Now, float Song)
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	Text(TEXT("MUSIC MACHINE"), 28.f, 18.f, 18.f, TextCol, EAlign::Left, true, 2.f, 2.f);
	if (Song <= 0.f) return;

	// Only with a song on: its name, the clock and how far along it is.
	const float Len = FMath::Max(MM.GetSongLength(), 1.f);
	const double T = FMath::Min(MM.GetSongTime(), (double)Len);
	const float Progress = FMath::Clamp(T / Len, 0.0, 1.0);

	Rect(0, 0, W, 6, FLinearColor(0.1f, 0.08f, 0.2f, 0.9f * Song));
	const int32 Steps = 32;
	for (int32 i = 0; i < Steps; ++i)
	{
		const float F0 = Progress * i / Steps, F1 = Progress * (i + 1) / Steps;
		Rect(W * F0, 0, W * (F1 - F0) + 1, 6, WithAlpha(Rainbow(F0 * 2.f - Now * 0.1f), Song));
	}
	Text(FString::Printf(TEXT("%s / %s"), *FormatTime(T), *FormatTime(Len)), W * 0.5f, 16.f, 16.f, WithAlpha(TextCol, Song), EAlign::Center, true, 1.f, 2.f);
	Text(S->SongTitle, W - 28.f, 16.f, 18.f, WithAlpha(TextCol, Song), EAlign::Right, true, 2.f, 2.f);
	Text(S->SongArtist, W - 28.f, 43.f, 12.f, WithAlpha(Dim, Song), EAlign::Right, false, 0.f, 1.f);
	FlushShapes();
}


// ================================================================ overlays

void AMusicMachineHUD::UpdatePopups(UMusicMachineSubsystem& MM, double Now)
{
	const TArray<FMMInstrumentConfig>& Instruments = UMusicMachineSettings::Get()->Instruments;
	const TArray<FMMInstrumentState>& States = MM.GetStates();
	PrevCombo.SetNumZeroed(States.Num());
	static const int32 Milestones[] = { 25, 50, 100, 150, 200, 300, 400, 500 };
	for (int32 c = 0; c < States.Num() && c < Instruments.Num(); ++c)
	{
		const int32 Combo = States[c].Combo;
		for (int32 M : Milestones)
		{
			if (PrevCombo[c] < M && Combo >= M)
			{
				Popups.Add({ FString::Printf(TEXT("%s  %d NOTE STREAK!"), *Instruments[c].Label.ToUpper(), M), Instruments[c].Color, Now });
			}
		}
		PrevCombo[c] = Combo;
	}
	Popups.RemoveAll([Now](const FPopup& P) { return Now - P.Start > 1.8; });
	while (Popups.Num() > 3) Popups.RemoveAt(0);
}

void AMusicMachineHUD::DrawOverlay(UMusicMachineSubsystem& MM, float Cx, float W, float H, double Now)
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	const double T = MM.GetSongTime();
	const float StartAt = S->StartAtSeconds;

	// Streak call-outs
	float PY = H * 0.30f;
	for (const FPopup& P : Popups)
	{
		const float Age = Now - P.Start;
		const float A = FMath::Clamp((1.8f - Age) / 0.5f, 0.f, 1.f);
		const float Pop = 1.f + 0.4f * FMath::Max(0.f, 1.f - Age * 6.f);
		Tile(GlowTex, FVector2D(Cx, PY + 22.f), FVector2D(520.f, 110.f), WithAlpha(P.Color * 0.5f, A * 0.7f), true);
		Text(P.Text, Cx, PY, 30.f * Pop, WithAlpha(P.Color, A), EAlign::Center, true, 2.f, 3.f);
		PY += 56.f;
	}

	if (MM.IsPlaying())
	{
		if (T < StartAt)
		{
			const float Left = StartAt - T;
			const int32 Count = FMath::CeilToInt(Left);
			const float Frac = Left - (Count - 1);  // 1 -> 0 within each second
			Text(TEXT("GET READY"), Cx, H * 0.30f, 24.f, TextCol, EAlign::Center, true, 2.f, 2.f);
			Tile(GlowTex, FVector2D(Cx, H * 0.46f), FVector2D(380, 380) * (0.7f + 0.5f * Frac), WithAlpha(Rainbow(Count * 0.18f), 0.6f * Frac), true);
			Text(FString::FromInt(Count), Cx, H * 0.46f - 80.f * (0.8f + 0.4f * Frac), 110.f * (0.8f + 0.4f * Frac),
				WithAlpha(Rainbow(Count * 0.18f, 0.5f), FMath::Min(1.f, Frac * 3.f)), EAlign::Center, true, 4.f, 4.f);
		}
		else if (T - StartAt < 0.8)
		{
			const float Age = T - StartAt;
			Text(TEXT("ROCK!"), Cx, H * 0.38f - Age * 40.f, 96.f * (1.f + Age * 0.5f), WithAlpha(Gold, 1.f - Age / 0.8f), EAlign::Center, true, 4.f, 4.f);
		}
	}
	else if (MM.IsFinished())
	{
		DrawResults(MM, W, H, Now);
	}
	else
	{
		// Title card: a dark band behind the title, fading out at both ends so it never cuts across the band list.
		const float Top = H * 0.26f, CardH = UMusicMachineSubsystem::HasPractice() ? 274.f : 232.f;
		auto Band = [&](float Y, float Height, const FLinearColor& C, bool bAdd)
		{
			const float Out = FMath::Min(630.f, Cx - 28.f), In = Out * 0.5f;
			Rect(Cx - In, Y, In * 2.f, Height, C, bAdd);
			Quad(FVector2D(Cx - In, Y), FVector2D(Cx - In, Y + Height), FVector2D(Cx - Out, Y + Height), FVector2D(Cx - Out, Y), C, WithAlpha(C, 0.f), bAdd);
			Quad(FVector2D(Cx + In, Y), FVector2D(Cx + In, Y + Height), FVector2D(Cx + Out, Y + Height), FVector2D(Cx + Out, Y), C, WithAlpha(C, 0.f), bAdd);
		};
		Band(Top, CardH, FLinearColor(0.02f, 0.01f, 0.06f, 0.82f), false);
		Band(Top, 2.f, WithAlpha(Rainbow(Now * 0.1f), 0.8f), true);
		Band(Top + CardH - 2.f, 2.f, WithAlpha(Rainbow(Now * 0.1f + 0.5f), 0.8f), true);

		// Title with each letter in its own rainbow color
		const FString Title = S->SongTitle.ToUpper();
		const float Size = FitText(Title, 64.f, 24.f, 900.f, true);
		const float TotalW = Measure(Title, Size, true, 3.f).X;
		float LX = Cx - TotalW * 0.5f;
		for (int32 i = 0; i < Title.Len(); ++i)
		{
			const FString Ch = Title.Mid(i, 1);
			const float Bob = 5.f * FMath::Sin(Now * 3.f + i * 0.5f);
			Text(Ch, LX, Top + 14.f + Bob, Size, Rainbow(i * 0.08f - Now * 0.15f, 0.7f), EAlign::Left, true, 3.f, 4.f);
			LX += Measure(Ch, Size, true, 3.f).X;
		}
		Text(S->SongArtist.ToUpper(), Cx, Top + 122.f, 17.f, Dim, EAlign::Center, true, 0.f, 2.f);
		const float Blink = 0.65f + 0.35f * FMath::Sin(Now * 4.f);
		if (MM.IsMusicEnabled() && MM.IsMusicLoading())
		{
			Text(TEXT("GETTING THE MUSIC READY..."), Cx, Top + 170.f, 22.f, WithAlpha(TextCol, Blink), EAlign::Center, true, 2.f, 3.f);
		}
		else
		{
			Text(TEXT("PRESS SPACE TO START"), Cx, Top + 167.f, 26.f, WithAlpha(Gold, Blink), EAlign::Center, true, 2.f, 3.f);
		}
		const int32 Practice = MM.GetPracticeColumn();
		if (S->Instruments.IsValidIndex(Practice))
		{
			const FMMInstrumentConfig& Cfg = S->Instruments[Practice];
			const FString How = Cfg.ButtonBits > 0 ? FString(TEXT("hold A S D, strum with J"))
				: Cfg.NumLanes() == 1 ? FString(TEXT("play it with A"))
				: FString::Printf(TEXT("play it with the keys A to %s"), *FString(TEXT("ASDFGHJ")).Mid(FMath::Min(Cfg.NumLanes(), 7) - 1, 1));
			Text(FString::Printf(TEXT("PRACTICE  %s:  %s    TAB next instrument"), *Cfg.Label.ToUpper(), *How),
				Cx, Top + 226.f, 15.f, FMath::Lerp(Cfg.Color, White, 0.4f), EAlign::Center, true, 0.f, 1.f);
		}
		else if (UMusicMachineSubsystem::HasPractice())
		{
			Text(TEXT("No board?  Press TAB to play an instrument on the keyboard"), Cx, Top + 226.f, 15.f, TextCol, EAlign::Center, true, 0.f, 1.f);
		}
		DrawConnectHelp(MM, Cx, Top + CardH + 22.f, Now);
	}

	// "DRUMS CONNECTED!" when an instrument joins. Several at once share one banner, so it never covers the title.
	{
		const TArray<FMMInstrumentConfig>& Instruments = S->Instruments;
		const TArray<FMMInstrumentState>& States = MM.GetStates();
		TArray<int32> Joined;
		double Newest = -1e9;
		for (int32 c = 0; c < FMath::Min(Instruments.Num(), States.Num()); ++c)
		{
			const double Age = Now - States[c].ConnectedTime;
			if (Age < 0.0 || Age > 3.0) continue;
			Joined.Add(c);
			Newest = FMath::Max(Newest, States[c].ConnectedTime);
		}
		if (Joined.Num() > 0)
		{
			const float Age = float(Now - Newest);
			const float A = FMath::Clamp((3.f - Age) / 0.4f, 0.f, 1.f) * FMath::Clamp(Age / 0.15f, 0.f, 1.f);
			const float Pop = 1.f + 0.25f * FMath::Max(0.f, 1.f - Age * 5.f);
			const FLinearColor Col = Joined.Num() == 1 ? Instruments[Joined[0]].Color : Online;
			const FLinearColor Ink(0.04f, 0.02f, 0.08f);
			FString Big, Small;
			if (Joined.Num() == 1)
			{
				Big = Instruments[Joined[0]].Label.ToUpper() + TEXT("  CONNECTED!");
				Small = States[Joined[0]].PlayerName;
			}
			else
			{
				Big = FString::Printf(TEXT("%d INSTRUMENTS CONNECTED!"), Joined.Num());
				for (int32 c : Joined) Small += (Small.IsEmpty() ? TEXT("") : TEXT(",  ")) + Instruments[c].Label.ToUpper();
			}
			const float BY = H * 0.135f, BH = Small.IsEmpty() ? 46.f : 68.f;
			const float SmallSize = FitText(Small, 13.f, 9.f, 760.f, false);
			const float BW = FMath::Max(Measure(Big, 26.f * Pop, true).X, Measure(Small, SmallSize, false).X) + 48.f;
			Tile(GlowTex, FVector2D(Cx, BY + BH * 0.5f), FVector2D(BW * 1.5f, BH * 3.f), WithAlpha(Col, 0.7f * A), true);
			Rect(Cx - BW * 0.5f, BY, BW, BH, WithAlpha(Col, 0.95f * A));
			Rect(Cx - BW * 0.5f, BY, BW, 3.f, WithAlpha(White, 0.5f * A));
			Text(Big, Cx, BY + 4.f, 26.f * Pop, WithAlpha(Ink, A), EAlign::Center, true, 0.f, 0.f);
			Text(Small, Cx, BY + 43.f, SmallSize, WithAlpha(Ink, A * 0.85f), EAlign::Center, false, 0.f, 0.f);
		}
	}

	// Instruments sending an id that isn't in the list. A setup problem, so it stays out of the show.
	if (!MM.IsPlaying() || bShowInfo)
	{
		float UY = H - 34.f;
		for (const TPair<FString, double>& Unknown : MM.GetUnknownInstruments())
		{
			if (Now - Unknown.Value > 10.0) continue;
			Text(FString::Printf(TEXT("Unknown instrument %s (check MM_INSTRUMENT)"), *Unknown.Key), Cx, UY, 13.f, FLinearColor(1.f, 0.45f, 0.5f), EAlign::Center, true);
			UY -= 20.f;
		}
	}
	FlushShapes();
}


void AMusicMachineHUD::DrawConnectHelp(UMusicMachineSubsystem& MM, float Cx, float PY, double Now)
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	if (FirstDrawTime < 0.0) FirstDrawTime = Now;

	int32 Connected = 0;
	for (int32 c = 0; c < MM.GetStates().Num(); ++c) if (MM.IsOnline(c)) Connected++;

	const float PW = 820.f, PH = 104.f;
	const float PX = Cx - PW * 0.5f;
	Rect(PX, PY, PW, PH, FLinearColor(0.03f, 0.02f, 0.08f, 0.88f));
	Rect(PX, PY, PW, 2.f, WithAlpha(Rainbow(Now * 0.1f + 0.25f), 0.8f), true);
	FlushShapes();

	Text(TEXT("CONNECT THE INSTRUMENTS"), PX + 18.f, PY + 10.f, 13.f, Dim, EAlign::Left, true, 0.f, 0.f);
	Text(Connected > 0 ? FString::Printf(TEXT("%d CONNECTED"), Connected) : FString(TEXT("NONE CONNECTED YET")),
		PX + PW - 18.f, PY + 10.f, 13.f, Connected > 0 ? Online : Dim, EAlign::Right, true, 0.f, 0.f);

	struct FStep { FString Title, Sub; };
	const FStep Steps[3] = {
		{ FString::Printf(TEXT("Wi-Fi:  %s"), *S->WifiName), FString::Printf(TEXT("password:  %s"), *S->WifiPassword) },
		{ TEXT("Turn the boards on"), TEXT("they connect by themselves") },
		{ TEXT("Watch for green"), TEXT("each name lights up") },
	};
	const float StepW = (PW - 36.f) / 3.f;
	for (int32 i = 0; i < 3; ++i)
	{
		const float SX = PX + 18.f + i * StepW, SY = PY + 40.f;
		const FVector2D Dot(SX + 16.f, SY + 20.f);
		Tile(DiscTex, Dot, FVector2D(30, 30), Gold);
		FlushShapes();
		const FString Num = FString::FromInt(i + 1);
		Text(Num, Dot.X, Dot.Y - Measure(Num, 15.f, true).Y * 0.5f, 15.f, FLinearColor(0.04f, 0.02f, 0.08f), EAlign::Center, true, 0.f, 0.f);
		const float TextW = StepW - 46.f;
		Text(Steps[i].Title, SX + 40.f, SY + 2.f, FitText(Steps[i].Title, 16.f, 11.f, TextW, true), i == 0 ? Gold : TextCol, EAlign::Left, true, 0.f, 1.f);
		Text(Steps[i].Sub, SX + 40.f, SY + 26.f, FitText(Steps[i].Sub, 12.f, 9.f, TextW, i == 0), i == 0 ? Gold * 0.85f : Dim, EAlign::Left, i == 0, 0.f, 0.f);
	}

	// Nothing has connected for a while: the usual reason is this computer isn't on that Wi-Fi.
	if (Connected == 0 && Now - FirstDrawTime > 20.0)
	{
		const float A = 0.75f + 0.25f * FMath::Sin((float)Now * 3.f);
#if PLATFORM_WINDOWS
		const FString Hint = FString::Printf(TEXT("Nothing yet? This computer must be on the %s Wi-Fi too: open it with \"Start Music Machine\"."), *S->WifiName);
#else
		const FString Hint = FString::Printf(TEXT("Nothing yet? Join the %s Wi-Fi on this computer too, or share it from here (see README)."), *S->WifiName);
#endif
		const float HS = FitText(Hint, 14.f, 10.f, PW - 24.f, true);
		Rect(PX, PY + PH, PW, HS + 16.f, FLinearColor(0.25f, 0.03f, 0.06f, 0.9f));
		FlushShapes();
		Text(Hint, Cx, PY + PH + 5.f, HS, WithAlpha(FLinearColor(1.f, 0.78f, 0.7f), A), EAlign::Center, true, 0.f, 0.f);
	}
}


void AMusicMachineHUD::DrawResults(UMusicMachineSubsystem& MM, float W, float H, double Now)
{
	const TArray<FMMInstrumentConfig>& Instruments = UMusicMachineSettings::Get()->Instruments;
	const TArray<FMMInstrumentState>& States = MM.GetStates();

	// Only the instruments somebody played.
	TArray<int32> Players;
	int32 Hit = 0, Judged = 0;
	for (int32 c = 0; c < FMath::Min(Instruments.Num(), States.Num()); ++c)
	{
		const FMMInstrumentState& St = States[c];
		const int32 Seen = St.Perfects + St.Goods + St.Misses;
		if (Seen == 0) continue;
		Players.Add(c);
		Hit += St.Perfects + St.Goods;
		Judged += Seen;
	}

	Rect(0, 0, W, H, FLinearColor(0.01f, 0.005f, 0.03f, 0.6f));
	const float RowH = 38.f;
	const float PW = 820.f, PH = Players.Num() > 0 ? 254.f + Players.Num() * RowH : 190.f;
	const float PX = W * 0.5f - PW * 0.5f, PY = FMath::Max(50.f, H * 0.5f - PH * 0.5f);
	Rect(PX, PY, PW, PH, FLinearColor(0.03f, 0.02f, 0.08f, 0.95f));
	Rect(PX, PY, PW, 3, WithAlpha(Rainbow(Now * 0.1f), 1.f));
	Rect(PX, PY + PH - 3, PW, 3, WithAlpha(Rainbow(Now * 0.1f + 0.5f), 1.f));

	Text(TEXT("SONG COMPLETE!"), W * 0.5f, PY + 18.f, 42.f, Rainbow(-Now * 0.15f, 0.6f), EAlign::Center, true, 3.f, 3.f);
	const FString Summary = Players.Num() == 0 ? FString(TEXT("Connect an instrument to play along"))
		: FString::Printf(TEXT("THE BAND HIT %d OF %d NOTES"), Hit, Judged);
	Text(Summary, W * 0.5f, PY + 92.f, 18.f, Players.Num() == 0 ? Dim : Gold, EAlign::Center, true, 0.f, 2.f);

	if (Players.Num() > 0)
	{
		const float ColNotes = PX + PW * 0.64f, ColHit = PX + PW * 0.78f, ColStreak = PX + PW - 30.f;
		float RY = PY + 142.f;
		Text(TEXT("PLAYER"), PX + 40.f, RY, 11.f, Dim, EAlign::Left, true, 0.f, 0.f);
		Text(TEXT("NOTES HIT"), ColNotes, RY, 11.f, Dim, EAlign::Right, true, 0.f, 0.f);
		Text(TEXT("SCORE"), ColHit, RY, 11.f, Dim, EAlign::Right, true, 0.f, 0.f);
		Text(TEXT("BEST STREAK"), ColStreak, RY, 11.f, Dim, EAlign::Right, true, 0.f, 0.f);
		RY += 24.f;
		for (int32 c : Players)
		{
			const FMMInstrumentState& St = States[c];
			Rect(PX + 20.f, RY, PW - 40.f, RowH - 5.f, WithAlpha(Instruments[c].Color * 0.35f, 0.45f));
			Rect(PX + 20.f, RY, 6.f, RowH - 5.f, Instruments[c].Color);
			const FString Name = St.PlayerName.IsEmpty() ? Instruments[c].Label.ToUpper() : FString::Printf(TEXT("%s   %s"), *Instruments[c].Label.ToUpper(), *St.PlayerName);
			Text(Name, PX + 40.f, RY + 4.f, FitText(Name, 16.f, 10.f, PW * 0.40f, true), TextCol, EAlign::Left, true, 0.f, 1.f);
			Text(FString::Printf(TEXT("%d / %d"), St.Perfects + St.Goods, St.Perfects + St.Goods + St.Misses), ColNotes, RY + 4.f, 16.f, TextCol, EAlign::Right, true, 0.f, 1.f);
			Text(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Accuracy(St) * 100.f)), ColHit, RY + 4.f, 16.f, Gold, EAlign::Right, true, 0.f, 1.f);
			Text(FString::FromInt(St.BestCombo), ColStreak, RY + 4.f, 16.f, TextCol, EAlign::Right, true, 0.f, 1.f);
			RY += RowH;
		}
	}
	Text(TEXT("PRESS SPACE TO PLAY AGAIN"), W * 0.5f, PY + PH - 50.f, 18.f, WithAlpha(TextCol, 0.6f + 0.4f * FMath::Sin(Now * 4.f)), EAlign::Center, true, 1.f, 2.f);
}


void AMusicMachineHUD::DrawTrackList(UMusicMachineSubsystem& MM, float W, float H)
{
	const TArray<FMMTrackInfo>& Tracks = MM.GetTracks();
	const TArray<FMMInstrumentConfig>& Instruments = UMusicMachineSettings::Get()->Instruments;
	const float Row = 17.f;
	const int32 PerCol = FMath::Max(1, FMath::FloorToInt((H - 200.f) / Row));
	const int32 Cols = FMath::Max(1, FMath::DivideAndRoundUp(Tracks.Num(), PerCol));
	Rect(40, 70, W - 80, FMath::Min(Tracks.Num(), PerCol) * Row + 70, FLinearColor(0, 0, 0, 0.88f));
	Text(TEXT("MIDI TRACKS   (set each instrument's Midi Track in Project Settings > Game > Music Machine)"), 56, 82, 13.f, TextCol, EAlign::Left, true);
	for (int32 i = 0; i < Tracks.Num(); ++i)
	{
		const FMMTrackInfo& Info = Tracks[i];
		const float X = 56 + (i / PerCol) * ((W - 112) / Cols);
		const float Y = 112 + (i % PerCol) * Row;
		FString Goes;
		FLinearColor C = Info.NoteCount ? TextCol : Dim * 0.7f;
		if (Info.Column >= 0 && Instruments.IsValidIndex(Info.Column)) { Goes = TEXT("  -> ") + Instruments[Info.Column].Label; C = Instruments[Info.Column].Color; }
		if (Info.Column == -2) Goes = TEXT("  -> split by pitch");
		Text(FString::Printf(TEXT("%2d  %s  (%d notes)%s"), Info.Index, Info.Name.IsEmpty() ? TEXT("(no name)") : *Info.Name, Info.NoteCount, *Goes),
			X, Y, 11.f, C, EAlign::Left, false, 0.f, 0.f);
	}
	if (Tracks.Num() == 0) Text(TEXT("No MIDI loaded (using the demo chart)"), 56, 112, 12.f, Dim, EAlign::Left, false);
}
