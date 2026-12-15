// Skid Patrol 2219

#include "Capture/SkidGifWriter.h"
#include "Capture/SkidCaptureConstants.h"

namespace
{
	constexpr int32 ClearCode = 256;
	constexpr int32 EndCode = 257;
	constexpr int32 FirstFreeCode = 258;
	constexpr int32 MaxCodes = 4096;
	constexpr int32 MinCodeSize = 8;
	constexpr uint16 NoEntry = 0xFFFF;

	/** Bit width for a code when the largest code that may be read is MaxCode. Starts at 9, grows to 12. */
	int32 BitsFor(int32 MaxCode)
	{
		int32 Bits = MinCodeSize + 1;
		while (Bits < 12 && MaxCode >= (1 << Bits))
		{
			++Bits;
		}
		return Bits;
	}

	void AppendU16(TArray<uint8>& Out, int32 Value)
	{
		Out.Add(static_cast<uint8>(Value & 0xFF));
		Out.Add(static_cast<uint8>((Value >> 8) & 0xFF));
	}

	/**
	 * LZW-compresses palette indices into Out, LSB-first. Code width follows the decoder: a decoder that has
	 * defined entries up to N-1 reads codes of BitsFor(N-1) bits. The table is cleared when it fills.
	 */
	void LzwEncode(TConstArrayView<uint8> Indices, TArray<uint8>& Out)
	{
		TArray<uint16> Table;
		Table.Init(NoEntry, MaxCodes * 256);

		uint32 BitBuffer = 0;
		int32 BitCount = 0;
		auto Emit = [&Out, &BitBuffer, &BitCount](int32 Code, int32 Bits)
		{
			BitBuffer |= static_cast<uint32>(Code) << BitCount;
			BitCount += Bits;
			while (BitCount >= 8)
			{
				Out.Add(static_cast<uint8>(BitBuffer & 0xFF));
				BitBuffer >>= 8;
				BitCount -= 8;
			}
		};

		int32 NextCode = FirstFreeCode;
		Emit(ClearCode, BitsFor(NextCode - 1));

		if (Indices.Num() > 0)
		{
			int32 Prefix = Indices[0];
			for (int32 Index = 1; Index < Indices.Num(); ++Index)
			{
				const uint8 Symbol = Indices[Index];
				const int32 Key = Prefix * 256 + Symbol;
				if (Table[Key] != NoEntry)
				{
					Prefix = Table[Key];
					continue;
				}

				Emit(Prefix, BitsFor(NextCode - 1));
				Table[Key] = static_cast<uint16>(NextCode);
				++NextCode;
				if (NextCode == MaxCodes)
				{
					Emit(ClearCode, BitsFor(NextCode - 1));
					Table.Init(NoEntry, MaxCodes * 256);
					NextCode = FirstFreeCode;
				}
				Prefix = Symbol;
			}
			Emit(Prefix, BitsFor(NextCode - 1));
		}

		Emit(EndCode, BitsFor(NextCode));
		if (BitCount > 0)
		{
			Out.Add(static_cast<uint8>(BitBuffer & 0xFF));
		}
	}

	void AppendSubBlocks(const TArray<uint8>& Data, TArray<uint8>& Out)
	{
		int32 Position = 0;
		while (Position < Data.Num())
		{
			const int32 Chunk = FMath::Min(255, Data.Num() - Position);
			Out.Add(static_cast<uint8>(Chunk));
			Out.Append(&Data[Position], Chunk);
			Position += Chunk;
		}
		Out.Add(0);
	}
}

uint8 FSkidGifWriter::PaletteIndex(FColor Color)
{
	const int32 RedLevel = (Color.R * 5 + 127) / 255;
	const int32 GreenLevel = (Color.G * 6 + 127) / 255;
	const int32 BlueLevel = (Color.B * 5 + 127) / 255;
	return static_cast<uint8>(RedLevel * 42 + GreenLevel * 6 + BlueLevel);
}

bool FSkidGifWriter::Fail(const TCHAR* Message, FString& OutError)
{
	bFailed = true;
	Error = Message;
	OutError = Error;
	return false;
}

