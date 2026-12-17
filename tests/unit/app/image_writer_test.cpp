// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/app/image_writer.h (writePng: signature, chunks and CRCs, zlib stream, pixels, flip).

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "app/image_writer.h"
#include "temp_dir.h"

namespace {

std::vector<uint8_t> readFile(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

uint32_t be32(const uint8_t* p)
{
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16)
         | (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

// Reference CRC-32 (bit by bit, independent of the table in the writer).
uint32_t crc32(const uint8_t* data, size_t len)
{
    uint32_t c = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; ++i) {
        c ^= data[i];
        for (int k = 0; k < 8; ++k) c = (c & 1U) ? (c >> 1) ^ 0xEDB88320U : c >> 1;
    }
    return ~c;
}

uint32_t adler32(const std::vector<uint8_t>& v)
{
    uint32_t a = 1, b = 0;
    for (uint8_t x : v) {
        a = (a + x) % 65521U;
        b = (b + a) % 65521U;
    }
    return (b << 16) | a;
}

struct Chunk
{
    std::string type;
    std::vector<uint8_t> data;
    bool crcOk = false;
};

// Splits a PNG file into its chunks; false if the structure is broken.
bool chunks(const std::vector<uint8_t>& png, std::vector<Chunk>& out)
{
    static const uint8_t kSig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    if (png.size() < 8 || std::memcmp(png.data(), kSig, 8) != 0) return false;
    size_t at = 8;
    while (at < png.size()) {
        if (at + 12 > png.size()) return false;
        const uint32_t len = be32(&png[at]);
        if (at + 12 + len > png.size()) return false;
        Chunk c;
        c.type.assign(reinterpret_cast<const char*>(&png[at + 4]), 4);
        c.data.assign(png.begin() + static_cast<std::ptrdiff_t>(at + 8),
                      png.begin() + static_cast<std::ptrdiff_t>(at + 8 + len));
        c.crcOk = crc32(&png[at + 4], len + 4) == be32(&png[at + 8 + len]);
        out.push_back(std::move(c));
        at += 12 + len;
    }
    return at == png.size();
}

// Inflates a zlib stream made only of stored blocks (what the writer makes);
// checks the header and the Adler-32. False on anything else.
bool inflateStored(const std::vector<uint8_t>& z, std::vector<uint8_t>& out, int* blocks = nullptr)
{
    if (z.size() < 6) return false;
    if ((z[0] & 0x0F) != 8 || ((z[0] << 8) | z[1]) % 31 != 0 || (z[1] & 0x20)) return false;
    size_t at = 2;
    int n = 0;
    for (;;) {
        if (at + 5 > z.size()) return false;
        const uint8_t head = z[at];
        if ((head >> 1) != 0) return false;   // BTYPE 00, nothing else in the byte
        const uint16_t len = static_cast<uint16_t>(z[at + 1] | (z[at + 2] << 8));
        const uint16_t nlen = static_cast<uint16_t>(z[at + 3] | (z[at + 4] << 8));
        if (static_cast<uint16_t>(~len) != nlen) return false;
        at += 5;
        if (at + len > z.size()) return false;
        out.insert(out.end(), z.begin() + static_cast<std::ptrdiff_t>(at),
                   z.begin() + static_cast<std::ptrdiff_t>(at + len));
        at += len;
        ++n;
        if (head & 1) break;
    }
    if (blocks) *blocks = n;
    if (at + 4 != z.size()) return false;
    return be32(&z[at]) == adler32(out);
}

struct Decoded
{
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> ihdr;
    std::vector<std::string> order;
    std::vector<uint8_t> raw;     // scanlines with their filter bytes
    int blocks = 0;
    bool ok = false;
};

Decoded decode(const std::string& path)
{
    Decoded d;
    std::vector<Chunk> cs;
    if (!chunks(readFile(path), cs)) return d;
    std::vector<uint8_t> idat;
    for (const Chunk& c : cs) {
        if (!c.crcOk) return d;
        d.order.push_back(c.type);
        if (c.type == "IHDR") d.ihdr = c.data;
        if (c.type == "IDAT") idat.insert(idat.end(), c.data.begin(), c.data.end());
    }
    if (d.ihdr.size() != 13) return d;
    d.width = be32(&d.ihdr[0]);
    d.height = be32(&d.ihdr[4]);
    d.ok = inflateStored(idat, d.raw, &d.blocks);
    return d;
}

// An image where every pixel differs: R = x, G = y, B = row index from the
// bottom as stored (bottom row first, like glReadPixels).
std::vector<uint8_t> gradient(int w, int h)
{
    std::vector<uint8_t> rgb(static_cast<size_t>(w) * static_cast<size_t>(h) * 3);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t* p = &rgb[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 3];
            p[0] = static_cast<uint8_t>(x * 7 + 1);
            p[1] = static_cast<uint8_t>(y * 13 + 2);
            p[2] = static_cast<uint8_t>((x ^ y) + 3);
        }
    return rgb;
}

} // namespace

