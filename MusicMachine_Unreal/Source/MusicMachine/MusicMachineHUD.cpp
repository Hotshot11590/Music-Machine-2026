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
	const FLinearColor Offline(0.85f, 0.25f, 0.35f);
	const FLinearColor PanelCol(0.06f, 0.04f, 0.13f, 0.72f);

	FLinearColor ToLinear(const FLinearColor& C)
	{
		FLinearColor Out(C.ToFColor(false));
		Out.A = C.A;
		return Out;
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

	float Accuracy(const FMMInstrumentState& S)
	{
		const int32 Judged = S.Perfects + S.Goods + S.Misses;
		return Judged > 0 ? float(S.Perfects + S.Goods) / Judged : -1.f;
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
	const FLinearColor T = ToLinear(Top), B = ToLinear(Bottom);
	TArray<FCanvasUVTri>& List = bAdditive ? AddTris : AlphaTris;
	FCanvasUVTri A, C;
	A.V0_Pos = TL; A.V1_Pos = TR; A.V2_Pos = BR;
	A.V0_Color = T; A.V1_Color = T; A.V2_Color = B;
	C.V0_Pos = TL; C.V1_Pos = BR; C.V2_Pos = BL;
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
	FCanvasTileItem Item(Center - Size * 0.5f, Tex->GetResource(), Size, ToLinear(Color));
	Item.BlendMode = bAdditive ? SE_BLEND_Additive : SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}

void AMusicMachineHUD::Star(const FVector2D& Center, float Radius, const FLinearColor& Color)
{
	const FLinearColor C = ToLinear(Color);
	FVector2D Pts[10];
	for (int32 i = 0; i < 10; ++i)
	{
		const float Ang = -HALF_PI + i * PI / 5.f;
		const float R = (i % 2 == 0) ? Radius : Radius * 0.45f;
		Pts[i] = Center + FVector2D(FMath::Cos(Ang), FMath::Sin(Ang)) * R;
	}
	for (int32 i = 0; i < 10; ++i)
	{
		FCanvasUVTri T;
		T.V0_Pos = Center; T.V1_Pos = Pts[i]; T.V2_Pos = Pts[(i + 1) % 10];
		T.V0_Color = T.V1_Color = T.V2_Color = C;
		T.V0_UV = T.V1_UV = T.V2_UV = FVector2D(0.5f, 0.5f);
		AlphaTris.Add(T);
	}
}

void AMusicMachineHUD::Arc(const FVector2D& Center, float Radius, float Thickness, float From01, float To01, const FLinearColor& Color, bool bAdditive)
{
	const int32 Segments = FMath::Max(2, FMath::CeilToInt(64 * (To01 - From01)));
	for (int32 i = 0; i < Segments; ++i)
	{
		const float A0 = -HALF_PI + TWO_PI * FMath::Lerp(From01, To01, float(i) / Segments);
		const float A1 = -HALF_PI + TWO_PI * FMath::Lerp(From01, To01, float(i + 1) / Segments);
		const FVector2D D0(FMath::Cos(A0), FMath::Sin(A0)), D1(FMath::Cos(A1), FMath::Sin(A1));
		const float Ro = Radius, Ri = Radius - Thickness;
		Quad(Center + D0 * Ro, Center + D1 * Ro, Center + D1 * Ri, Center + D0 * Ri, Color, Color, bAdditive);
	}
}

FSlateFontInfo AMusicMachineHUD::Font(float Size, bool bBold, float Outline) const
{
	FFontOutlineSettings OutlineSettings;
	if (Outline > 0.f)
	{
		OutlineSettings.OutlineSize = FMath::RoundToInt(Outline);
		OutlineSettings.OutlineColor = FLinearColor(0.02f, 0.0f, 0.06f, 1.f);
	}
	// Canvas text needs a real UFont asset behind the font info (it draws nothing otherwise).
	if (RobotoFont)
	{
		return FSlateFontInfo(RobotoFont, FMath::RoundToInt(Size), bBold ? FName(TEXT("Bold")) : FName(TEXT("Regular")), OutlineSettings);
	}
	return FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), FMath::RoundToInt(Size), OutlineSettings);
}