bool FSkidGifWriter::Begin(int32 Width, int32 Height, int32 DelayCs, FString& OutError)
{
	if (bBegun || bFailed)
	{
		return Fail(TEXT("GIF writer already begun"), OutError);
	}
	if (Width < 1 || Width > SkidCapture::GifMaxWidth)
	{
		return Fail(TEXT("GIF width exceeds 640 or is not positive"), OutError);
	}
	if (Height < 1 || Height > SkidCapture::GifMaxHeight)
	{
		return Fail(TEXT("GIF height exceeds 360 or is not positive"), OutError);
	}
	if (DelayCs < SkidCapture::GifDelayCs)
	{
		return Fail(TEXT("GIF delay under 9 cs plays faster than 11.1 fps"), OutError);
	}
	if (DelayCs > 65535)
	{
		return Fail(TEXT("GIF delay does not fit in 16 bits"), OutError);
	}

	ImageWidth = Width;
	ImageHeight = Height;
	Delay = DelayCs;
	bBegun = true;

	// Header, logical screen descriptor (global table of 256 entries, background 0), palette.
	Output.Reset();
	const uint8 Header[] = {'G', 'I', 'F', '8', '9', 'a'};
	Output.Append(Header, UE_ARRAY_COUNT(Header));
	AppendU16(Output, Width);
	AppendU16(Output, Height);
	Output.Add(0xF7);
	Output.Add(0);
	Output.Add(0);

	for (int32 Index = 0; Index < 256; ++Index)
	{
		if (Index < 252)
		{
			const int32 RedLevel = Index / 42;
			const int32 GreenLevel = (Index / 6) % 7;
			const int32 BlueLevel = Index % 6;
			Output.Add(static_cast<uint8>(RedLevel * 255 / 5));
			Output.Add(static_cast<uint8>(GreenLevel * 255 / 6));
			Output.Add(static_cast<uint8>(BlueLevel * 255 / 5));
		}
		else
		{
			Output.Add(0);
			Output.Add(0);
			Output.Add(0);
		}
	}

	// NETSCAPE2.0 application extension: loop forever.
	const uint8 Netscape[] = {
		0x21,
		0xFF,
		0x0B,
		'N',
		'E',
		'T',
		'S',
		'C',
		'A',
		'P',
		'E',
		'2',
		'.',
		'0',
		0x03,
		0x01,
		0x00,
		0x00,
		0x00,
	};
	Output.Append(Netscape, UE_ARRAY_COUNT(Netscape));

	return true;
}

bool FSkidGifWriter::AddFrame(TConstArrayView<FColor> Pixels, FString& OutError)
{
	if (bFailed)
	{
		OutError = Error;
		return false;
	}
	if (!bBegun)
	{
		return Fail(TEXT("GIF writer has not begun"), OutError);
	}
	if (FrameCount >= SkidCapture::GifMaxFrames)
	{
		return Fail(TEXT("GIF has more than 48 frames"), OutError);
	}
	const int32 Expected = ImageWidth * ImageHeight;
	if (Pixels.Num() != Expected)
	{
		return Fail(*FString::Printf(TEXT("GIF frame has %d pixels, expected %d"), Pixels.Num(), Expected), OutError);
	}

	TArray<uint8> Indices;
	Indices.SetNumUninitialized(Expected);
	for (int32 Index = 0; Index < Expected; ++Index)
	{
		Indices[Index] = PaletteIndex(Pixels[Index]);
	}

	TArray<uint8> Compressed;
	LzwEncode(Indices, Compressed);

	// Graphic control extension: disposal 1 (leave in place), no transparency, delay in centiseconds.
	Output.Add(0x21);
	Output.Add(0xF9);
	Output.Add(0x04);
	Output.Add(0x04);
	AppendU16(Output, Delay);
	Output.Add(0);
	Output.Add(0);

	// Image descriptor: full frame, local table none, not interlaced.
	Output.Add(0x2C);
	AppendU16(Output, 0);
	AppendU16(Output, 0);
	AppendU16(Output, ImageWidth);
	AppendU16(Output, ImageHeight);
	Output.Add(0);

	Output.Add(MinCodeSize);
	AppendSubBlocks(Compressed, Output);

	++FrameCount;
	return true;
}

TArray<uint8> FSkidGifWriter::Finish()
{
	if (bFailed || !bBegun || FrameCount == 0)
	{
		if (!bFailed)
		{
			bFailed = true;
			Error = TEXT("GIF has no frames");
		}
		return TArray<uint8>();
	}

	Output.Add(0x3B);
	TArray<uint8> Result = MoveTemp(Output);
	Output.Reset();
	return Result;
}
