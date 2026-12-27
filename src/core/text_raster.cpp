#include "text_raster.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <emmintrin.h>

namespace prk::raster {

bool Font::Create(const wchar_t* face, int emPx, int weight)
{
    dc = CreateCompatibleDC(nullptr);
    if (!dc)
        return false;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    SetTextAlign(dc, TA_TOP | TA_LEFT);
    font = CreateFontW(-emPx * kSuper, 0, 0, 0, std::clamp(weight, 100, 900), FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
    if (!font) {
        DeleteDC(dc);
        dc = nullptr;
        return false;
    }
    SelectObject(dc, font);
    GetTextMetricsW(dc, &tm);
    return true;
}

void Font::Destroy()
{
    if (font)
        DeleteObject(font);
    if (dc)
        DeleteDC(dc);
    font = nullptr;
    dc = nullptr;
}

float Font::TextWidth(const wchar_t* s, int len) const
{
    SIZE size{};
    GetTextExtentPoint32W(dc, s, len, &size);
    return static_cast<float>(size.cx) / kSuper;
}

Mask Rasterize(const Font& font, const wchar_t* s, int len, int x, int y, int w, int h)
{
    Mask m(w, h);
    const int W = w * kSuper;
    const int H = h * kSuper;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = W;
    bi.bmiHeader.biHeight = -H; // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(font.dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits)
        return m;
    HGDIOBJ old = SelectObject(font.dc, bmp);
    memset(bits, 0, static_cast<size_t>(W) * H * 4);
    TextOutW(font.dc, x * kSuper, y * kSuper, s, len);
    GdiFlush();

    const auto* px = static_cast<const uint32_t*>(bits);
    const float norm = 1.0f / (255.0f * kSuper * kSuper);
    static_assert(kSuper == 4); // (a pixel's four samples of a row at once)
    const __m128i low = _mm_set1_epi32(0xFF), none = _mm_setzero_si128();
    for (int yy = 0; yy < h; ++yy) {
        const uint32_t* row = px + static_cast<size_t>(yy) * kSuper * W;
        for (int xx = 0; xx < w; ++xx) {
            __m128i sum = none;
            for (int sy = 0; sy < kSuper; ++sy) {
                const __m128i four = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + static_cast<size_t>(sy) * W + xx * kSuper));
                sum = _mm_add_epi32(sum, _mm_sad_epu8(_mm_and_si128(four, low), none));
            }
            const int total = _mm_cvtsi128_si32(sum) + _mm_cvtsi128_si32(_mm_srli_si128(sum, 8));
            if (total)
                m.a[static_cast<size_t>(yy) * w + xx] = static_cast<float>(total) * norm;
        }
    }
    SelectObject(font.dc, old);
    DeleteObject(bmp);
    return m;
}

namespace {

// The part of a row that isn't 0: [from, to), empty if from >= to. Most of a text's or a frame's mask is empty.
struct Span {
    int from = 0, to = 0;
};

Span SpanOf(const float* row, int w)
{
    Span s{0, w};
    while (s.from < w && row[s.from] == 0.0f)
        ++s.from;
    while (s.to > s.from && row[s.to - 1] == 0.0f)
        --s.to;
    return s;
}

} // namespace

// Every pixel is the most of its neighbours' coverage by the disc's weight there. Done a neighbour at a time for whole
// rows, four pixels at once, and only where there is something: a pixel at a time it was most of a nameplate's 10-25 ms.
Mask Dilate(const Mask& c, int radius)
{
    Mask o = c;
    if (radius <= 0)
        return o;
    struct Tap {
        int dx, dy;
        float w;
    };
    std::vector<Tap> taps;
    for (int dy = -radius - 1; dy <= radius + 1; ++dy) {
        for (int dx = -radius - 1; dx <= radius + 1; ++dx) {
            const float w = std::clamp(radius + 0.5f - std::sqrt(static_cast<float>(dx * dx + dy * dy)), 0.0f, 1.0f);
            if (w > 0.0f)
                taps.push_back({dx, dy, w});
        }
    }
    for (int y = 0; y < c.h; ++y) {
        const float* from = c.a.data() + static_cast<size_t>(y) * c.w;
        const Span s = SpanOf(from, c.w);
        if (s.from >= s.to)
            continue;
        for (const Tap& t : taps) {
            const int ty = y + t.dy;
            if (ty < 0 || ty >= c.h)
                continue;
            const int end = std::min(s.to, c.w - t.dx);
            int x = std::max(s.from, -t.dx);
            float* to = o.a.data() + static_cast<size_t>(ty) * c.w + t.dx;
            const __m128 w = _mm_set1_ps(t.w);
            for (; x + 4 <= end; x += 4)
                _mm_storeu_ps(to + x, _mm_max_ps(_mm_loadu_ps(to + x), _mm_mul_ps(_mm_loadu_ps(from + x), w)));
            for (; x < end; ++x)
                to[x] = std::max(to[x], from[x] * t.w);
        }
    }
    return o;
}

Mask Shadow(const Mask& o, int offset, int blur)
{
    Mask s(o.w, o.h);
    std::vector<uint8_t> used(o.h); // rows with anything in them
    for (int y = std::max(0, offset); y < std::min(o.h, o.h + offset); ++y) {
        const float* from = o.a.data() + static_cast<size_t>(y - offset) * o.w;
        const Span sp = SpanOf(from, o.w);
        const int x0 = std::max(sp.from, -offset), x1 = std::min(sp.to, o.w - offset);
        if (x0 >= x1)
            continue;
        std::copy(from + x0, from + x1, s.a.data() + static_cast<size_t>(y) * o.w + offset + x0);
        used[y] = 1;
    }
    if (blur <= 0)
        return s;
    const float n = 1.0f / (2 * blur + 1);
    const __m128 n4 = _mm_set1_ps(n);
    // Along the rows, each with `blur` clear pixels at both ends.
    std::vector<float> row(static_cast<size_t>(o.w) + 2 * blur);
    for (int y = 0; y < s.h; ++y) {
        if (!used[y])
            continue;
        float* to = s.a.data() + static_cast<size_t>(y) * s.w;
        std::copy(to, to + s.w, row.data() + blur);
        int x = 0;
        for (; x + 4 <= s.w; x += 4) {
            __m128 v = _mm_setzero_ps();
            for (int k = 0; k <= 2 * blur; ++k)
                v = _mm_add_ps(v, _mm_loadu_ps(row.data() + x + k));
            _mm_storeu_ps(to + x, _mm_mul_ps(v, n4));
        }
        for (; x < s.w; ++x) {
            float v = 0.0f;
            for (int k = 0; k <= 2 * blur; ++k)
                v += row[x + k];
            to[x] = v * n;
        }
    }
    // Down the columns.
    Mask t(s.w, s.h);
    for (int y = 0; y < s.h; ++y) {
        float* to = t.a.data() + static_cast<size_t>(y) * s.w;
        bool any = false;
        for (int j = std::max(0, y - blur); j <= std::min(s.h - 1, y + blur); ++j) {
            if (!used[j])
                continue;
            any = true;
            const float* from = s.a.data() + static_cast<size_t>(j) * s.w;
            int x = 0;
            for (; x + 4 <= s.w; x += 4)
                _mm_storeu_ps(to + x, _mm_add_ps(_mm_loadu_ps(to + x), _mm_loadu_ps(from + x)));
            for (; x < s.w; ++x)
                to[x] += from[x];
        }
        if (any)
            for (int x = 0; x < s.w; ++x)
                to[x] *= n;
    }
    return t;
}

} // namespace prk::raster