FVector2D AMusicMachineHUD::Measure(const FString& Str, float Size, bool bBold, float Outline) const
{
	if (FSlateApplication::IsInitialized())
	{
		const TSharedRef<FSlateFontMeasure> Measurer = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		return FVector2D(Measurer->Measure(Str, Font(Size, bBold, Outline)));
	}
	return FVector2D(Str.Len() * Size * 0.6f, Size * 1.3f);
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
	FCanvasTextItem Item(Pos, FText::FromString(Str), Font(Size, bBold, Outline), ToLinear(Color));
	if (Shadow > 0.f)
	{
		Item.EnableShadow(FLinearColor(0, 0, 0, 0.7f * Color.A), FVector2D(Shadow, Shadow));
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
	const float W = Canvas->SizeX;
	const float H = Canvas->SizeY;
	const double Now = FPlatformTime::Seconds();
	const double T = MM->GetSongTime();

	// Pulse on every beat while playing.
	float BeatPulse = 0.f;
	if (MM->IsPlaying())
	{
		const TArray<float>& Beats = MM->GetBeatTimes();
		const int32 Idx = Algo::UpperBound(Beats, (float)T) - 1;
		if (Beats.IsValidIndex(Idx)) BeatPulse = FMath::Exp(-(T - Beats[Idx]) * 7.0) * ((Idx % 4 == 0) ? 1.f : 0.55f);
	}

	// The band list sits on the right; the highway fills the rest. Columns with more inputs are wider.
	const float SideW = FMath::Clamp(W * 0.19f, 240.f, 330.f);
	const bool bSide = W >= 1000.f;
	const float AreaW = bSide ? W - SideW - 56.f : W - 32.f;
	FHighway Hw;
	Hw.Cx = bSide ? 28.f + AreaW * 0.5f : W * 0.5f;
	Hw.StrikeY = H * 0.78f;
	Hw.HorizonY = H * 0.07f;
	Hw.BaseW = FMath::Min(AreaW * 0.92f, H * 1.6f);
	const int32 Columns = FMath::Max(1, FMath::Min(S->Instruments.Num(), MM->GetStates().Num()));
	float Total = 0.f;
	Hw.Edges.Add(0.f);
	for (int32 c = 0; c < Columns; ++c)
	{
		const int32 Sub = S->Instruments.IsValidIndex(c) ? S->Instruments[c].NumDisplayLanes() : 1;
		Hw.SubLanes.Add(Sub);
		Total += 1.f + 0.55f * (Sub - 1);
		Hw.Edges.Add(Total);
	}
	for (float& E : Hw.Edges) E /= Total;
	Hw.Gap = 0.014f;

	UpdatePopups(*MM, Now);

	DrawBackground(W, H, Now, BeatPulse);
	DrawHighway(*MM, Hw, T, Now, BeatPulse);
	DrawNotes(*MM, Hw, T, Now);
	DrawStrikers(*MM, Hw, Now);

	if (bSide)
	{
		DrawRightPanel(*MM, W - 28.f - SideW, H * 0.12f, SideW, Now);
	}
	DrawTopBar(*MM, W, Now);
	DrawOverlay(*MM, W, H, Now);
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
	Tile(GlowTex, FVector2D(W * 0.12f, H * 0.32f), FVector2D(W * 0.75f, H * 0.9f), WithAlpha(Rainbow(0.83f + Drift, 0.7f, 0.55f), 0.22f + 0.1f * BeatPulse), true);
	Tile(GlowTex, FVector2D(W * 0.88f, H * 0.28f), FVector2D(W * 0.7f, H * 0.85f), WithAlpha(Rainbow(0.52f + Drift, 0.7f, 0.5f), 0.20f + 0.1f * BeatPulse), true);
	Tile(GlowTex, FVector2D(W * 0.5f, H * 0.02f), FVector2D(W * 1.1f, H * 0.45f), WithAlpha(Rainbow(0.68f + Drift, 0.6f, 0.6f), 0.25f), true);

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
		WithAlpha(Rainbow(Now * 0.05f, 0.6f, 1.f), 0.35f + 0.25f * BeatPulse), true);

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
		FLinearColor FarC = FMath::Lerp(Dark, Instruments[i].Color, 0.10f);
		FLinearColor NearC = FMath::Lerp(Dark, Instruments[i].Color, 0.24f);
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
		const FLinearColor Frame = WithAlpha(FMath::Lerp(Instruments[c].Color, White, 0.15f), 0.75f);
		Divider(Hw.ColU(c, 0.f), 2.4f, Frame);
		Divider(Hw.ColU(c, 1.f), 2.4f, Frame);
		for (int32 s = 1; s < Hw.SubLanes[c]; ++s)
		{
			Divider(Hw.ColU(c, float(s) / Hw.SubLanes[c]), 1.f, WithAlpha(Instruments[c].Color, 0.22f));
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
		FLinearColor(1, 1, 1, 0.55f + 0.4f * BeatPulse), FLinearColor(1, 1, 1, 0.55f + 0.4f * BeatPulse), true);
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
	auto GemSize = [&](float D, int32 Column)
	{
		const float GemW = Hw.SubW(D, Column) * 0.84f;
		return FVector2D(GemW, FMath::Min(GemW * 0.6f, Hw.Width(D) * 0.024f));
	};

	// Sustain trails first, under the gems
	for (int32 i : Visible)
	{
		const FMMChartNote& N = Notes[i];
		if (N.Duration < 0.25f || Instruments[N.Column].LaneMatch == EMMLaneMatch::Exact) continue;  // no trails for drums / shaker
		const bool bHit = N.Result == EMMJudgement::Perfect || N.Result == EMMJudgement::Good;
		const float D = (N.Time - T) / Look;
		const float Ds = bHit ? FMath::Max(D, 0.f) : FMath::Max(D, Hw.MinD);
		const float De = FMath::Min((N.Time + N.Duration - T) / Look, 1.f);
		if (De <= Ds) continue;
		FLinearColor C = N.Result == EMMJudgement::Miss ? FLinearColor(0.3f, 0.27f, 0.35f, 0.5f) : WithAlpha(Instruments[N.Column].Color, 0.75f);
		const bool bGlow = bHit && States[N.Column].bHeld;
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
		if (N.Result == EMMJudgement::Perfect || N.Result == EMMJudgement::Good) continue;
		const float D = (N.Time - T) / Look;
		if (D < Hw.MinD) continue;
		const float Y = Hw.Y(D);
		const float Fade = FMath::Clamp((1.f - D) / 0.15f, 0.f, 1.f);
		const bool bMiss = N.Result == EMMJudgement::Miss;
		const FLinearColor C = bMiss ? FLinearColor(0.32f, 0.28f, 0.38f, 0.65f * Fade) : WithAlpha(Instruments[N.Column].Color, Fade);
		const FVector2D Size = GemSize(D, N.Column);
		const uint32 Mask = SubMask(N);

		auto Gem = [&](const FVector2D& Pos, const FVector2D& Sz)
		{
			if (!bMiss) Tile(GlowTex, Pos, FVector2D(Sz.X * 1.7f, Sz.Y * 2.1f), WithAlpha(C * 0.55f, Fade), true);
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

	for (int32 c = 0; c < Hw.Columns(); ++c)
	{
		const FMMInstrumentConfig& Cfg = Instruments[c];
		const FMMInstrumentState& St = States[c];
		const FLinearColor Col = Cfg.Color;
		const int32 NumSub = Hw.SubLanes[c];
		const float Wd = Hw.SubW(0, c) * 0.88f;
		const FVector2D Size(Wd, FMath::Min(Wd * 0.62f, Hw.Width(0) * 0.03f));

		const float JAge = Now - St.LastJudgementTime;
		const bool bHitFx = JAge < 0.4 && (St.LastJudgement == EMMJudgement::Perfect || St.LastJudgement == EMMJudgement::Good);
		const bool bMissFx = JAge < 0.3 && St.LastJudgement == EMMJudgement::Miss;
		// Lanes the last judged note was in (bass: its buttons; open strum: all of them)
		uint32 JudgedMask = 1u << FMath::Clamp(St.LastJudgedLane, 0, NumSub - 1);
		if (Cfg.ButtonBits > 0)
		{
			JudgedMask = uint32(FMath::Max(St.LastJudgedLane, 0)) & ((1u << Cfg.ButtonBits) - 1);
			if (JudgedMask == 0) JudgedMask = (1u << Cfg.ButtonBits) - 1;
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
			Tile(RingTex, Pos, Size, WithAlpha(FMath::Lerp(Col * 0.6f, White, 0.35f * Press), 1.f));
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
				Tile(RingTex, Pos, Size * 1.05f, FLinearColor(1.f, 0.15f, 0.2f, 1.f - JAge / 0.3f));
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
				FString Name = Cfg.ButtonBits > 0 ? FString::FromInt(Sub + 1)
					: (Cfg.Lanes.IsValidIndex(Sub) ? Cfg.Lanes[Sub].Name : FString());
				float NameSize = 10.f;
				while (NameSize > 7.f && Measure(Name, NameSize, true).X > Hw.SubW(0, c) - 2.f) NameSize -= 0.5f;
				Text(Name, Pos.X, Pos.Y + Size.Y * 0.55f, NameSize,WithAlpha(FMath::Lerp(Col, White, 0.4f), 0.9f), EAlign::Center, true, 0.f, 1.f);
			}
		}

		// Judgement word rising above the column
		const float Cx = Hw.ColX(0, c);
		const float Unit = Hw.Width(0) * 0.05f;
		if (JAge < 0.7 && St.LastJudgement != EMMJudgement::None)
		{
			const float A = 1.f - JAge / 0.7f;
			const float Pop = 1.f + 0.35f * FMath::Max(0.f, 1.f - JAge * 8.f);
			Text(JudgementText(St.LastJudgement), Cx, Hw.StrikeY - Unit * 1.3f - JAge * 50.f, 15.f * Pop,
				WithAlpha(JudgementColor(St.LastJudgement), A), EAlign::Center, true, 1.f, 0.f);
		}

		// Name plate under the column: the instrument on a bar of its color, the player's name below.
		const bool bOnline = Now - St.LastSeen < 3.0;
		const float PlateY = Hw.StrikeY + Size.Y * 0.55f + (NumSub > 1 ? 17.f : 4.f);
		float PlateW = FMath::Max(Hw.ColW(0, c) * 0.94f, 40.f);
		const float PlateH = 22.f;
		const FString Label = Cfg.Label.ToUpper();
		float LabelSize = 14.f;
		while (LabelSize > 8.f && Measure(Label, LabelSize, true).X > PlateW - 6.f) LabelSize -= 0.5f;
		// A narrow column's plate may reach into the gutters so the whole name shows.
		PlateW = FMath::Max(PlateW, FMath::Min(Measure(Label, LabelSize, true).X + 6.f, Hw.ColW(0, c) + Hw.Width(0) * Hw.Gap));
		// Pulses when it just connected, flashes on a hit.
		const float Joined = (float)FMath::Clamp(1.0 - (Now - St.ConnectedTime) / 2.0, 0.0, 1.0);
		const float Flash = FMath::Max((float)FMath::Clamp(1.0 - (Now - St.LastHit) / 0.25, 0.0, 1.0),
			Joined * (0.5f + 0.5f * FMath::Sin((float)(Now - St.ConnectedTime) * 14.f)));
		if (Joined > 0.f) Tile(GlowTex, FVector2D(Cx, PlateY + PlateH * 0.5f), FVector2D(PlateW * 1.6f, PlateH * 4.f), WithAlpha(Col, Joined), true);
		Rect(Cx - PlateW * 0.5f, PlateY, PlateW, PlateH, WithAlpha(FMath::Lerp(Col * 0.85f, White, 0.35f * Flash), bOnline ? 1.f : 0.55f));
		Rect(Cx - PlateW * 0.5f, PlateY, PlateW, 2.f, WithAlpha(White, 0.35f));
		FlushShapes();
		Text(Label, Cx, PlateY + (PlateH - LabelSize * 1.25f) * 0.5f, LabelSize, FLinearColor(0.04f, 0.02f, 0.08f), EAlign::Center, true, 0.f, 0.f);

		FString Who = !St.PlayerName.IsEmpty() ? St.PlayerName : (bOnline ? FString(TEXT("connected")) : FString(TEXT("no player")));
		float WhoSize = 11.f;
		while (WhoSize > 8.f && Measure(Who, WhoSize, false).X > PlateW + 10.f) WhoSize -= 1.f;
		Text(Who, Cx + 6.f, PlateY + PlateH + 3.f, WhoSize, bOnline ? FMath::Lerp(Col, White, 0.5f) : Dim * 0.8f, EAlign::Center, false, 0.f, 1.f);
		const float WhoW = Measure(Who, WhoSize, false).X;
		const FVector2D Dot(Cx + 6.f - WhoW * 0.5f - 8.f, PlateY + PlateH + 3.f + WhoSize * 0.65f);
		Tile(DiscTex, Dot, FVector2D(7, 7), bOnline ? Online : Offline);
		if (bOnline) Tile(GlowTex, Dot, FVector2D(18, 18), WithAlpha(Online, 0.6f), true);
	}
}

// ================================================================ side panels

void AMusicMachineHUD::DrawRightPanel(UMusicMachineSubsystem& MM, float X, float Y, float W, double Now)
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	const TArray<FMMInstrumentConfig>& Instruments = S->Instruments;
	const TArray<FMMInstrumentState>& States = MM.GetStates();

	Text(TEXT("NOW PLAYING"), X, Y, 12.f, Dim, EAlign::Left, true);
	Text(S->SongTitle, X, Y + 16.f, 26.f, TextCol, EAlign::Left, true, 2.f, 2.f);
	Text(S->SongArtist, X, Y + 52.f, 14.f, Dim, EAlign::Left, false);

	Text(TEXT("THE BAND"), X, Y + 92.f, 12.f, Dim, EAlign::Left, true);
	const float RowH = 40.f;
	float RY = Y + 112.f;
	for (int32 c = 0; c < FMath::Min(Instruments.Num(), States.Num()); ++c)
	{
		const FMMInstrumentConfig& Cfg = Instruments[c];
		const FMMInstrumentState& St = States[c];
		const bool bOnline = Now - St.LastSeen < 3.0;
		const float Flash = FMath::Clamp(1.0 - (Now - St.LastHit) / 0.25, 0.0, 1.0);

		Rect(X, RY, W, RowH - 4.f, FMath::Lerp(PanelCol, WithAlpha(Cfg.Color * 0.35f, 0.8f), Flash));
		Rect(X, RY, 5.f, RowH - 4.f, Cfg.Color);
		Text(Cfg.Label, X + 14.f, RY + 2.f, 14.f, TextCol, EAlign::Left, true);
		FString Who = !St.PlayerName.IsEmpty() ? St.PlayerName : (bOnline ? FString(TEXT("connected")) : FString(TEXT("waiting for player")));
		if (bOnline)
		{
			// How it's connected: the board itself on Wi-Fi, a laptop sketch, or both.
			const bool bBoard = St.IsBoardOnline(Now), bSketch = St.IsSketchOnline(Now);
			Who += bBoard && bSketch ? TEXT("  - Wi-Fi + laptop") : bBoard ? TEXT("  - Wi-Fi") : bSketch ? TEXT("  - laptop") : TEXT("");
			if (MM.IsPartMuted(c)) Who += TEXT("  - plays the part");
		}
		Text(Who, X + 14.f, RY + 19.f, 10.f, bOnline ? Dim : Dim * 0.7f, EAlign::Left, false, 0.f, 0.f);

		Tile(DiscTex, FVector2D(X + W - 14.f, RY + RowH * 0.5f - 2.f), FVector2D(8, 8), bOnline ? Online : Offline);
		RY += RowH;
	}

	// Music and note speed
	RY += 14.f;
	Text(!MM.IsMusicOn() ? TEXT("MUSIC  OFF") : MM.IsMusicLoading() ? TEXT("MUSIC  LOADING...") : TEXT("MUSIC  ON"), X, RY, 12.f, MM.IsMusicOn() ? Online : Dim, EAlign::Left, true);
	Text(TEXT("M to toggle"), X + W, RY, 11.f, Dim, EAlign::Right, false, 0.f, 0.f);
	RY += 22.f;
	const float Look = MM.GetLookahead();
	const TCHAR* Speed = Look >= 5.5f ? TEXT("very slow") : Look >= 3.5f ? TEXT("slow") : Look >= 2.4f ? TEXT("normal") : TEXT("fast");
	Text(FString::Printf(TEXT("NOTE SPEED  %s"), Speed), X, RY, 12.f, TextCol, EAlign::Left, true);
	Text(TEXT("-  slower    =  faster"), X + W, RY, 11.f, Dim, EAlign::Right, false, 0.f, 0.f);
	RY += 30.f;
	Text(TEXT("SPACE start / stop    R restart"), X, RY, 11.f, Dim, EAlign::Left, false, 0.f, 0.f);
	Text(UMusicMachineSubsystem::HasPractice() ? TEXT("T tracks    TAB practice on the keyboard") : TEXT("T tracks    1-9 test an instrument"),
		X, RY + 16.f, 11.f, Dim, EAlign::Left, false, 0.f, 0.f);
	FlushShapes();
}