TEST(ImageWriter, WritesTheSignatureAndValidChunks)
{
    TempDir dir;
    ASSERT_TRUE(app::writePng(dir.file("a.png"), 4, 3, gradient(4, 3)));
    std::vector<Chunk> cs;
    ASSERT_TRUE(chunks(readFile(dir.file("a.png")), cs));
    ASSERT_EQ(cs.size(), 3u);
    EXPECT_EQ(cs[0].type, "IHDR");
    EXPECT_EQ(cs[1].type, "IDAT");
    EXPECT_EQ(cs[2].type, "IEND");
    EXPECT_TRUE(cs[2].data.empty());
    for (const Chunk& c : cs) EXPECT_TRUE(c.crcOk) << c.type;
}

TEST(ImageWriter, HeaderGivesTheSizeAndRgb8)
{
    TempDir dir;
    ASSERT_TRUE(app::writePng(dir.file("a.png"), 37, 21, gradient(37, 21)));
    const Decoded d = decode(dir.file("a.png"));
    ASSERT_EQ(d.ihdr.size(), 13u);
    EXPECT_EQ(d.width, 37u);
    EXPECT_EQ(d.height, 21u);
    EXPECT_EQ(d.ihdr[8], 8);    // bit depth
    EXPECT_EQ(d.ihdr[9], 2);    // truecolour (RGB)
    EXPECT_EQ(d.ihdr[10], 0);   // deflate
    EXPECT_EQ(d.ihdr[11], 0);   // adaptive filtering
    EXPECT_EQ(d.ihdr[12], 0);   // no interlace
}

TEST(ImageWriter, PixelDataIsAValidZlibStream)
{
    TempDir dir;
    ASSERT_TRUE(app::writePng(dir.file("a.png"), 5, 4, gradient(5, 4)));
    const Decoded d = decode(dir.file("a.png"));
    EXPECT_TRUE(d.ok);
    EXPECT_EQ(d.raw.size(), 4u * (1u + 5u * 3u));
}

TEST(ImageWriter, EveryScanlineUsesFilterNone)
{
    TempDir dir;
    const int w = 6, h = 5;
    ASSERT_TRUE(app::writePng(dir.file("a.png"), w, h, gradient(w, h)));
    const Decoded d = decode(dir.file("a.png"));
    ASSERT_TRUE(d.ok);
    const size_t stride = 1 + static_cast<size_t>(w) * 3;
    for (int y = 0; y < h; ++y) EXPECT_EQ(d.raw[static_cast<size_t>(y) * stride], 0) << y;
}

TEST(ImageWriter, RowsAreFlippedFromBottomUpToTopDown)
{
    TempDir dir;
    const int w = 7, h = 5;
    const std::vector<uint8_t> rgb = gradient(w, h);
    ASSERT_TRUE(app::writePng(dir.file("a.png"), w, h, rgb));
    const Decoded d = decode(dir.file("a.png"));
    ASSERT_TRUE(d.ok);
    const size_t stride = static_cast<size_t>(w) * 3;
    for (int row = 0; row < h; ++row) {   // row 0: the top of the PNG
        const uint8_t* png = &d.raw[static_cast<size_t>(row) * (stride + 1) + 1];
        const uint8_t* src = &rgb[static_cast<size_t>(h - 1 - row) * stride];
        EXPECT_EQ(std::memcmp(png, src, stride), 0) << row;
    }
}

