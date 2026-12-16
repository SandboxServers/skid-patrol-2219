// Skid Patrol 2219

#include "Capture/SkidCaptureImage.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"

namespace SkidCapture
{
	bool IsSafeName(FStringView Name)
	{
		if (Name.IsEmpty() || Name.Len() > 40)
		{
			return false;
		}
		for (const TCHAR C : Name)
		{
			const bool bOk = (C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('-');
			if (!bOk)
			{
				return false;
			}
		}
		return true;
	}

	bool BoxDownscale(TConstArrayView<FColor> Source, FIntPoint SourceSize, int32 DstWidth, TArray<FColor>& OutPixels, FIntPoint& OutSize)
	{
		if (SourceSize.X <= 0 || SourceSize.Y <= 0 || DstWidth <= 0 || DstWidth > SourceSize.X)
		{
			return false;
		}
		if (Source.Num() != SourceSize.X * SourceSize.Y)
		{
			return false;
		}

		const int32 DstHeight = FMath::Max(1, static_cast<int32>(static_cast<int64>(SourceSize.Y) * DstWidth / SourceSize.X));
		OutSize = FIntPoint(DstWidth, DstHeight);
		OutPixels.SetNumUninitialized(DstWidth * DstHeight);

		for (int32 Y = 0; Y < DstHeight; ++Y)
		{
			const int32 Y0 = static_cast<int32>(static_cast<int64>(Y) * SourceSize.Y / DstHeight);
			const int32 Y1 = FMath::Max(Y0 + 1, static_cast<int32>(static_cast<int64>(Y + 1) * SourceSize.Y / DstHeight));
			for (int32 X = 0; X < DstWidth; ++X)
			{
				const int32 X0 = static_cast<int32>(static_cast<int64>(X) * SourceSize.X / DstWidth);
				const int32 X1 = FMath::Max(X0 + 1, static_cast<int32>(static_cast<int64>(X + 1) * SourceSize.X / DstWidth));

				int64 SumR = 0, SumG = 0, SumB = 0, SumA = 0, Count = 0;
				for (int32 SY = Y0; SY < Y1; ++SY)
				{
					for (int32 SX = X0; SX < X1; ++SX)
					{
						const FColor& C = Source[SY * SourceSize.X + SX];
						SumR += C.R; SumG += C.G; SumB += C.B; SumA += C.A;
						++Count;
					}
				}
				OutPixels[Y * DstWidth + X] = FColor(
					static_cast<uint8>(SumR / Count),
					static_cast<uint8>(SumG / Count),
					static_cast<uint8>(SumB / Count),
					static_cast<uint8>(SumA / Count));
			}
		}
		return true;
	}

	bool EncodePng(TConstArrayView<FColor> Pixels, FIntPoint Size, TArray<uint8>& OutPng, FString& OutError)
	{
		if (Size.X <= 0 || Size.Y <= 0 || Pixels.Num() != Size.X * Size.Y)
		{
			OutError = TEXT("pixel buffer does not match the image size");
			return false;
		}

		IImageWrapperModule& ImageModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		TSharedPtr<IImageWrapper> Wrapper = ImageModule.CreateImageWrapper(EImageFormat::PNG);
		if (!Wrapper.IsValid() || !Wrapper->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), Size.X, Size.Y, ERGBFormat::BGRA, 8))
		{
			OutError = TEXT("PNG encoder rejected the pixels");
			return false;
		}

		const TArray64<uint8>& Compressed = Wrapper->GetCompressed(0);
		if (Compressed.Num() == 0)
		{
			OutError = TEXT("PNG encoder produced no bytes");
			return false;
		}
		OutPng.Reset();
		OutPng.Append(Compressed.GetData(), static_cast<int32>(Compressed.Num()));
		return true;
	}
}