void AMusicMachineHUD::DrawTopBar(UMusicMachineSubsystem& MM, float W, double Now)
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	const double T = MM.GetSongTime();
	const float Len = FMath::Max(MM.GetSongLength(), 1.f);
	const float Progress = FMath::Clamp(T / Len, 0.0, 1.0);

	Rect(0, 0, W, 6, FLinearColor(0.1f, 0.08f, 0.2f, 0.9f));
	const int32 Steps = 32;
	for (int32 i = 0; i < Steps; ++i)
	{
		const float F0 = Progress * i / Steps, F1 = Progress * (i + 1) / Steps;
		Rect(W * F0, 0, W * (F1 - F0) + 1, 6, Rainbow(F0 * 2.f - Now * 0.1f));
	}

	Text(TEXT("MUSIC MACHINE"), 28.f, 18.f, 18.f, TextCol, EAlign::Left, true, 2.f, 2.f);
	Text(FString::Printf(TEXT("%s / %s"), *FormatTime(T), *FormatTime(Len)), W * 0.5f, 16.f, 16.f, TextCol, EAlign::Center, true, 1.f, 2.f);
	// The hotspot can come on after the game starts, so look again now and then.
	if (Now >= NextIpCheck)
	{
		NextIpCheck = Now + 5.0;
		UpdateLocalIp();
	}
	Text(FString::Printf(TEXT("SEND TO  %s : %d"), *LocalIp, S->OscPort), W - 28.f, 16.f, 13.f, TextCol, EAlign::Right, true);
	const FString Net = bLocalIpIsHotspot
		? FString::Printf(TEXT("%s hotspot on  -  %s"), *S->WifiName, *MM.GetNetworkStatus())
		: MM.GetNetworkStatus();
	Text(Net, W - 28.f, 36.f, 11.f, bLocalIpIsHotspot ? Online : Dim, EAlign::Right, false, 0.f, 0.f);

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