TEST(ImageWriter, SinglePixel)
{
    TempDir dir;
    ASSERT_TRUE(app::writePng(dir.file("p.png"), 1, 1, { 10, 20, 30 }));
    const Decoded d = decode(dir.file("p.png"));
    ASSERT_TRUE(d.ok);
    EXPECT_EQ(d.width, 1u);
    EXPECT_EQ(d.height, 1u);
    EXPECT_EQ(d.raw, (std::vector<uint8_t>{ 0, 10, 20, 30 }));
    EXPECT_EQ(d.blocks, 1);
}

TEST(ImageWriter, LargeImagesSplitIntoSeveralStoredBlocks)
{
    // 200 x 150: 150 * 601 = 90150 bytes of scanlines, more than one block.
    TempDir dir;
    const int w = 200, h = 150;
    const std::vector<uint8_t> rgb = gradient(w, h);
    ASSERT_TRUE(app::writePng(dir.file("big.png"), w, h, rgb));
    const Decoded d = decode(dir.file("big.png"));
    ASSERT_TRUE(d.ok);
    EXPECT_EQ(d.blocks, 2);
    ASSERT_EQ(d.raw.size(), static_cast<size_t>(h) * (1 + static_cast<size_t>(w) * 3));
    const size_t stride = static_cast<size_t>(w) * 3;
    for (int row = 0; row < h; ++row)
        ASSERT_EQ(std::memcmp(&d.raw[static_cast<size_t>(row) * (stride + 1) + 1],
                              &rgb[static_cast<size_t>(h - 1 - row) * stride], stride), 0) << row;
}

TEST(ImageWriter, BlockBoundaryExactlyAt65535Bytes)
{
    // 1456 x 15: 15 * (1 + 3 * 1456) = 65535 bytes, exactly one full stored
    // block; one more row needs a second block.
    TempDir dir;
    for (int h : { 14, 15, 16 }) {
        const int w = 1456;
        const std::vector<uint8_t> rgb = gradient(w, h);
        ASSERT_TRUE(app::writePng(dir.file("edge.png"), w, h, rgb));
        const Decoded d = decode(dir.file("edge.png"));
        ASSERT_TRUE(d.ok) << h;
        EXPECT_EQ(d.raw.size(), static_cast<size_t>(h) * (1u + static_cast<size_t>(w) * 3)) << h;
        EXPECT_EQ(d.blocks, h <= 15 ? 1 : 2) << h;
    }
}

TEST(ImageWriter, FileSizeIsExactlyTheUncompressedLayout)
{
    TempDir dir;
    const int w = 10, h = 4;
    ASSERT_TRUE(app::writePng(dir.file("a.png"), w, h, gradient(w, h)));
    const size_t raw = static_cast<size_t>(h) * (1 + static_cast<size_t>(w) * 3);
    const size_t idat = 2 + 5 + raw + 4;                    // zlib header, one block, adler
    const size_t expected = 8 + (12 + 13) + (12 + idat) + 12;
    EXPECT_EQ(readFile(dir.file("a.png")).size(), expected);
}

TEST(ImageWriter, OverwritesAnExistingFile)
{
    TempDir dir;
    ASSERT_TRUE(app::writePng(dir.file("a.png"), 50, 50, gradient(50, 50)));
    ASSERT_TRUE(app::writePng(dir.file("a.png"), 2, 2, gradient(2, 2)));
    const Decoded d = decode(dir.file("a.png"));
    ASSERT_TRUE(d.ok);
    EXPECT_EQ(d.width, 2u);
    EXPECT_EQ(d.height, 2u);
}

TEST(ImageWriter, FailsWhenTheFolderDoesNotExist)
{
    TempDir dir;
    EXPECT_FALSE(app::writePng(dir.file("no/such/folder/a.png"), 2, 2, gradient(2, 2)));
}

TEST(ImageWriter, FailsWhenThePathIsAFolder)
{
    TempDir dir;
    EXPECT_FALSE(app::writePng(dir.path().string(), 2, 2, gradient(2, 2)));
}

TEST(ImageWriter, EmptyImageStillGivesWellFormedChunks)
{
    TempDir dir;
    ASSERT_TRUE(app::writePng(dir.file("e.png"), 0, 0, {}));
    const Decoded d = decode(dir.file("e.png"));
    EXPECT_TRUE(d.ok);   // an empty, final stored block
    EXPECT_TRUE(d.raw.empty());
    EXPECT_EQ(d.order, (std::vector<std::string>{ "IHDR", "IDAT", "IEND" }));
}
