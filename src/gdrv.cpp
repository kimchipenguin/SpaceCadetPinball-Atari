#include "pch.h"
#include "gdrv.h"

#include "GroupData.h"
#include "partman.h"
#include "pb.h"
#include "score.h"
#include "winmain.h"
#include "TTextBox.h"
#include "fullscrn.h"
#include "render.h"
#include "plat.h"

ColorRgba gdrv::current_palette[256]{};
bool gdrv::transparent[256]{};

gdrv_bitmap8::gdrv_bitmap8(int width, int height) : gdrv_bitmap8(width, height, true, true)
{
}

gdrv_bitmap8::gdrv_bitmap8(int width, int height, bool indexed) : gdrv_bitmap8(width, height, indexed, true)
{
}

gdrv_bitmap8::gdrv_bitmap8(int width, int height, bool indexed, bool bmpBuff)
{
	assertm(width >= 0 && height >= 0, "Negative bitmap8 dimensions");

	Width = width;
	Height = height;
	Stride = width;
	IndexedStride = width;
	BitmapType = BitmapTypes::DibBitmap;
	IndexedBmpPtr = nullptr;
	BmpBufPtr1 = nullptr;
	XPosition = 0;
	YPosition = 0;
	Resolution = 0;
	Converted = false;

	// Port: one 8-bit buffer per bitmap. Indexed bitmaps get their top-down
	// copy in gdrv::ApplyPalette, plain ones are drawn into directly.
	if (indexed)
		IndexedBmpPtr = new char[Height * IndexedStride];
	else if (bmpBuff)
	{
		BmpBufPtr1 = new uint8_t[Height * Stride];
		Converted = true;
	}
}

gdrv_bitmap8::gdrv_bitmap8(const dat8BitBmpHeader& header)
{
	assertm(header.Width >= 0 && header.Height >= 0, "Negative bitmap8 dimensions");

	if (header.IsFlagSet(bmp8Flags::Spliced))
		BitmapType = BitmapTypes::Spliced;
	else if (header.IsFlagSet(bmp8Flags::DibBitmap))
		BitmapType = BitmapTypes::DibBitmap;
	else
		BitmapType = BitmapTypes::RawBitmap;

	Width = header.Width;
	Stride = header.Width;
	IndexedStride = header.Width;
	Height = header.Height;
	XPosition = header.XPosition;
	YPosition = header.YPosition;
	Resolution = header.Resolution;
	Converted = false;

	int sizeInBytes;
	if (BitmapType == BitmapTypes::Spliced)
	{
		sizeInBytes = header.Size;
	}
	else
	{
		if (BitmapType == BitmapTypes::RawBitmap)
			assertm(Width % 4 == 0 || header.IsFlagSet(bmp8Flags::RawBmpUnaligned), "Wrong raw bitmap align flag");
		if (Width % 4)
			IndexedStride = Width - Width % 4 + 4;
		sizeInBytes = Height * IndexedStride;
		assertm(sizeInBytes == header.Size, "Wrong bitmap8 size");
	}

	IndexedBmpPtr = new char[sizeInBytes];
	BmpBufPtr1 = nullptr;
}

gdrv_bitmap8::~gdrv_bitmap8()
{
	if (BitmapType != BitmapTypes::None)
	{
		if (BmpBufPtr1 != reinterpret_cast<uint8_t*>(IndexedBmpPtr))
			delete[] BmpBufPtr1;
		delete[] IndexedBmpPtr;
	}
}

void gdrv_bitmap8::ScaleIndexed(float scaleX, float scaleY)
{
	if (!IndexedBmpPtr || Converted)
	{
		assertm(false, "Scaling non-indexed bitmap");
		return;
	}

	int newWidht = static_cast<int>(Width * scaleX), newHeight = static_cast<int>(Height * scaleY);
	if (Width == newWidht && Height == newHeight)
		return;

	auto newIndBuf = new char[newHeight * newWidht];
	for (int dst = 0, y = 0; y < newHeight; y++)
	{
		for (int x = 0; x < newWidht; x++, dst++)
		{
			auto px = static_cast<int>(x / scaleX);
			auto py = static_cast<int>(y / scaleY);
			newIndBuf[dst] = IndexedBmpPtr[(py * IndexedStride) + px];
		}
	}

	Stride = IndexedStride = Width = newWidht;
	Height = newHeight;

	delete[] IndexedBmpPtr;
	IndexedBmpPtr = newIndBuf;
}