void AMusicMachineHUD::DrawOverlay(UMusicMachineSubsystem& MM, float W, float H, double Now)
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
		Tile(GlowTex, FVector2D(W * 0.5f, PY + 22.f), FVector2D(520.f, 110.f), WithAlpha(P.Color * 0.5f, A * 0.7f), true);
		Text(P.Text, W * 0.5f, PY, 30.f * Pop, WithAlpha(P.Color, A), EAlign::Center, true, 2.f, 3.f);
		PY += 56.f;
	}

	if (MM.IsPlaying())
	{
		if (T < StartAt)
		{
			const float Left = StartAt - T;
			const int32 Count = FMath::CeilToInt(Left);
			const float Frac = Left - (Count - 1);  // 1 -> 0 within each second
			Text(TEXT("GET READY"), W * 0.5f, H * 0.30f, 24.f, TextCol, EAlign::Center, true, 2.f, 2.f);
			Tile(GlowTex, FVector2D(W * 0.5f, H * 0.46f), FVector2D(380, 380) * (0.7f + 0.5f * Frac), WithAlpha(Rainbow(Count * 0.18f), 0.6f * Frac), true);
			Text(FString::FromInt(Count), W * 0.5f, H * 0.46f - 80.f * (0.8f + 0.4f * Frac), 110.f * (0.8f + 0.4f * Frac),
				WithAlpha(Rainbow(Count * 0.18f, 0.5f), FMath::Min(1.f, Frac * 3.f)), EAlign::Center, true, 4.f, 4.f);
		}
		else if (T - StartAt < 0.8)
		{
			const float Age = T - StartAt;
			Text(TEXT("ROCK!"), W * 0.5f, H * 0.38f - Age * 40.f, 96.f * (1.f + Age * 0.5f), WithAlpha(Gold, 1.f - Age / 0.8f), EAlign::Center, true, 4.f, 4.f);
		}
	}
	else if (MM.IsFinished())
	{
		DrawResults(MM, W, H, Now);
	}
	else
	{
		// Title card
		Quad(FVector2D(0, H * 0.24f), FVector2D(W, H * 0.24f), FVector2D(W, H * 0.62f), FVector2D(0, H * 0.62f),
			FLinearColor(0.02f, 0.01f, 0.05f, 0.0f), FLinearColor(0.02f, 0.01f, 0.05f, 0.0f));
		Rect(0, H * 0.27f, W, H * 0.30f, FLinearColor(0.02f, 0.01f, 0.06f, 0.72f));
		Rect(0, H * 0.27f, W, 2, WithAlpha(Rainbow(Now * 0.1f), 0.8f), true);
		Rect(0, H * 0.57f - 2, W, 2, WithAlpha(Rainbow(Now * 0.1f + 0.5f), 0.8f), true);

		// Title with each letter in its own rainbow color
		const FString Title = S->SongTitle.ToUpper();
		const float Size = 64.f;
		const float TotalW = Measure(Title, Size, true, 3.f).X;
		float LX = W * 0.5f - TotalW * 0.5f;
		for (int32 i = 0; i < Title.Len(); ++i)
		{
			const FString Ch = Title.Mid(i, 1);
			const float Bob = 6.f * FMath::Sin(Now * 3.f + i * 0.5f);
			Text(Ch, LX, H * 0.30f + Bob, Size, Rainbow(i * 0.08f - Now * 0.15f, 0.7f), EAlign::Left, true, 3.f, 4.f);
			LX += Measure(Ch, Size, true, 3.f).X;
		}
		Text(S->SongArtist.ToUpper(), W * 0.5f, H * 0.30f + 86.f, 18.f, Dim, EAlign::Center, true, 0.f, 2.f);
		const float Blink = 0.55f + 0.45f * FMath::Sin(Now * 4.f);
		Text(TEXT("PRESS SPACE TO START"), W * 0.5f, H * 0.30f + 130.f, 26.f, WithAlpha(Gold, Blink), EAlign::Center, true, 2.f, 3.f);
		const int32 Practice = MM.GetPracticeColumn();
		if (S->Instruments.IsValidIndex(Practice))
		{
			const FMMInstrumentConfig& Cfg = S->Instruments[Practice];
			const FString How = Cfg.ButtonBits > 0 ? FString(TEXT("hold A S D, strum with J"))
				: Cfg.NumLanes() == 1 ? FString(TEXT("play it with A"))
				: FString::Printf(TEXT("play it with the keys A to %s"), *FString(TEXT("ASDFGHJ")).Mid(FMath::Min(Cfg.NumLanes(), 7) - 1, 1));
			Text(FString::Printf(TEXT("PRACTICE  %s:  %s    TAB next instrument"), *Cfg.Label.ToUpper(), *How),
				W * 0.5f, H * 0.30f + 170.f, 15.f, FMath::Lerp(Cfg.Color, White, 0.4f), EAlign::Center, true, 0.f, 1.f);
		}
		else if (UMusicMachineSubsystem::HasPractice())
		{
			Text(TEXT("No board?  Press TAB to play an instrument on the keyboard"), W * 0.5f, H * 0.30f + 170.f, 15.f, TextCol, EAlign::Center, true, 0.f, 1.f);
		}
		else
		{
			Text(TEXT("Keys 1-9 test an instrument    - and = change the note speed"), W * 0.5f, H * 0.30f + 172.f, 13.f, Dim, EAlign::Center, false, 0.f, 0.f);
		}
		DrawConnectHelp(MM, W, H, Now);
	}

	// "DRUMS CONNECTED!" banners, one per instrument that just joined
	{
		const TArray<FMMInstrumentConfig>& Instruments = S->Instruments;
		const TArray<FMMInstrumentState>& States = MM.GetStates();
		float BY = H * 0.135f;
		for (int32 c = 0; c < FMath::Min(Instruments.Num(), States.Num()); ++c)
		{
			const double Age = Now - States[c].ConnectedTime;
			if (Age < 0.0 || Age > 3.0) continue;
			const float In = FMath::Clamp((float)Age / 0.15f, 0.f, 1.f);
			const float A = FMath::Clamp((3.f - (float)Age) / 0.4f, 0.f, 1.f) * In;
			const float Pop = 1.f + 0.25f * FMath::Max(0.f, 1.f - (float)Age * 5.f);
			const FString Big = Instruments[c].Label.ToUpper() + TEXT("  CONNECTED!");
			const FString Small = States[c].PlayerName.IsEmpty() ? FString() : States[c].PlayerName;
			const float Size = 26.f * Pop;
			const float BW = Measure(Big, Size, true).X + 48.f, BH = Small.IsEmpty() ? 44.f : 62.f;
			Tile(GlowTex, FVector2D(W * 0.5f, BY + BH * 0.5f), FVector2D(BW * 1.5f, BH * 3.f), WithAlpha(Instruments[c].Color, 0.7f * A), true);
			Rect(W * 0.5f - BW * 0.5f, BY, BW, BH, WithAlpha(Instruments[c].Color, 0.95f * A));
			Rect(W * 0.5f - BW * 0.5f, BY, BW, 3.f, WithAlpha(White, 0.5f * A));
			FlushShapes();
			Text(Big, W * 0.5f, BY + 6.f, Size, WithAlpha(FLinearColor(0.04f, 0.02f, 0.08f), A), EAlign::Center, true, 0.f, 0.f);
			if (!Small.IsEmpty()) Text(Small, W * 0.5f, BY + 38.f, 14.f, WithAlpha(FLinearColor(0.04f, 0.02f, 0.08f), A * 0.85f), EAlign::Center, false, 0.f, 0.f);
			BY += BH + 8.f;
		}
	}

	// Instruments sending an id that isn't in the list
	float UY = H - 60.f;
	for (const TPair<FString, double>& Unknown : MM.GetUnknownInstruments())
	{
		if (Now - Unknown.Value > 10.0) continue;
		Text(FString::Printf(TEXT("Unknown instrument %s (check MM_INSTRUMENT)"), *Unknown.Key), W * 0.5f, UY, 13.f, FLinearColor(1.f, 0.45f, 0.5f), EAlign::Center, true);
		UY -= 20.f;
	}
	FlushShapes();
}

