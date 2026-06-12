#include "image.h"
#include "../core/log.h"

#include <cstdio>
#include <vector>

namespace absurd::image {

bool write_ppm(const char* path, const Framebuffer& fb) {
    std::FILE* f = std::fopen(path, "wb");
    if (!f) { ABSURD_ERROR("write_ppm: cannot open %s", path); return false; }

    std::fprintf(f, "P6\n%d %d\n255\n", fb.width(), fb.height());
    const Color* px = fb.data();
    for (i32 i = 0, n = fb.width() * fb.height(); i < n; i++) {
        u8 rgb[3] = {px[i].r, px[i].g, px[i].b};
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
    return true;
}

// ---------------------------------------------------------------------------
// PNG writer. A PNG file is:
//   signature | IHDR chunk | IDAT chunk (zlib stream) | IEND chunk
// Each chunk = length(4, big-endian) + type(4) + data + CRC32(type + data).
// The zlib stream inside IDAT = 2-byte header + deflate data + Adler32.
// We emit deflate "stored" blocks (BTYPE=00): no compression, just
// length-prefixed raw bytes — fully valid per RFC 1951.
// ---------------------------------------------------------------------------

namespace {

// Standard CRC-32 (polynomial 0xEDB88320), table generated at first use.
u32 crc32(const u8* data, usize len, u32 crc = 0) {
    static u32 table[256];
    static bool init = false;
    if (!init) {
        for (u32 i = 0; i < 256; i++) {
            u32 c = i;
            for (i32 k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = true;
    }
    crc = ~crc;
    for (usize i = 0; i < len; i++) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

// Adler-32, the checksum zlib requires at the end of its stream.
u32 adler32(const u8* data, usize len) {
    u32 a = 1, b = 0;
    for (usize i = 0; i < len; i++) {
        a = (a + data[i]) % 65521;
        b = (b + a) % 65521;
    }
    return (b << 16) | a;
}

void push_be32(std::vector<u8>& v, u32 x) {
    v.push_back((u8)(x >> 24)); v.push_back((u8)(x >> 16));
    v.push_back((u8)(x >> 8));  v.push_back((u8)x);
}

void write_chunk(std::FILE* f, const char* type, const std::vector<u8>& data) {
    std::vector<u8> out;
    push_be32(out, (u32)data.size());
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    u32 crc = crc32(out.data() + 4, out.size() - 4); // CRC covers type + data
    push_be32(out, crc);
    std::fwrite(out.data(), 1, out.size(), f);
}

} // namespace

bool write_png(const char* path, const Framebuffer& fb) {
    std::FILE* f = std::fopen(path, "wb");
    if (!f) { ABSURD_ERROR("write_png: cannot open %s", path); return false; }

    static const u8 SIGNATURE[8] = {137, 'P', 'N', 'G', '\r', '\n', 26, '\n'};
    std::fwrite(SIGNATURE, 1, 8, f);

    // IHDR: dimensions + format. Bit depth 8, color type 6 = 8-bit RGBA,
    // which matches our framebuffer byte-for-byte.
    std::vector<u8> ihdr;
    push_be32(ihdr, (u32)fb.width());
    push_be32(ihdr, (u32)fb.height());
    ihdr.push_back(8);  // bit depth
    ihdr.push_back(6);  // color type: truecolor + alpha
    ihdr.push_back(0);  // compression: deflate (the only legal value)
    ihdr.push_back(0);  // filter method 0
    ihdr.push_back(0);  // no interlacing
    write_chunk(f, "IHDR", ihdr);

    // Raw scanline data: each row is prefixed with filter type 0 ("None").
    // PNG filters exist to make rows compress better; since we don't
    // compress, "None" is both simplest and optimal.
    std::vector<u8> raw;
    raw.reserve((usize)fb.height() * ((usize)fb.width() * 4 + 1));
    const Color* px = fb.data();
    for (i32 y = 0; y < fb.height(); y++) {
        raw.push_back(0); // filter: None
        const u8* row = (const u8*)(px + (usize)y * fb.width());
        raw.insert(raw.end(), row, row + (usize)fb.width() * 4);
    }

    // zlib stream: 0x78 0x01 = deflate, 32K window, no preset dict, fastest.
    std::vector<u8> idat;
    idat.push_back(0x78);
    idat.push_back(0x01);

    // Deflate stored blocks: max 65535 bytes each.
    // Header byte: bit 0 = BFINAL, bits 1-2 = BTYPE (00 = stored).
    usize offset = 0;
    while (offset < raw.size()) {
        usize chunk = min<usize>(raw.size() - offset, 65535);
        bool final = offset + chunk == raw.size();
        idat.push_back(final ? 1 : 0);
        idat.push_back((u8)(chunk & 0xFF));         // LEN, little-endian
        idat.push_back((u8)(chunk >> 8));
        idat.push_back((u8)(~chunk & 0xFF));        // NLEN = one's complement
        idat.push_back((u8)(~(chunk >> 8) & 0xFF));
        idat.insert(idat.end(), raw.begin() + offset, raw.begin() + offset + chunk);
        offset += chunk;
    }
    push_be32(idat, adler32(raw.data(), raw.size()));
    write_chunk(f, "IDAT", idat);

    write_chunk(f, "IEND", {});
    std::fclose(f);
    ABSURD_DEBUG("wrote %dx%d png to %s", fb.width(), fb.height(), path);
    return true;
}

} // namespace absurd::image