int gdrv::display_palette(ColorRgba* plt)
{
	// Colors from Windows system palette
	const ColorRgba sysPaletteColors[10]
	{
		ColorRgba{0, 0, 0, 0}, // Color 0: transparent
		ColorRgba{0x80, 0, 0, 0xff},
		ColorRgba{0, 0x80, 0, 0xff},
		ColorRgba{0x80, 0x80, 0, 0xff},
		ColorRgba{0, 0, 0x80, 0xff},
		ColorRgba{0x80, 0, 0x80, 0xff},
		ColorRgba{0, 0x80, 0x80, 0xff},
		ColorRgba{0xC0, 0xC0, 0xC0, 0xff},
		ColorRgba{0xC0, 0xDC, 0xC0, 0xff},
		ColorRgba{0xA6, 0xCA, 0xF0, 0xff},
	};

	std::memset(current_palette, 0, sizeof current_palette);
	std::memcpy(current_palette, sysPaletteColors, sizeof sysPaletteColors);	

	// Port: the .dat palette is stored as B, G, R, unused bytes.
	auto pltBytes = reinterpret_cast<const uint8_t*>(plt);
	for (int index = 10; plt && index < 246; index++)
	{
		auto src = pltBytes + index * 4;
		current_palette[index] = ColorRgba{ src[2], src[1], src[0], 2 };
	}

	current_palette[255] = ColorRgba::White();

	// The original treats colours with all-zero RGBA as transparent. In 8 bits
	// those pixels become index 0, which also shows black.
	for (int index = 0; index < 256; index++)
		transparent[index] = current_palette[index].Color == 0;

	uint8_t rgb[256][3];
	for (int index = 0; index < 256; index++)
	{
		rgb[index][0] = current_palette[index].GetRed();
		rgb[index][1] = current_palette[index].GetGreen();
		rgb[index][2] = current_palette[index].GetBlue();
	}
	plat_set_palette(rgb);

	for (const auto group : pb::record_table->Groups)
	{
		for (int i = 0; i <= 2; i++)
		{
			auto bmp = group->GetBitmap(i);
			if (bmp)
			{
				ApplyPalette(*bmp);
			}
		}
	}

	return 0;
}

void gdrv::MarkDirty(const gdrv_bitmap8* bmp, int x, int y, int width, int height)
{
	if (bmp == render::vscreen && width > 0 && height > 0)
		render::AddDirtyRect(x, y, width, height);
}

void gdrv::fill_bitmap(gdrv_bitmap8* bmp, int width, int height, int xOff, int yOff, uint8_t fillChar)
{
	if (transparent[fillChar])
		fillChar = 0;
	MarkDirty(bmp, xOff, yOff, width, height);
	auto bmpPtr = &bmp->BmpBufPtr1[bmp->Width * yOff + xOff];
	for (; height > 0; --height)
	{
		std::memset(bmpPtr, fillChar, width);
		bmpPtr += bmp->Stride;
	}
}

void gdrv::copy_bitmap(gdrv_bitmap8* dstBmp, int width, int height, int xOff, int yOff, gdrv_bitmap8* srcBmp,
                       int srcXOff, int srcYOff)
{
	MarkDirty(dstBmp, xOff, yOff, width, height);
	auto srcPtr = &srcBmp->BmpBufPtr1[srcBmp->Stride * srcYOff + srcXOff];
	auto dstPtr = &dstBmp->BmpBufPtr1[dstBmp->Stride * yOff + xOff];

	for (int y = height; y > 0; --y)
	{
		std::memcpy(dstPtr, srcPtr, width);
		srcPtr += srcBmp->Stride;
		dstPtr += dstBmp->Stride;
	}
}