void AMusicMachineHUD::DrawConnectHelp(UMusicMachineSubsystem& MM, float W, float H, double Now)
{
	const UMusicMachineSettings* S = UMusicMachineSettings::Get();
	if (FirstDrawTime < 0.0) FirstDrawTime = Now;

	int32 Connected = 0;
	for (const FMMInstrumentState& St : MM.GetStates()) if (Now - St.LastSeen < 3.0) Connected++;

	const float PW = FMath::Min(W * 0.56f, 820.f), PH = 104.f;
	const float PX = W * 0.5f - PW * 0.5f, PY = H * 0.595f;
	Rect(PX, PY, PW, PH, FLinearColor(0.03f, 0.02f, 0.08f, 0.85f));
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
		Text(FString::FromInt(i + 1), Dot.X, Dot.Y - 10.f, 16.f, FLinearColor(0.04f, 0.02f, 0.08f), EAlign::Center, true, 0.f, 0.f);
		const float TextW = StepW - 46.f;
		float TS = 16.f, SS = 12.f;
		while (TS > 11.f && Measure(Steps[i].Title, TS, true).X > TextW) TS -= 0.5f;
		while (SS > 9.f && Measure(Steps[i].Sub, SS, false).X > TextW) SS -= 0.5f;
		Text(Steps[i].Title, SX + 40.f, SY + 2.f, TS, i == 0 ? Gold : TextCol, EAlign::Left, true, 0.f, 1.f);
		Text(Steps[i].Sub, SX + 40.f, SY + 24.f, SS, i == 0 ? Gold * 0.85f : Dim, EAlign::Left, i == 0, 0.f, 0.f);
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
		float HS = 14.f;
		while (HS > 10.f && Measure(Hint, HS, true).X > PW - 24.f) HS -= 0.5f;
		Rect(PX, PY + PH, PW, HS + 16.f, FLinearColor(0.25f, 0.03f, 0.06f, 0.9f));
		FlushShapes();
		Text(Hint, W * 0.5f, PY + PH + 7.f, HS, WithAlpha(FLinearColor(1.f, 0.78f, 0.7f), A), EAlign::Center, true, 0.f, 0.f);
	}
}

void AMusicMachineHUD::DrawResults(UMusicMachineSubsystem& MM, float W, float H, double Now)
{
	const TArray<FMMInstrumentConfig>& Instruments = UMusicMachineSettings::Get()->Instruments;
	const TArray<FMMInstrumentState>& States = MM.GetStates();

	int32 Hit = 0, Judged = 0;
	for (const FMMInstrumentState& St : States) { Hit += St.Perfects + St.Goods; Judged += St.Perfects + St.Goods + St.Misses; }
	const float Acc = Judged > 0 ? float(Hit) / Judged : 0.f;

	const float PW = FMath::Min(760.f, W - 80.f), PH = 100.f + States.Num() * 26.f + 150.f;
	const float PX = W * 0.5f - PW * 0.5f, PY = FMath::Max(60.f, H * 0.5f - PH * 0.5f);
	Rect(PX, PY, PW, PH, FLinearColor(0.03f, 0.02f, 0.08f, 0.93f));
	Rect(PX, PY, PW, 3, WithAlpha(Rainbow(Now * 0.1f), 1.f));
	Rect(PX, PY + PH - 3, PW, 3, WithAlpha(Rainbow(Now * 0.1f + 0.5f), 1.f));

	Text(TEXT("SONG COMPLETE!"), W * 0.5f, PY + 18.f, 40.f, Rainbow(-Now * 0.15f, 0.6f), EAlign::Center, true, 3.f, 3.f);
	FlushShapes();
	Text(FString::Printf(TEXT("THE BAND HIT %d OF %d NOTES"), Hit, Judged),
		W * 0.5f, PY + 80.f, 15.f, Gold, EAlign::Center, true, 1.f, 2.f);

	float RY = PY + 124.f;
	Text(TEXT("PLAYER"), PX + 30.f, RY, 11.f, Dim, EAlign::Left, true);
	Text(TEXT("NOTES HIT"), PX + PW * 0.62f, RY, 11.f, Dim, EAlign::Right, true);
	Text(TEXT("HIT"), PX + PW * 0.78f, RY, 11.f, Dim, EAlign::Right, true);
	Text(TEXT("BEST STREAK"), PX + PW - 30.f, RY, 11.f, Dim, EAlign::Right, true);
	RY += 22.f;
	for (int32 c = 0; c < FMath::Min(Instruments.Num(), States.Num()); ++c)
	{
		const FMMInstrumentState& St = States[c];
		Rect(PX + 20.f, RY + 3.f, 5.f, 16.f, Instruments[c].Color);
		const FString Name = St.PlayerName.IsEmpty() ? Instruments[c].Label : FString::Printf(TEXT("%s  (%s)"), *Instruments[c].Label, *St.PlayerName);
		Text(Name, PX + 32.f, RY, 14.f, TextCol, EAlign::Left, true, 0.f, 1.f);
		Text(FString::Printf(TEXT("%d / %d"), St.Perfects + St.Goods, St.Perfects + St.Goods + St.Misses), PX + PW * 0.62f, RY, 14.f, TextCol, EAlign::Right, true, 0.f, 1.f);
		const float A = Accuracy(St);
		Text(A >= 0.f ? FString::Printf(TEXT("%d%%"), FMath::RoundToInt(A * 100.f)) : FString(TEXT("--")), PX + PW * 0.78f, RY, 14.f, TextCol, EAlign::Right, true, 0.f, 1.f);
		Text(FString::FromInt(St.BestCombo), PX + PW - 30.f, RY, 14.f, TextCol, EAlign::Right, true, 0.f, 1.f);
		RY += 26.f;
	}
	Text(TEXT("PRESS SPACE TO PLAY AGAIN"), W * 0.5f, PY + PH - 44.f, 18.f, WithAlpha(TextCol, 0.6f + 0.4f * FMath::Sin(Now * 4.f)), EAlign::Center, true, 1.f, 2.f);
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