void gdrv::copy_bitmap_w_transparency(gdrv_bitmap8* dstBmp, int width, int height, int xOff, int yOff,
                                      gdrv_bitmap8* srcBmp, int srcXOff, int srcYOff)
{
	MarkDirty(dstBmp, xOff, yOff, width, height);
	auto srcPtr = &srcBmp->BmpBufPtr1[srcBmp->Stride * srcYOff + srcXOff];
	auto dstPtr = &dstBmp->BmpBufPtr1[dstBmp->Stride * yOff + xOff];

	for (int y = height; y > 0; --y)
	{
		for (int x = width; x > 0; --x)
		{
			if (*srcPtr)
				*dstPtr = *srcPtr;
			++srcPtr;
			++dstPtr;
		}

		srcPtr += srcBmp->Stride - width;
		dstPtr += dstBmp->Stride - width;
	}
}

void gdrv::ScrollBitmapHorizontal(gdrv_bitmap8* bmp, int xStart)
{
	MarkDirty(bmp, 0, 0, bmp->Width, bmp->Height);
	auto srcPtr = bmp->BmpBufPtr1;
	auto startOffset = xStart >= 0 ? 0 : -xStart;
	auto endOffset = xStart >= 0 ? xStart : 0;
	auto length = bmp->Width - std::abs(xStart);
	for (int y = bmp->Height; y > 0; --y)
	{
		std::memmove(srcPtr + endOffset, srcPtr + startOffset, length);
		srcPtr += bmp->Stride;
	}
}


void gdrv::grtext_draw_ttext_in_box()
{
}

void gdrv::ApplyPalette(gdrv_bitmap8& bmp)
{
	if (bmp.BitmapType == BitmapTypes::None || bmp.Converted)
		return;
	assertm(bmp.BitmapType != BitmapTypes::Spliced, "gdrv: wrong bitmap type");
	assertm(bmp.IndexedBmpPtr != nullptr, "gdrv: non-indexed bitmap");

	// Port: without row padding the buffer is flipped where it is (no second buffer: the
	// churn of making and freeing every bitmap fragments the memory of a 4 MB Falcon).
	if (bmp.IndexedStride == bmp.Width)
	{
		auto buf = reinterpret_cast<uint8_t*>(bmp.IndexedBmpPtr);
		auto w = bmp.Width;
		for (int y = 0, z = bmp.Height - 1; y <= z; y++, z--)
		{
			auto top = buf + y * w, bottom = buf + z * w;
			if (y == z)
			{
				for (int x = 0; x < w; x++)
					top[x] = transparent[top[x]] ? 0 : top[x];
				break;
			}
			for (int x = 0; x < w; x++)
			{
				auto a = top[x], b = bottom[x];
				top[x] = transparent[b] ? 0 : b;
				bottom[x] = transparent[a] ? 0 : a;
			}
		}
		bmp.BmpBufPtr1 = buf;
		bmp.Converted = true;
		return;
	}

	// Flip vertically into a packed top-down buffer, transparent colours become 0.
	auto dstBuf = new uint8_t[bmp.Width * bmp.Height];
	auto dst = dstBuf;
	for (auto y = bmp.Height - 1; y >= 0; y--)
	{
		auto src = reinterpret_cast<uint8_t*>(bmp.IndexedBmpPtr) + bmp.IndexedStride * y;
		for (auto x = 0; x < bmp.Width; x++)
		{
			auto px = *src++;
			*dst++ = transparent[px] ? 0 : px;
		}
	}

	delete[] bmp.IndexedBmpPtr;
	bmp.IndexedBmpPtr = reinterpret_cast<char*>(dstBuf);
	bmp.BmpBufPtr1 = dstBuf;
	bmp.Stride = bmp.IndexedStride = bmp.Width;
	bmp.Converted = true;
}
