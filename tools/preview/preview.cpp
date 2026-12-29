// Draws Clarity's action bars as the DLL paints them, without the game, to PNGs:
//
//     clarity_preview.exe <out dir> [icons dir] [the client's rdb.db]
//
// The game's own parts (the icons in the slots) are stand-ins: coloured squares, or the PNGs in [icons dir]
// (the game's own icons, taken from its rdb.db - kept out of the repository). Fonts are the system's
// Bahnschrift, as in game.
#include "../../src/core/canvas.h"
#include "../../src/features/actionbars/ab_paint.h"
#include "../../src/features/buffs/buff_paint.h"
#include "../../src/features/minimap/mm_rooms.h"
#include "../../src/features/raidframes/rf_paint.h"
#include "../../src/features/missionmap/mm_list.h"
#include "../../src/features/missionmap/mm_marker.h"
#include "../../src/features/mishroll/mr_paint.h"
#include "../../src/features/auras/au_paint.h"
#include "../../src/features/lootroll/lr_paint.h"
#include "../../src/features/menu/cm_paint.h"
#include "../../src/features/friends/fr_paint.h"
#include "../../src/features/itemsearch/is_data.h"
#include "../../src/features/itemsearch/is_paint.h"
#include "../../src/features/meter/dm_paint.h"
#include "../../src/features/teamloot/tl_paint.h"

#include <windows.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

using prk::gfx::Canvas;
namespace ab = prk::actionbars::paint;
namespace bp = prk::buffs::paint;

namespace {

bool SavePng(const Canvas& c, const std::wstring& path)
{
    IWICImagingFactory* f = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))))
        return false;
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* enc = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    bool ok = SUCCEEDED(f->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
              SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
              SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) && SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) &&
              SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(c.w, c.h));
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    ok = ok && SUCCEEDED(frame->SetPixelFormat(&fmt));
    if (ok) {
        std::vector<uint8_t> px(static_cast<size_t>(c.w) * c.h * 4);
        for (size_t i = 0; i < static_cast<size_t>(c.w) * c.h; ++i) {
            const float* s = &c.px[i * 4];
            const float a = s[3];
            auto ch = [&](float v) { return static_cast<uint8_t>(std::clamp(a > 0 ? v / a : 0.0f, 0.0f, 1.0f) * 255.0f + 0.5f); };
            px[i * 4 + 0] = ch(s[2]);
            px[i * 4 + 1] = ch(s[1]);
            px[i * 4 + 2] = ch(s[0]);
            px[i * 4 + 3] = static_cast<uint8_t>(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f);
        }
        ok = SUCCEEDED(frame->WritePixels(c.h, c.w * 4, static_cast<UINT>(px.size()), px.data())) && SUCCEEDED(frame->Commit()) &&
             SUCCEEDED(enc->Commit());
    }
    if (frame)
        frame->Release();
    if (enc)
        enc->Release();
    if (stream)
        stream->Release();
    f->Release();
    return ok;
}

// A backdrop like the game world behind the interface: a light sandy area and a dark green one.
void Backdrop(Canvas& c)
{
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x) {
            const bool light = x < c.w * 0.35f + (c.h - y) * 0.35f;
            const uint32_t rgb = light ? Canvas::Mix(0xE6E0D2, 0xD4CCBA, static_cast<float>(y) / c.h)
                                       : Canvas::Mix(0x2C3A33, 0x1A221E, static_cast<float>(y) / c.h);
            c.Blend(x, y, rgb, 1.0f);
        }
}

// A stand-in for the game's 32x32 icon: a coloured square with a lighter mark.
void FakeIcon(Canvas& c, int x, int y, int size, uint32_t rgb, int height = 0, bool greyFrame = true)
{
    const float s = static_cast<float>(size), t = static_cast<float>(height > 0 ? height : size);
    // The game's item icons have a frame of their own: a grey border (nano icons don't).
    const float in = greyFrame ? 2.0f : 0.0f;
    if (greyFrame)
        c.RoundRect(static_cast<float>(x), static_cast<float>(y), x + s, y + t, 1.0f, 0x8C9196, 0x5A5F64, 1.0f);
    c.RoundRect(x + in, y + in, x + s - in, y + t - in, greyFrame ? 1.0f : 0.0f, Canvas::Mix(rgb, 0xFFFFFF, 0.25f), prk::gfx::Darker(rgb, 0.55f), 1.0f);
    const float m = std::min(s, t);
    const float cx = x + s * 0.5f, cy = y + t * 0.5f;
    c.Line(cx - m * 0.25f, cy + m * 0.2f, cx, cy - m * 0.2f, m * 0.12f, Canvas::Mix(rgb, 0xFFFFFF, 0.7f), 0.9f);
    c.Line(cx, cy - m * 0.2f, cx + m * 0.25f, cy + m * 0.2f, m * 0.12f, Canvas::Mix(rgb, 0xFFFFFF, 0.7f), 0.9f);
}

// The game's icons, when a folder of them is given: straight ARGB, the colour key (pure green) clear.
struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> argb;
};
std::vector<Image> g_icons;
std::wstring g_iconDir;

bool LoadPng(const std::wstring& path, Image* out)
{
    IWICImagingFactory* f = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))))
        return false;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    UINT w = 0, h = 0;
    bool ok = SUCCEEDED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) &&
              SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(f->CreateFormatConverter(&conv)) &&
              SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
              SUCCEEDED(conv->GetSize(&w, &h));
    if (ok) {
        out->w = static_cast<int>(w), out->h = static_cast<int>(h);
        out->argb.resize(static_cast<size_t>(w) * h);
        ok = SUCCEEDED(conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(out->argb.size() * 4), reinterpret_cast<BYTE*>(out->argb.data())));
        for (uint32_t& v : out->argb)
            if ((v & 0xFFFFFF) == 0x00FF00)
                v = 0;
    }
    if (conv)
        conv->Release();
    if (frame)
        frame->Release();
    if (dec)
        dec->Release();
    f->Release();
    return ok;
}

void LoadIcons(const std::wstring& dir)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*.png").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        Image im;
        if (LoadPng(dir + L"\\" + fd.cFileName, &im) && im.w == im.h)
            g_icons.push_back(std::move(im));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

// An icon drawn size x size (each pixel the average of the source pixels it covers, as a downscale).
void DrawIcon(Canvas& c, const Image& im, int x, int y, int size)
{
    const float k = static_cast<float>(im.w) / size;
    for (int j = 0; j < size; ++j)
        for (int i = 0; i < size; ++i) {
            float r = 0, g = 0, b = 0, a = 0, n = 0;
            for (int sy = static_cast<int>(j * k); sy < static_cast<int>(std::ceil((j + 1) * k)) && sy < im.h; ++sy)
                for (int sx = static_cast<int>(i * k); sx < static_cast<int>(std::ceil((i + 1) * k)) && sx < im.w; ++sx) {
                    const uint32_t v = im.argb[static_cast<size_t>(sy) * im.w + sx];
                    const float al = (v >> 24) / 255.0f;
                    r += ((v >> 16) & 0xFF) * al, g += ((v >> 8) & 0xFF) * al, b += (v & 0xFF) * al, a += al, n += 1;
                }
            if (a <= 0.0f)
                continue;
            const uint32_t rgb = (static_cast<uint32_t>(r / a) << 16) | (static_cast<uint32_t>(g / a) << 8) | static_cast<uint32_t>(b / a);
            c.Blend(x + i, y + j, rgb, a / n);
        }
}

const uint32_t kIconRgb[] = {0xB8432F, 0x3C7FC4, 0x5FA840, 0xC79A2A, 0x8A4FC0, 0x2FA7A0, 0xC45E8A, 0x7A7F3A, 0x4B6CD8, 0xD27A2E};

// The icons the game would draw in a row's filled slots.
void Icons(Canvas& c, const ab::Metrics& m, int x, int y, const ab::Row& r, int seed)
{
    for (int i = 0; i < ab::kSlots; ++i) {
        if (!r.slot[i].filled)
            continue;
        int cx, cy;
        ab::CellAt(m, r.vertical, x, y, i, &cx, &cy);
        if (!g_icons.empty())
            DrawIcon(c, g_icons[(i * 7 + seed * 3) % g_icons.size()], cx + m.margin, cy + m.margin, m.icon);
        else
            FakeIcon(c, cx + m.margin, cy + m.margin, m.icon, kIconRgb[(i + seed) % 10]);
    }
}

ab::Dock SampleDock(bool hideEmpty)
{
    ab::Dock d;
    d.rows = 2;
    d.hideEmpty = hideEmpty;
    // The first bar: the active one, keys 1-0, a few empty slots.
    const bool filled0[ab::kSlots] = {true, true, true, true, true, true, false, true, false, true};
    for (int i = 0; i < ab::kSlots; ++i) {
        d.row[0].slot[i].filled = filled0[i];
        d.row[0].slot[i].key = ab::PageLabel(i);
    }
    d.row[0].active = true;
    d.row[0].page = 0;
    // The second bar: keys bound by hand to some slots.
    const bool filled1[ab::kSlots] = {true, true, true, true, false, false, false, false, true, true};
    const wchar_t* keys1[ab::kSlots] = {L"s1", L"s2", L"s3", L"s4", L"", L"", L"", L"", L"F1", L"F2"};
    for (int i = 0; i < ab::kSlots; ++i) {
        d.row[1].slot[i].filled = filled1[i];
        d.row[1].slot[i].key = keys1[i];
    }
    d.row[1].page = 2;
    d.xp = {true, 0.5f, L"1,000,500 / 2,001,000", ab::kGameXpRgb, ab::kGameXpShading};
    d.alien = {true, 0.47f, L"118,910 / 253,000", ab::kGameAlienRgb, ab::kGameAlienShading};
    return d;
}

void Scene(const std::wstring& path, float cellScale, bool hideEmpty)
{
    const ab::Metrics m = ab::MetricsFor(36.0f * cellScale, 32.0f * cellScale);
    ab::EnsureFonts(m.scale);
    const ab::Dock d = SampleDock(hideEmpty);
    const ab::DockLayout l = ab::LayoutDock(m, d.rows, d.xp.shown, d.alien.shown);

    ab::Row side;
    side.vertical = true;
    const bool filledSide[ab::kSlots] = {true, true, true, false, true, false, false, false, false, false};
    const wchar_t* keysSide[ab::kSlots] = {L"c1", L"c2", L"", L"", L"a5", L"", L"", L"", L"", L""};
    for (int i = 0; i < ab::kSlots; ++i) {
        side.slot[i].filled = filledSide[i];
        side.slot[i].key = keysSide[i];
    }
    int sw, sh;
    ab::RowSize(m, side, &sw, &sh);

    Canvas c;
    const int pad = static_cast<int>(40 * cellScale);
    c.Reset(l.w + sw + 3 * pad, std::max(l.h, sh) + 2 * pad);
    Backdrop(c);

    // The dock: its frame and slots, the game's icons over them, then the key labels over those.
    Canvas dock;
    dock.Reset(l.w, l.h);
    ab::PaintDock(dock, m, l, d);
    const int dx = pad, dy = c.h - pad - l.h;
    c.Paste(dock, dx, dy);
    for (int i = 0; i < d.rows; ++i) {
        Icons(c, m, dx + l.cellX[i], dy + l.rowY[i], d.row[i], i * 3);
        Canvas keys;
        int rw, rh;
        ab::RowSize(m, d.row[i], &rw, &rh);
        keys.Reset(rw, rh);
        ab::PaintKeys(keys, m, 0, 0, d.row[i], d.hideEmpty);
        c.Paste(keys, dx + l.cellX[i], dy + l.rowY[i]);
    }

    // A floating bar, standing up: its slots, icons and keys.
    const int sx = c.w - pad - sw, sy = c.h - pad - sh;
    Canvas back;
    back.Reset(sw, sh);
    ab::PaintSlots(back, m, 0, 0, side, hideEmpty);
    c.Paste(back, sx, sy);
    Icons(c, m, sx, sy, side, 5);
    Canvas keys;
    keys.Reset(sw, sh);
    ab::PaintKeys(keys, m, 0, 0, side, hideEmpty);
    c.Paste(keys, sx, sy);

    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

// The dock with each combination of [ActionBars] ShowXP / ShowAlienXP, top to bottom: both, the XP bar
// only, the alien XP bar only, neither.
void XpCombos(const std::wstring& path)
{
    const ab::Metrics m = ab::MetricsFor(36.0f, 32.0f);
    ab::EnsureFonts(m.scale);
    const bool combos[4][2] = {{true, true}, {true, false}, {false, true}, {false, false}};
    ab::Dock docks[4];
    ab::DockLayout layouts[4];
    const int pad = 40;
    int w = 0, h = pad;
    for (int i = 0; i < 4; ++i) {
        docks[i] = SampleDock(false);
        docks[i].xp.shown = combos[i][0];
        docks[i].alien.shown = combos[i][1];
        layouts[i] = ab::LayoutDock(m, docks[i].rows, docks[i].xp.shown, docks[i].alien.shown);
        w = std::max(w, layouts[i].w);
        h += layouts[i].h + pad;
    }
    Canvas c;
    c.Reset(w + 2 * pad, h);
    Backdrop(c);
    int dy = pad;
    for (int i = 0; i < 4; ++i) {
        const ab::Dock& d = docks[i];
        const ab::DockLayout& l = layouts[i];
        Canvas dock;
        dock.Reset(l.w, l.h);
        ab::PaintDock(dock, m, l, d);
        c.Paste(dock, pad, dy);
        for (int r = 0; r < d.rows; ++r) {
            Icons(c, m, pad + l.cellX[r], dy + l.rowY[r], d.row[r], r * 3);
            Canvas keys;
            int rw, rh;
            ab::RowSize(m, d.row[r], &rw, &rh);
            keys.Reset(rw, rh);
            ab::PaintKeys(keys, m, 0, 0, d.row[r], d.hideEmpty);
            c.Paste(keys, pad + l.cellX[r], dy + l.rowY[r]);
        }
        dy += l.h + pad;
    }
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

// The buff frame: 9 buffs and 3 debuffs over the game world, its area 8 icons wide and 3 rows high
// (unlocked: its panel and grip show), each sorted as in game: no end first, then the longest time left,
// the next to end last. blink: the expiring ones (under 10 s) at that point of the blink's fade (1 = full).
// rows: the frame's set height in rows (fewer than the nanos need: it grows to fit them).
void BuffScene(const std::wstring& path, bool unlocked, bool rightToLeft = false, float blink = 1.0f, int rows = 3)
{
    const bp::Metrics m = bp::MetricsFor(40, 24); // the game's nano icons
    bp::EnsureFonts(1.0f);
    // The border colours: the fallbacks for the game's kinds (in game, read from its NCU overlays).
    constexpr uint32_t kSelf = 0xE0B83A, kTeam = 0x58C85A, kFriendly = 0xC8CDD2, kHostile = 0xD8402F;
    std::vector<bp::Buff> buffs = {{false, kSelf, L""},     {false, kSelf, L"2h"},       {false, kTeam, L"58m"},
                                   {false, kSelf, L"45m"},  {false, kFriendly, L"12m"},  {false, kSelf, L"9m"},
                                   {false, kTeam, L"3m"},   {false, kFriendly, L"58s"},  {false, kSelf, L"7s", true}};
    std::vector<bp::Buff> debuffs = {{true, kHostile, L"25s"}, {true, kHostile, L"12s"}, {true, kHostile, L"4s", true}};
    for (auto* list : {&buffs, &debuffs})
        for (bp::Buff& b : *list)
            b.alpha = b.expiring ? blink : 1.0f;
    const int w = 2 * m.pad + 8 * m.CellW() - m.gap, h = 2 * m.pad + rows * m.CellH() - m.gap + m.rowGap;
    const bp::Layout l = bp::Arrange(m, w, h, static_cast<int>(buffs.size()), static_cast<int>(debuffs.size()), rightToLeft);
    Canvas c;
    const int pad = 40;
    c.Reset(l.w + 2 * pad, l.h + 2 * pad);
    Backdrop(c);
    Canvas f;
    f.Reset(l.w, l.h);
    bp::Paint(f, m, l, buffs, debuffs, unlocked);
    c.Paste(f, pad, pad);
    // An icon, faded as the game's SetAlpha fades it in the blink.
    auto icon = [&](const bp::Buff& b, POINT at, uint32_t rgb) {
        Canvas ic;
        ic.Reset(m.iconW, m.iconH);
        FakeIcon(ic, 0, 0, m.iconW, rgb, m.iconH, false);
        for (float& v : ic.px)
            v *= b.alpha;
        c.Paste(ic, pad + at.x, pad + at.y);
    };
    for (size_t i = 0; i < l.buffAt.size(); ++i)
        icon(buffs[i], l.buffAt[i], kIconRgb[(i * 3) % 10]);
    for (size_t i = 0; i < l.debuffAt.size(); ++i)
        icon(debuffs[i], l.debuffAt[i], kIconRgb[(i * 7 + 1) % 10]);
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

// The mission map's markers 1-5 (the third selected) on the backdrop, as the game draws them (1:1), and the same
// three times larger below to look at their edges.
void MarkerScene(const std::wstring& path)
{
    namespace mk = prk::missionmap::marker;
    constexpr int n = 5, step = 52, pad = 20, zoom = 3;
    const int w = pad * 2 + step * n, h1 = pad * 2 + mk::kCanvas;
    Canvas c;
    c.Reset(std::max(w, pad * 2 + mk::kCanvas * zoom * 2), h1 + mk::kCanvas * zoom + pad);
    Backdrop(c);
    for (int i = 0; i < n; ++i) {
        const std::vector<uint32_t> px = mk::Paint(i + 1, i == 2, mk::kCanvas, mk::kCanvas);
        for (int y = 0; y < mk::kCanvas; ++y)
            for (int x = 0; x < mk::kCanvas; ++x) {
                const uint32_t v = px[static_cast<size_t>(y) * mk::kCanvas + x];
                const float a = (v >> 24) / 255.0f;
                c.Blend(pad + i * step + x, pad + y, v & 0xFFFFFF, a);
                if (i >= 1 && i <= 2) // the 2nd and the selected 3rd, zoomed
                    for (int zy = 0; zy < zoom; ++zy)
                        for (int zx = 0; zx < zoom; ++zx)
                            c.Blend(pad + (i - 1) * mk::kCanvas * zoom + x * zoom + zx, h1 + y * zoom + zy, v & 0xFFFFFF, a);
            }
    }
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

// The mission list as in the mission terminal's window: the five missions of a real session (their titles cut by
// the game, their rewards - a line each - cash and XP), the second selected, stand-in icons where the game's would
// be (the mission type's on the left, each reward's in its line).
void MissionListScene(const std::wstring& path, int width)
{
    namespace ml = prk::missionmap::list;
    const ml::Metrics m = ml::MetricsFor(1.0f);
    ml::EnsureFonts(1.0f);
    std::vector<ml::Row> rows = {
        {L"Hello... I know I am abusing...", {L"Nano Crystal (Porcupine Barrier)", L"Nano Crystal (Skill Wrangler (Inferior))"}, 16672, 5250, false},
        {L"There is no reason for you t...", {L"Bio.Metamor Cluster - Bright (Chest)"}, 20853, 4414, true},
        {L"Hi, I represent a very influ...", {L"Inferior Kevlar Body Armor", L"Inferior Heated Plasteel Armor Helmet"}, 23850, 4250, false},
        {L"When all the lies of the pro...", {L"Head Implant: Disease AC, Shiny"}, 15268, 3545, false},
        {L"I have a business proposal f...", {L"Flawed Westinghouse IM-50 Plasma Burner"}, 16093, 5766, false},
    };
    const int h = ml::Height(m, rows);
    Canvas list;
    list.Reset(width, h);
    ml::Paint(list, m, rows);
    const int pad = 20;
    Canvas c;
    c.Reset(width + 2 * pad, h + 2 * pad);
    // The mission window's dark blue under it.
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x)
            c.Blend(x, y, 0x101C28, 1.0f);
    c.Paste(list, pad, pad);
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const RECT r = ml::IconRect(m, rows, i); // the mission type's icon
        FakeIcon(c, pad + r.left, pad + r.top, m.icon, kIconRgb[(i * 3) % 10]);
        for (int j = 0; j < static_cast<int>(rows[static_cast<size_t>(i)].rewards.size()); ++j) { // each reward's
            const RECT q = ml::RewardIconRect(m, rows, i, j);
            FakeIcon(c, pad + q.left, pad + q.top, m.rewardIcon, kIconRgb[(i * 3 + j + 5) % 10]);
        }
    }
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

// A stand-in for one of the game's own views (a button, a text field): a grey box.
void FakeView(Canvas& c, int x, int y, int w, int h, uint32_t fill)
{
    for (int yy = y; yy < y + h; ++yy)
        for (int xx = x; xx < x + w; ++xx)
            c.Blend(xx, yy, (yy == y || yy == y + h - 1 || xx == x || xx == x + w - 1) ? 0x6A7480 : fill, 1.0f);
}

// The chosen reward: the mission window's row in its three states (stand-ins for the game's icon and buttons), and
// the Mission Reward window's painted parts with stand-ins for the game's text fields and button, as laid out.
void RewardScene(const std::wstring& path)
{
    namespace mp = prk::mishroll::paint;
    mp::EnsureFonts();
    const int rowW = 300, pad = 16, lineW = 380, lineH = 22;
    std::vector<mp::RowState> states(3);
    states[0].kind = mp::RowState::kChecking;
    states[1].kind = mp::RowState::kNone;
    states[2].kind = mp::RowState::kChosen;
    states[2].name = L"8 - 15 NCU Memory";
    states[2].ql = 50;
    states[2].lo = 40;
    states[2].hi = 50;
    states[2].cost = 56000;
    const int popupH = 3 * (lineH + 4) + 12;
    Canvas c;
    c.Reset(pad * 3 + rowW + lineW + 12, pad * 2 + std::max(3 * (mp::kRowH + 8), popupH));
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x)
            c.Blend(x, y, 0x101C28, 1.0f);
    for (int i = 0; i < 3; ++i) {
        Canvas row;
        row.Reset(rowW, mp::kRowH);
        mp::PaintRow(row, states[static_cast<size_t>(i)]);
        const int x = pad, y = pad + i * (mp::kRowH + 8);
        c.Paste(row, x, y);
        if (i == 2) {
            const RECT r = mp::RowIconRect(rowW, mp::kRowH);
            FakeIcon(c, x + r.left, y + r.top, mp::kRowIcon, kIconRgb[3]);
        }
        for (int b = 0; b < 2; ++b) {
            const RECT r = mp::RowButtonRect(b, rowW, mp::kRowH);
            FakeView(c, x + r.left, y + r.top, r.right - r.left, r.bottom - r.top, 0x3A4450);
        }
    }
    // The window on its background: "Item ID:" [field] "QL:" [field] [Choose reward], the item the id is, the
    // server's answer.
    const int px = pad * 2 + rowW;
    Canvas bg;
    bg.Reset(lineW + 12, popupH);
    mp::PaintBackground(bg);
    c.Paste(bg, px - 6, pad - 6);
    int y = pad;
    auto line = [&](int x, int w, const wchar_t* text, uint32_t rgb) {
        Canvas l;
        l.Reset(w, lineH);
        mp::PaintLine(l, text, rgb);
        c.Paste(l, x, y);
    };
    line(px, 60, L"Item ID:", mp::kTextRgb);
    FakeView(c, px + 60, y + 1, 80, 20, 0x1A1F26);
    line(px + 150, 34, L"QL:", mp::kTextRgb);
    FakeView(c, px + 184, y + 1, 40, 20, 0x1A1F26);
    FakeView(c, px + 234, y + 1, 110, 20, 0x3A4450);
    y += lineH + 4;
    line(px, lineW, L"8 - 15 NCU Memory  (QL 40)", mp::kTextRgb);
    y += lineH + 4;
    line(px, lineW, L"8 - 15 NCU Memory can be chosen at QL 40-50.", mp::kBadRgb);
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

// The missing-buff alert: the /auras picker (Medical, some lines watched) and the alert at 100% and 150% (three
// missing lines, two on you and one on the target), plus the unlocked sample; stand-in icons.
void AurasScene(const std::wstring& path)
{
    namespace au = prk::auras::paint;
    au::EnsureFonts();
    const std::wstring schools[au::kSchools] = {L"Combat", L"Medical", L"Protection", L"Psi", L"Space"};
    std::vector<au::PickRow> rows = {
        {L"General Agility Buff", true, false},   {L"General Intelligence Buff", true, false}, {L"General Psychic Buff", true, true},
        {L"General Sense Buff", false, false},    {L"General Stamina Buff", true, true, true},       {L"General Strength Buff", true, true},
        {L"Heal over time", false, false},        {L"Doctor Health Buff", false, true, true},        {L"Team Heal", false, false},
        {L"First Aid and Treatment Buff", true, false}, {L"Nano Delta Buff", false, false},    {L"Max Health Buff", true, true},
        {L"Health Regeneration", false, false},   {L"Something extra to scroll", false, false},
    };
    const int pad = 16, ph = au::PickerHeight();
    const au::AlertMetrics m1 = au::AlertMetricsFor(1.0f), m15 = au::AlertMetricsFor(1.5f);
    // Boxes: missing on you, on the target, on both; and one being placed (unlocked).
    struct Shown {
        const wchar_t* label;
        uint32_t rgb;
        bool place;
    };
    const Shown shown[4] = {{L"You", 0xFFC83C, false}, {L"Target", 0xE0503C, false}, {L"Both", 0xF08C3C, false}, {L"You", 0x2FB8A8, true}};
    const int rowW1 = 4 * m1.cellW + 3 * m1.gap * 2, rowW15 = 4 * m15.cellW + 3 * m15.gap * 2;
    Canvas c;
    c.Reset(pad * 3 + au::kPickW + std::max(rowW1, rowW15), pad * 2 + std::max(ph, m1.cellH + m15.cellH + pad));
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x)
            c.Blend(x, y, 0x2A3A30, 1.0f); // the world behind
    Canvas picker;
    picker.Reset(au::kPickW, ph);
    au::PaintPicker(picker, schools, 2, rows, 0, L"No nanos of this school learned");
    c.Paste(picker, pad, pad);
    for (int i = 0; i < au::kVisibleRows; ++i) {
        const RECT r = au::PickIconRect(i);
        FakeIcon(c, pad + r.left, pad + r.top, au::kRowIcon, kIconRgb[i % 10]);
    }
    const int ax = pad * 2 + au::kPickW;
    int y = pad;
    for (const auto* mm : {&m1, &m15}) {
        for (int i = 0; i < 4; ++i) {
            Canvas box;
            box.Reset(mm->cellW, mm->cellH);
            au::PaintCard(box, *mm, shown[i].label, shown[i].rgb, shown[i].place);
            const int bx = ax + i * (mm->cellW + 2 * mm->gap);
            c.Paste(box, bx, y);
            const RECT r = au::AlertIconRect(*mm);
            FakeIcon(c, bx + r.left, y + r.top, r.right - r.left, kIconRgb[(i + 3) % 10]);
        }
        y += mm->cellH + pad;
    }
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());

    // The picker resized by the player: wider, and short (a part row left over at the bottom).
    const int rw = 560, rh = au::PickerHeight(5) + 12;
    au::SetPickerSize(rw, rh);
    Canvas resized;
    resized.Reset(rw + 2 * pad, rh + 2 * pad);
    for (int yy = 0; yy < resized.h; ++yy)
        for (int x = 0; x < resized.w; ++x)
            resized.Blend(x, yy, 0x2A3A30, 1.0f);
    Canvas shortPicker;
    shortPicker.Reset(rw, rh);
    au::PaintPicker(shortPicker, schools, 2, rows, 3, L"No nanos of this school learned");
    resized.Paste(shortPicker, pad, pad);
    for (int i = 0; i < au::VisibleRows(); ++i) {
        const RECT r = au::PickIconRect(i);
        FakeIcon(resized, pad + r.left, pad + r.top, au::kRowIcon, kIconRgb[(i + 3) % 10]);
    }
    au::SetPickerSize(au::kPickW, ph);
    const std::wstring resizedPath = path.substr(0, path.size() - 4) + L"_resized.png";
    if (SavePng(resized, resizedPath))
        wprintf(L"%ls\n", resizedPath.c_str());
}

// The team loot popup: a roll (Need hovered), another (Greed pressed), a NODROP choice nearly out of time, a row
// whose item has no icon; beside them the results list (two items: you won one, someone else the other, a pass); the
// choice icons large at the top. Stand-in icons for the game's.
void LootScene(const std::wstring& path)
{
    namespace lp = prk::lootroll::paint;
    lp::EnsureFonts();
    struct Shown {
        lp::RowView v;
        float fraction;
        int seconds;
    };
    std::vector<Shown> rows(4);
    rows[0].v.name = L"Nanobot Infusion Device";
    rows[0].v.ql = 1;
    rows[0].v.buttons = {L"Need", L"Greed", L"Pass"};
    rows[0].v.hover = 0;
    rows[0].fraction = 0.92f;
    rows[0].seconds = 166;
    rows[1].v.name = L"Kyr'Ozch Data Core, a long name that won't fit in the row";
    rows[1].v.ql = 230;
    rows[0].v.nameRgb = 0xFFFFFFFF; // (the game's TextColors.xml: normal, quest, unknown, exotic; below: trash, social)
    rows[1].v.nameRgb = 0xFF219CFF;
    rows[2].v.nameRgb = 0xFFDEDE42;
    rows[3].v.nameRgb = 0xFFF3AF67;
    rows[1].v.buttons = {L"Need", L"Greed", L"Pass"};
    rows[1].v.hover = 1;
    rows[1].v.pressed = 1;
    rows[1].fraction = 0.45f;
    rows[1].seconds = 81;
    rows[2].v.name = L"Nanobot Infusion Device";
    rows[2].v.ql = 1;
    rows[2].v.tag = L"NODROP";
    rows[2].v.buttons = {L"Take", L"Release", L"Forfeit"};
    rows[2].v.hover = 2;
    rows[2].fraction = 0.12f;
    rows[2].seconds = 7;
    rows[3].v.name = L"Something Unknown";
    rows[3].v.buttons = {L"Need", L"Greed", L"Pass"};
    rows[3].v.hasIcon = false;
    rows[3].v.hover = 2;
    rows[3].fraction = 0.7f;
    rows[3].seconds = 126;
    std::vector<lp::ResultView> results(2);
    results[0].name = L"Nanobot Infusion Device";
    results[0].ql = 1;
    results[0].lines = {{L"You", lp::kNeed, 73, true, true}, {L"Sarky", lp::kNeed, 1}, {L"Virtuelle", lp::kGreed, 81}};
    results[1].name = L"Ring of Zern";
    results[1].ql = 9;
    results[0].nameRgb = 0xFF909090;
    results[1].nameRgb = 0xFFFB93C6;
    results[1].lines = {{L"Megavoltz", lp::kNeed, 76, true}, {L"You", lp::kNeed, 48, false, true}, {L"Virtuelle", lp::kGreed, 14},
                        {L"Goldbeam", lp::kPass, 0}};
    const int pad = 16, gap = 4, top = 70;
    const int resH = std::min(lp::ResultsHeight(results), lp::kResMaxH);
    Canvas c;
    c.Reset(lp::kW + lp::kResW + 3 * pad, top + std::max(static_cast<int>(rows.size()) * (lp::kH + gap), resH) + pad);
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x)
            c.Blend(x, y, 0x2A3A30, 1.0f); // the world behind
    for (int i = 0; i < 3; ++i) { // the icons, large and at the list's size
        lp::PaintChoiceIcon(c, static_cast<lp::Kind>(i), pad + 26.0f + i * 60.0f, 34.0f, 48.0f, false);
        lp::PaintChoiceIcon(c, static_cast<lp::Kind>(i), pad + 210.0f + i * 34.0f, 34.0f, 24.0f, false);
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        Canvas row;
        row.Reset(lp::kW, lp::kH);
        lp::PaintRow(row, rows[i].v);
        lp::PaintBar(row, rows[i].v.buttons, rows[i].fraction);
        const int y = top + static_cast<int>(i) * (lp::kH + gap);
        c.Paste(row, pad, y);
        if (rows[i].v.hasIcon) {
            const RECT r = lp::IconRect();
            // (item icons have clear margins round their art: the slot shows there)
            FakeIcon(c, pad + r.left + 7, y + r.top + 7, lp::kIcon - 14, kIconRgb[(i * 3 + 2) % 10], 0, false);
        }
    }
    Canvas res;
    res.Reset(lp::kResW, resH);
    const int resOffset = 40; // (scrolled a little: the first result's top hidden under the heading)
    lp::PaintResults(res, results, false, resOffset);
    const int rx = pad * 2 + lp::kW;
    c.Paste(res, rx, top);
    const RECT body = lp::ResultsBody(resH);
    int iy = body.top - resOffset;
    for (size_t i = 0; i < results.size(); iy += lp::ResultItemHeight(results[i++])) {
        const RECT r = lp::ResultIconRect(iy);
        if (r.top >= body.top && r.bottom <= body.bottom) // (in game a cut icon shows its part; not drawn here)
            FakeIcon(c, rx + r.left + 7, top + r.top + 7, r.right - r.left - 14, kIconRgb[(i * 5 + 1) % 10], 0, false);
    }
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

// A way on the minimap as the game's renderer draws it: the dash's picture on each piece (two triangles), filtered.
void DrawDashes(Canvas& c, const std::vector<prk::minimap::rooms::Pos>& line, uint32_t rgb)
{
    namespace mr = prk::minimap::rooms;
    const std::vector<uint32_t> art = mr::PaintDash(rgb);
    auto texel = [&](int x, int y) { return art[static_cast<size_t>(std::clamp(y, 0, mr::kDashArt - 1)) * mr::kDashArt + std::clamp(x, 0, mr::kDashArt - 1)]; };
    for (const mr::DashPiece& p : mr::Dashes(line))
        for (int half = 0; half < 2; ++half) {
            const mr::DashPiece::Corner &a = p.corner[0], &b = p.corner[1 + half], &d = p.corner[2 + half];
            const float area = (b.at.x - a.at.x) * (d.at.z - a.at.z) - (b.at.z - a.at.z) * (d.at.x - a.at.x);
            if (std::fabs(area) < 1e-5f)
                continue;
            for (int y = static_cast<int>(std::min({a.at.z, b.at.z, d.at.z})) - 1; y <= std::max({a.at.z, b.at.z, d.at.z}); ++y)
                for (int x = static_cast<int>(std::min({a.at.x, b.at.x, d.at.x})) - 1; x <= std::max({a.at.x, b.at.x, d.at.x}); ++x) {
                    const float px = x + 0.5f - a.at.x, py = y + 0.5f - a.at.z;
                    const float wb = (px * (d.at.z - a.at.z) - py * (d.at.x - a.at.x)) / area, wd = (py * (b.at.x - a.at.x) - px * (b.at.z - a.at.z)) / area;
                    if (wb < 0.0f || wd < 0.0f || wb + wd >= 1.0f)
                        continue;
                    const float u = (a.u + (b.u - a.u) * wb + (d.u - a.u) * wd) * mr::kDashArt - 0.5f, v = (a.v + (b.v - a.v) * wb + (d.v - a.v) * wd) * mr::kDashArt - 0.5f;
                    const int tx = static_cast<int>(std::floor(u)), ty = static_cast<int>(std::floor(v));
                    float ch[4] = {};
                    for (int k = 0; k < 4; ++k) {
                        const float w = (k & 1 ? u - tx : 1.0f - u + tx) * (k & 2 ? v - ty : 1.0f - v + ty);
                        const uint32_t t = texel(tx + (k & 1), ty + (k >> 1));
                        for (int i = 0; i < 4; ++i)
                            ch[i] += ((t >> (i * 8)) & 0xFF) * w;
                    }
                    c.Blend(x, y, (static_cast<uint32_t>(ch[2] + 0.5f) << 16) | (static_cast<uint32_t>(ch[1] + 0.5f) << 8) | static_cast<uint32_t>(ch[0] + 0.5f), ch[3] / 255.0f);
                }
        }
}

// A made-up mission on the minimap, its rooms walled: the floor you came in on (down is onward, back is out), then the
// last one (no lift further down: the boss's is onward, back is up), as lines over the world. (The colours and widths of minimap.cpp).
void DungeonScene(const std::wstring& path)
{
    namespace mr = prk::minimap::rooms;
    auto room = [](uint32_t id, float x, float z, std::vector<const char*> rows) {
        mr::Room r;
        r.id = id;
        r.size = 2.0f;
        r.w = static_cast<int>(strlen(rows[0]));
        r.h = static_cast<int>(rows.size());
        r.origin = {x + 1.0f, z + 1.0f};
        r.stepI = {2.0f, 0.0f};
        r.stepJ = {0.0f, 2.0f};
        for (const char* row : rows)
            for (const char* c = row; *c; ++c)
                r.tiles.push_back(*c == '#');
        return r;
    };
    std::vector<mr::Room> list = {
        room(0, 0, 0, {"####################", "####################", "####................", "####................", "####................",
                       "####................", "####................", "####................", "####................", "####................",
                       "####................", "####................", "####################", "####################"}), // the hallway, C-shaped
        room(1, 8, 4, {"########", "########", "########", "########", "########"}),
        room(2, 24, 4, {"########", "########", "########", "########", "########"}),
        room(3, 8, 14, {"##########", "##########", "##########", "##########", "##########"}),
        room(4, 28, 14, {"######", "######", "######", "######", "######"}),
        room(5, -10, 6, {"#####", "#####", "#####", "#####", "#####", "#####"}),
        room(6, 40, 20, {"#####", "#####", "#####", "#####", "#####"}),
        room(7, 10, 28, {"######", "######", "######", "######"}),
        room(8, 24, 28, {"#######", "#######", "##.....", "##....."}),
    };
    const std::vector<mr::Door> doors = {{{15, 4}, 0}, {{33, 4}, 0}, {{8, 19}, 0}, {{28, 19}, 0}, {{0, 11}, 0}, {{40, 25}, 0}, {{15, 28}, 0}, {{27, 28}, 0}};
    mr::Plan plan;
    plan.Build(list, doors);
    mr::Trip trip;
    trip.entered = true;
    trip.entrance = {14, 33};
    const std::vector<mr::LiftAt> floors[2] = {{{mr::LiftKind::Down, {46, 27}, 0}}, {{mr::LiftKind::Boss, {-6, 14}, 0}, {mr::LiftKind::Up, {46, 27}, 0}}};
    const mr::Pos me{36, 10};
    mr::Learn(&trip, floors[0]);
    constexpr float ppm = 3.4f;
    constexpr int side = 240, pad = 16;
    Canvas c;
    c.Reset(side * 2 + pad * 3, side + pad * 2);
    Backdrop(c);
    const mr::Pos mid{22, 16};
    for (int n = 0; n < 2; ++n) {
        Canvas m;
        m.Reset(side, side);
        const float cx = side * 0.5f, cy = side * 0.5f;
        auto X = [&](mr::Pos p) { return cx + (p.x - mid.x) * ppm; };
        auto Y = [&](mr::Pos p) { return cy - (p.z - mid.z) * ppm; };
        auto lines = [&](float width, uint32_t rgb) {
            for (size_t k = 0; k < list.size(); ++k)
                for (const mr::Wall& w : plan.Walls(k))
                    m.Line(X(w.a), Y(w.a), X(w.b), Y(w.b), width, rgb, 1.0f);
        };
        lines(3.5f, 0x0C0E10);
        lines(1.5f, 0xD6DDE2);
        trip.entryFloor = n ? -1 : 0; // (the second picture is another floor)
        std::vector<mr::Pos> goals[2];
        mr::GoalsOn(trip, floors[n], 0, &goals[0], &goals[1]);
        for (int way = 1; way >= 0; --way) {
            std::vector<mr::Pos> found, l;
            plan.Route(plan.Reach(0, goals[way]), me, &found);
            for (const mr::Pos& p : found)
                l.push_back({X(p), Y(p)});
            DrawDashes(m, l, way ? mr::kBackRgb : mr::kOnwardRgb);
        }
        std::vector<mr::LiftAt> marks = floors[n];
        if (!n)
            marks.push_back({mr::LiftKind::Exit, trip.entrance, 0});
        for (const mr::LiftAt& l : marks) {
            const std::vector<uint32_t> art = mr::PaintLift(l.kind, l.kind == mr::LiftKind::Up || l.kind == mr::LiftKind::Exit);
            for (int y = 0; y < mr::kLiftArt; ++y)
                for (int x = 0; x < mr::kLiftArt; ++x) {
                    const uint32_t v = art[static_cast<size_t>(y) * mr::kLiftArt + x];
                    m.Blend(static_cast<int>(X(l.at)) - mr::kLiftArt / 2 + x, static_cast<int>(Y(l.at)) - mr::kLiftArt / 2 + y, v & 0xFFFFFF, (v >> 24) / 255.0f);
                }
        }
        for (int k = 0; k < 9; ++k) { // you: outlined, as PlayerArrow does it
            const float dx = static_cast<float>((k + 5) % 9 % 3 - 1), dy = static_cast<float>((k + 5) % 9 / 3 - 1); // (0, 0) last
            m.Polygon({{X(me) + dx, Y(me) - 5 + dy}, {X(me) + 4 + dx, Y(me) + 4 + dy}, {X(me) - 4 + dx, Y(me) + 4 + dy}}, k == 8 ? 0xFFECAA : 0x000000, 1.0f);
        }
        c.Paste(m, pad + n * (side + pad), pad);
    }
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

// The raid frames: a full raid (hurt, out of nano, dead, out of range, one targeted), in its box at three widths, then two teams locked.
void RaidScene(const std::wstring& path)
{
    namespace rp = prk::raidframes::paint;
    static rp::Icon icons[16];
    for (int i = 1; i <= 15; ++i) {
        Image im;
        if (i != 13 && !g_iconDir.empty() && LoadPng(g_iconDir + L"\\GFX_GUI_ICON_PROFESSION_" + std::to_wstring(i) + L".png", &im))
            icons[i] = rp::Icon{im.w, im.h, im.argb};
    }
    const wchar_t* names[36] = {L"Goalkeeper", L"Sarky", L"Virtuelle", L"Megavoltz", L"Goldbeam", L"Needle", L"Jimmy", L"Raldor", L"Amaran",
                                L"Hartdir", L"Gruikess", L"Danameless", L"Twistex", L"Mindbug", L"Pollux", L"Kobe", L"Wagyu", L"Nardil",
                                L"Shadyliu", L"Ykonachei", L"Nusteh", L"Anarchistdoc", L"Fixxer", L"Trox", L"Solitus", L"Opifex", L"Nanomage",
                                L"Atrox", L"Leetmaster", L"Notumking", L"Clondyke", L"Omnidoc", L"Rubikite", L"Borealis", L"Tiredsoldier", L"Zern"};
    const int professions[14] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15};
    std::vector<rp::Team> raid;
    for (int t = 0; t < 6; ++t) {
        rp::Team team{t, {}};
        for (int i = 0; i < (t == 5 ? 4 : 6); ++i) {
            const int n = t * 6 + i;
            rp::Member m;
            m.name = names[n];
            const rp::Icon& icon = icons[professions[(n * 5) % 14]];
            m.icon = icon.w ? &icon : nullptr;
            m.health = n % 3 == 0 ? 1.0f : 1.0f - (n * 37 % 88) / 100.0f;
            m.nano = n % 4 == 0 ? 1.0f : 1.0f - (n * 29 % 90) / 100.0f;
            m.leader = n == 0;
            m.inRange = n % 8 != 6;
            m.dead = n == 16;
            m.target = n == 8;
            team.members.push_back(m);
        }
        raid.push_back(team);
    }
    // drop: Needle (team 1) is being dragged, over that team.
    auto draw = [](std::vector<rp::Team> teams, int width, float scale, bool locked, int drop = -1) {
        rp::EnsureFonts(scale);
        std::vector<int> sizes;
        for (const rp::Team& t : teams)
            sizes.push_back(static_cast<int>(t.members.size()) + (drop >= 0 && t.members.size() < rp::kPerTeam ? 1 : 0));
        if (drop >= 0)
            teams[0].members[5].lifted = true;
        const rp::Layout l = rp::Fit(sizes, width, 1024, 1000, scale, locked);
        Canvas f;
        f.Reset(l.w, l.h);
        if (!locked)
            rp::PaintBox(f, l, scale);
        for (size_t t = 0; t < teams.size(); ++t) {
            const bool over = teams[t].number == drop, room = teams[t].members.size() < rp::kPerTeam;
            rp::PaintHeading(f, l.teams[t], teams[t].number, scale, !over ? rp::Heading::Normal : room ? rp::Heading::Lit : rp::Heading::Full);
            if (drop >= 0 && room)
                rp::PaintSlot(f, rp::CellRect(l, static_cast<int>(t), static_cast<int>(teams[t].members.size()), scale), over, scale);
            for (size_t i = 0; i < teams[t].members.size(); ++i)
                rp::PaintCell(f, rp::CellRect(l, static_cast<int>(t), static_cast<int>(i), scale), teams[t].members[i], scale);
        }
        return f;
    };
    // The box at three widths (unlocked), then locked: two teams in the widest.
    const Canvas wide = draw(raid, rp::DefaultWidth(1.0f), 1.0f, false), mid = draw(raid, 400, 1.0f, false), slim = draw(raid, 230, 1.0f, false);
    const Canvas two = draw(std::vector<rp::Team>(raid.begin(), raid.begin() + 2), rp::DefaultWidth(1.0f), 1.0f, true);
    // A member dragged from team 1 to team 6, over a full team, and the leader's right-click menu.
    std::vector<rp::Team> some{raid[0], raid[1], raid[5], rp::Team{2, {}}};
    const Canvas drag = draw(some, 440, 1.0f, false, 5), full = draw(some, 440, 1.0f, false, 1);
    Canvas carried, menu;
    carried.Reset(104, 32);
    rp::PaintCell(carried, RECT{0, 0, 104, 32}, raid[0].members[5], 1.0f);
    const std::vector<std::wstring> entries{L"Make Sarky leader", L"Kick Sarky"};
    menu.Reset(rp::MenuWidth(entries, 1.0f), rp::MenuHeight(2, 1.0f));
    rp::PaintMenu(menu, entries, 0, 1.0f);
    Canvas d;
    d.Reset(drag.w + full.w + menu.w + 64, drag.h + 32);
    Backdrop(d);
    d.Paste(drag, 16, 16);
    d.Paste(carried, 290, 170);
    d.Paste(full, drag.w + 32, 16);
    d.Paste(carried, drag.w + 170, 120);
    d.Paste(menu, drag.w + full.w + 48, 40);
    if (SavePng(d, path.substr(0, path.size() - 4) + L"_leader.png"))
        wprintf(L"raid_frames_leader.png\n");
    const int pad = 16;
    Canvas c;
    c.Reset(wide.w + slim.w + 3 * pad, std::max(wide.h + mid.h + pad, slim.h) + 2 * pad);
    Backdrop(c);
    c.Paste(wide, pad, pad);
    c.Paste(mid, pad, wide.h + 2 * pad);
    c.Paste(two, mid.w + 2 * pad, wide.h + 2 * pad);
    c.Paste(slim, wide.w + 2 * pad, pad);
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

// The damage meter's post as the game's info window shows its page: HTMLParser_c's tags it uses (br, center, font with
// color and face=large, /font), in the game's Verdana, spaces as wide as they are, no wrapping. Under it the chat line.
void DrawPost(Canvas& c, const std::wstring& line, int x0, int y0, int w)
{
    static prk::raster::Font text, large;
    static const bool ok = text.Create(L"Verdana", -13, 400) && large.Create(L"Verdana", -16, 400);
    // (the game's letters sit on whole pixels, each as wide as GDI makes it at that size)
    static const auto measure = [](int px) {
        std::vector<int> w(256, 7);
        HDC dc = CreateCompatibleDC(nullptr);
        HFONT font = CreateFontW(px, 0, 0, 0, 400, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, 0, NONANTIALIASED_QUALITY, 0, L"verdana");
        HGDIOBJ old = SelectObject(dc, font);
        for (int i = 32; i < 256; ++i) {
            const wchar_t ch = static_cast<wchar_t>(i);
            SIZE size{};
            if (GetTextExtentPoint32W(dc, &ch, 1, &size))
                w[i] = size.cx;
        }
        SelectObject(dc, old);
        DeleteObject(font);
        DeleteDC(dc);
        return w;
    };
    static const std::vector<int> textW = measure(13), largeW = measure(16);
    auto widthOf = [&](const std::wstring& s, bool big) {
        int w = 0;
        for (wchar_t ch : s)
            w += (big ? largeW : textW)[ch < 256 ? ch : L'x'];
        return static_cast<float>(w);
    };
    const size_t from = line.find(L"text://"), to = line.find(L"\">");
    if (!ok || from == std::wstring::npos || to == std::wstring::npos)
        return;
    const std::wstring page = line.substr(from + 7, to - from - 7);
    struct Style { uint32_t rgb; bool large; };
    struct Run { std::wstring s; Style style; const Image* icon = nullptr; };
    std::vector<Style> styles{{0x66AA66, false}};
    std::vector<Run> runs;
    bool center = false;
    int y = y0;
    auto flush = [&](bool always) {
        float width = 0.0f, height = text.Height();
        for (const Run& r : runs) {
            if (r.icon) {
                width += r.icon->w;
                height = std::max(height, static_cast<float>(r.icon->h));
                continue;
            }
            width += widthOf(r.s, r.style.large);
            if (r.s.find_first_not_of(L' ') != std::wstring::npos) // (spaces don't make a line higher)
                height = std::max(height, (r.style.large ? large : text).Height());
        }
        float x = center ? x0 + (w - width) * 0.5f : static_cast<float>(x0);
        for (const Run& r : runs) {
            if (r.icon) {
                DrawIcon(c, *r.icon, static_cast<int>(x), y, r.icon->w);
                x += r.icon->w;
                continue;
            }
            const auto& f = r.style.large ? large : text;
            for (wchar_t ch : r.s) {
                const float cw = widthOf(std::wstring(1, ch), r.style.large);
                c.Mask(static_cast<int>(x), y + static_cast<int>(height - f.Height()) / 2, prk::raster::Rasterize(f, &ch, 1, 0, 0, static_cast<int>(cw) + 3, static_cast<int>(f.Height()) + 2), r.style.rgb, 1.0f);
                x += cw;
            }
        }
        if (always || !runs.empty())
            y += static_cast<int>(std::ceil(height));
        runs.clear();
    };
    for (size_t i = 0; i < page.size();) {
        if (page[i] != L'<') {
            const size_t e = std::min(page.find(L'<', i), page.size());
            runs.push_back({page.substr(i, e - i), styles.back(), nullptr});
            i = e;
            continue;
        }
        const size_t e = page.find(L'>', i);
        const std::wstring tag = page.substr(i + 1, e - i - 1);
        i = e + 1;
        if (tag == L"br") {
            flush(true);
        } else if (tag == L"center" || tag == L"/center") {
            flush(false);
            center = tag[0] != L'/';
        } else if (tag.rfind(L"img src=tdb://id:", 0) == 0) {
            // (the game's icon if it's been put in the icons folder by its name, else a square)
            static std::map<std::wstring, Image> icons;
            const std::wstring name = tag.substr(17);
            auto it = icons.find(name);
            if (it == icons.end()) {
                Image im;
                if (g_iconDir.empty() || !LoadPng(g_iconDir + L"\\" + name + L".png", &im))
                    wprintf(L"no %ls.png in the icons folder\n", name.c_str());
                it = icons.emplace(name, std::move(im)).first;
            }
            runs.push_back({L"", styles.back(), &it->second});
        } else if (tag == L"i") {
            styles.push_back({styles.back().rgb, true}); // (font 11, italic: 16 px as the large one; only used for spaces)
        } else if (tag == L"/font" || tag == L"/i") {
            if (styles.size() > 1)
                styles.pop_back();
        } else if (tag.rfind(L"font", 0) == 0) {
            Style st = styles.back();
            const size_t at = tag.find(L"color=");
            const std::wstring v = at == std::wstring::npos ? L"" : tag.substr(at + 6, tag.find(L' ', at) - at - 6);
            st.rgb = v == L"white" ? 0xFFFFFF : v == L"silver" ? 0xC0C0C0 : v[0] == L'#' ? std::wcstoul(v.c_str() + 1, nullptr, 16) : 0xFF00FF;
            st.large = st.large || tag.find(L"face=large") != std::wstring::npos;
            styles.push_back(st);
        } else {
            wprintf(L"the post has a tag the preview doesn't know: %ls\n", tag.c_str());
        }
    }
    flush(false);
}

// A team of six, a raid of 24 and one player's.
void PostScene(const std::wstring& path)
{
    namespace dm = prk::meter;
    auto group = [](int people) {
        const wchar_t* names[] = {L"Neonblade", L"Hexafix", L"Tradewind", L"Gearhart", L"Averylongname", L"Doc", L"Sarky", L"Virtuelle"};
        const int professions[] = {1, 6, 7, 3, 9, 10, 15, 11};
        dm::Data d;
        uint32_t now = 1000;
        for (int hit = 0; hit < 40; ++hit)
            for (int p = 0; p < people; ++p) {
                const int amount = static_cast<int>(18000 / (1.0 + p * 0.55)) + (p == people - 1 ? -900 : 0);
                const wchar_t* source = hit % 4 == 1 ? L"Nanos" : hit % 7 == 3 ? L"Fast Attack" : L"Regular hits";
                d.Add(dm::Hit{static_cast<uint64_t>(p + 1), dm::Who::Player, source, std::max(amount, 60), hit % 5 == 0, professions[p % 8]}, now += 6000 / people, [&] {
                    return std::wstring(names[p % 8]) + (p >= 8 ? std::to_wstring(p) : L"");
                }, [] { return std::wstring(); });
            }
        return d;
    };
    const dm::Data team = group(6), raid = group(24);
    std::vector<std::wstring> lines;
    for (const auto& post : {dm::PostLines(team.session, true, nullptr), dm::PostLines(team.session, true, &team.session.dealers.begin()->second),
                             dm::PostLines(raid.session, true, nullptr)})
        lines.insert(lines.end(), post.begin(), post.end());
    // No line may be longer than the game lets through, however many people.
    size_t longest = 0, most = 0, teamPages = 0;
    for (int people : {1, 2, 3, 6, 7, 12, 24, 36}) {
        const dm::Data d = group(people);
        const auto post = dm::PostLines(d.session, true, nullptr);
        for (const std::wstring& l : post)
            longest = std::max(longest, l.size());
        most = std::max(most, post.size());
        if (people == 6)
            teamPages = post.size();
    }
    wprintf(L"post, longest of all: %zu characters%ls; a team of six at most %zu pages, a raid of 36 %zu\n", longest, longest > dm::kPostMax ? L" - TOO LONG" : L"", teamPages, most);
    constexpr int kW = 405, kH = 210, kPad = 14, kCols = 3;
    const int count = static_cast<int>(lines.size());
    Canvas c;
    c.Reset(kCols * (kW + kPad) + kPad, (count + kCols - 1) / kCols * (kH + kPad) + kPad);
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x)
            c.Blend(x, y, x % (kW + kPad) < kPad || y % (kH + kPad) < kPad ? 0x2A3A30 : 0x101619, 1.0f);
    for (int i = 0; i < count; ++i) {
        DrawPost(c, lines[i], kPad + i % kCols * (kW + kPad) + 10, kPad + i / kCols * (kH + kPad) + 8, kW - 20);
        wprintf(L"post, %zu characters: ...%ls\n", lines[i].size(), lines[i].substr(lines[i].find(L"\">") + 2).c_str());
    }
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

// The /clarity window's content: some features on, some off, the pointer over one.
// The friends window: everyone at a larger size, scrolled down to the ones to add at the least size, and empty.
void FriendsScene(const std::wstring& path)
{
    namespace fp = prk::friends::paint;
    fp::EnsureFonts();
    const wchar_t* offline[] = {L"Ravenlock", L"Brightforge", L"Quillon", L"Moss", L"Tinkerbelle", L"Ashgrove", L"Zephyrine", L"Oldtimer", L"Copperhead"};
    std::vector<fp::Person> people = {{1, L"Neonblade", 220, 1, true, true, fp::ZoneName(655, L"Andromeda")},
                                      {2, L"Hexafix", 218, 4, true, true, fp::ZoneName(1186, L"")},
                                      {3, L"Averylongcharacter", 205, 11, true, true, L"Unicorn Outpost to sector 7"},
                                      {4, L"Gearhart", 150, 3, true, true, fp::ZoneName(80804, L"")},
                                      {5, L"", 0, 0, true, false},
                                      {6, L"Tradewind", 220, 7, false, false, L"", L"Secondchar"},
                                      {7, L"Marrow", 0, 0, false, false, L"", L"Secondchar, Thirdchar"},
                                      {8, L"Lanternjaw", 87, 14, false, false, L"", L"Thirdchar", true}};
    uint32_t id = 20;
    for (const wchar_t* name : offline)
        people.push_back({id, name, 60 + id * 5, id % 12 + 1, true, false}), ++id;
    const std::vector<fp::Row> rows = fp::Rows(people, L"Firstchar");
    const int count = static_cast<int>(rows.size());
    fp::View scrolled;
    scrolled.first = count - fp::kMinRows;
    for (int i = 0; i < count; ++i)
        if (rows[static_cast<size_t>(i)].person.name == L"Tradewind")
            scrolled.hover = i;
    // The Add button is where it's painted, and only there.
    int hits = 0;
    for (int y = 0; y < fp::Height(fp::kMinRows); ++y)
        for (int x = 0; x < fp::kMinW; ++x)
            hits += fp::HitAt(x, y, fp::kMinW, fp::Height(fp::kMinRows), rows, scrolled.first) == scrolled.hover;
    const bool right = rows.size() == people.size() - 1 + 3 && hits == 58 * 17 && scrolled.hover >= 0;
    wprintf(L"friends rows and buttons: %ls\n", right ? L"right" : L"WRONG");
    const int pad = 16, wide = 520;
    Canvas c;
    c.Reset(pad * 3 + wide + fp::kMinW, pad * 2 + fp::Height(count));
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x)
            c.Blend(x, y, 0x2A3A30, 1.0f);
    Canvas m;
    m.Reset(wide, fp::Height(count));
    fp::Paint(m, rows, {});
    c.Paste(m, pad, pad);
    m.Reset(fp::kMinW, fp::Height(fp::kMinRows));
    fp::Paint(m, rows, scrolled);
    c.Paste(m, pad * 2 + wide, pad);
    m.Reset(fp::kMinW, fp::Height(fp::kMinRows));
    fp::Paint(m, {}, {});
    c.Paste(m, pad * 2 + wide, pad * 2 + fp::Height(fp::kMinRows));
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

// The item search window (its frame, title and text field are stand-ins for the game's): what's found (with the game's rdb.db the real ones, its icons "item_<id>.png" in the icons
// folder), a longer one scrolled in a larger window, nothing typed yet.
void ItemSearchScene(const std::wstring& path, const std::wstring& rdb)
{
    namespace is = prk::itemsearch;
    namespace ip = prk::itemsearch::paint;
    ip::EnsureFonts();
    is::Index index;
    if (!rdb.empty())
        if (const std::string error = index.Load(rdb); !error.empty())
            printf("item search: %s\n", error.c_str());
    prk::raster::Font font;
    font.Create(L"Verdana", 12, 400);
    const int pad = 16, wide = 460, edge = 5, bar = 24, field = 28; // the window's edge, its title bar, the text field's row
    const int frameW = edge * 2, frameH = bar + field + edge;
    Canvas c;
    c.Reset(pad * 3 + ip::kMinW + wide + frameW * 2, pad * 3 + (ip::Height(9) + frameH) * 2);
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x)
            c.Blend(x, y, 0x2A3A30, 1.0f);
    const auto list = [&](const char* text, int first, int hover, int w, int h, int x, int y) {
        const auto write = [&](const std::wstring& t, int tx, int ty, uint32_t rgb) {
            const int n = static_cast<int>(t.size());
            c.Mask(tx, ty, prk::raster::Rasterize(font, t.c_str(), n, 0, 0, static_cast<int>(font.TextWidth(t.c_str(), n)) + 2, static_cast<int>(font.Height()) + 2), rgb, 1.0f);
        };
        const auto box = [&](int l, int t, int r, int b, uint32_t rgb) {
            c.RoundRect(static_cast<float>(l), static_cast<float>(t), static_cast<float>(r), static_cast<float>(b), 2.0f, rgb, rgb, 1.0f);
        };
        box(x, y, x + w + frameW, y + h + frameH, 0x3A444C);
        box(x + 1, y + 1, x + w + frameW - 1, y + h + frameH - 1, 0x10161A);
        write(L"Item Search", x + edge + 4, y + 5, 0xD2D6DA);
        write(L"x", x + w + frameW - 16, y + 4, 0xD2D6DA);
        Canvas label;
        label.Reset(ip::kLabelW, ip::kLabelH);
        ip::PaintLabel(label);
        c.Paste(label, x + edge, y + bar + 1);
        const int fx = x + edge + ip::kLabelW;
        box(fx, y + bar + 1, fx + 230, y + bar + 23, 0x4A565F);
        box(fx + 1, y + bar + 2, fx + 229, y + bar + 22, 0x05080A);
        write(std::wstring(text, text + strlen(text)) + L"|", fx + 6, y + bar + 4, 0xFFFFFF);
        x += edge;
        y += bar + field;
        ip::List l;
        l.first = first;
        l.hover = hover;
        std::vector<int> icons;
        const int places = ip::RowsIn(h);
        if (!index.items.empty()) {
            constexpr uint32_t kRarity[6] = {0xFFFFFF, 0x9A9A9A, 0xFFFFFF, 0xF0A030, 0x60A0FF, 0xF080D0};
            const std::vector<is::Hit> hits = index.Search(text);
            l.count = static_cast<int>(hits.size());
            for (int i = first; i < l.count && i < first + places; ++i) {
                const is::Item& item = index.items[static_cast<size_t>(hits[static_cast<size_t>(i)].item)];
                l.rows.push_back({std::wstring(item.name.begin(), item.name.end()), kRarity[item.rarity >= 1 && item.rarity <= 5 ? item.rarity : 0],
                                  index.Lowest(item.family), index.Highest(item.family), i == 0});
                icons.push_back(item.icon);
            }
        } else if (*text) {
            l.count = 40;
            for (int i = 0; i < places; ++i) {
                l.rows.push_back({i % 3 ? L"Sample Item" : L"A Sample Item with quite a long name that has to be cut off somewhere", 0xF0F2F4, i % 4 ? 1 : 200, 200, i == 2});
                icons.push_back(0);
            }
        }
        if (l.rows.empty())
            l.note = *text ? L"No item with that name" : L"Type a part of an item's name, or its id";
        Canvas m;
        m.Reset(w, h);
        ip::PaintList(m, l);
        for (int i = 0; i < static_cast<int>(icons.size()); ++i) {
            const RECT r = ip::IconRect(i);
            Image im;
            if (!g_iconDir.empty() && LoadPng(g_iconDir + L"\\item_" + std::to_wstring(icons[static_cast<size_t>(i)]) + L".png", &im))
                DrawIcon(m, im, r.left, r.top, r.right - r.left);
            else
                FakeIcon(m, r.left, r.top, r.right - r.left, kIconRgb[i % 10]);
        }
        c.Paste(m, x, y);
        // A row is where it's painted.
        const RECT r = ip::IconRect(1);
        const int count = l.count;
        const bool right = count < 2 || (ip::RowAt(r.left + 5, r.top + 5, w, h, count, first) == first + 1 && ip::RowAt(r.left, 5, w, h, count, first) == ip::kNone);
        wprintf(L"item search \"%hs\": %d, rows %ls\n", text, count, right ? L"right" : L"WRONG");
    };
    list("ncu memory", 0, 3, ip::kMinW, ip::Height(9), pad, pad);
    list("", 0, ip::kNone, ip::kMinW, ip::Height(9), pad, pad * 2 + ip::Height(9) + frameH);
    list("armor", 40, 44, wide, ip::Height(20), pad * 2 + ip::kMinW + frameW, pad);
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

// The quality slider where it is in game: the last thing in the game's item window (a stand-in for it), under the item's
// text and Back / Forward. One item at three quality levels, its name changing on the way.
void ItemQualityScene(const std::wstring& path)
{
    namespace ip = prk::itemsearch::paint;
    ip::EnsureFonts();
    prk::raster::Font title, body;
    title.Create(L"Verdana", 15, 600);
    body.Create(L"Verdana", 12, 400);
    const auto text = [](Canvas& c, const prk::raster::Font& f, const wchar_t* s, int x, int y, uint32_t rgb) {
        const int n = static_cast<int>(wcslen(s));
        c.Mask(x, y, prk::raster::Rasterize(f, s, n, 0, 0, static_cast<int>(f.TextWidth(s, n)) + 2, static_cast<int>(f.Height()) + 2), rgb, 1.0f);
    };
    struct Shot {
        int ql;
        const wchar_t* name;
        ip::Part hover;
    };
    const Shot shots[] = {{45, L"8 - 15 NCU Memory", ip::kNothing}, {140, L"32 - 63 NCU Memory", ip::kTrack}, {200, L"64 NCU Memory", ip::kLess}};
    const int pad = 16, w = 330, h = 250;
    Canvas c;
    c.Reset(pad + (w + pad) * 3, pad * 2 + h);
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x)
            c.Blend(x, y, 0x2A3A30, 1.0f);
    for (int i = 0; i < 3; ++i) {
        const int x = pad + i * (w + pad);
        c.RoundRect(static_cast<float>(x), pad, static_cast<float>(x + w), pad + h, 3.0f, 0x3A444C, 0x3A444C, 1.0f);
        c.RoundRect(x + 1.0f, pad + 1.0f, x + w - 1.0f, pad + h - 1.0f, 3.0f, 0x10161A, 0x10161A, 1.0f);
        text(c, body, L"Info  (the game's item window)", x + 10, pad + 6, 0x8A96A2);
        text(c, title, shots[i].name, x + 14, pad + 36, 0xFFFFFF);
        text(c, body, (L"Quality level: " + std::to_wstring(shots[i].ql)).c_str(), x + 14, pad + 62, 0xBBBBFF);
        text(c, body, L"(the game's own text)", x + 14, pad + 84, 0x8A96A2);
        text(c, body, L"Back    Forward", x + w - 110, pad + h - ip::kSliderH - 32, 0xD2D6DA);
        ip::Slider s{1, 200, shots[i].ql, {20, 40, 50, 120, 200}, shots[i].hover, shots[i].hover == ip::kTrack};
        Canvas m;
        m.Reset(w - 12, ip::kSliderH);
        ip::PaintSlider(m, s);
        c.Paste(m, x + 6, pad + h - ip::kSliderH - 6);
    }
    // Both ends are reached, and it only goes up along the track, at any width.
    for (const int width : {ip::kSliderMinW, 260, 318, 600})
        for (const int lo : {1, 200}) {
            int from = width, to = 0;
            for (int px = 0; px < width; ++px)
                if (ip::SliderAt(px, 15, width) == ip::kTrack)
                    from = std::min(from, px), to = std::max(to, px);
            bool right = ip::QlAt(from, width, lo, 300) == lo && ip::QlAt(to, width, lo, 300) == 300;
            for (int px = from; px < to; ++px)
                right &= ip::QlAt(px, width, lo, 300) <= ip::QlAt(px + 1, width, lo, 300);
            wprintf(L"quality slider %d px from %d: %ls\n", width, lo, right ? L"right" : L"WRONG");
        }
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

// The damage meter: a fight, a larger window with everyone, one dealer's sources, a list to scroll, and empty.
void MeterScene(const std::wstring& path)
{
    namespace dm = prk::meter;
    namespace dp = prk::meter::paint;
    dp::EnsureFonts();
    dm::Data d;
    struct Sample {
        const wchar_t* name;
        dm::Who who;
        std::vector<std::pair<const wchar_t*, int>> hits;
    };
    const std::vector<Sample> samples = {
        {L"Hexafix", dm::Who::Player, {{L"Regular hits", 389474}, {L"Fast Attack", 70695}, {L"Nanos", 102760}}},
        {L"Neonblade", dm::Who::You, {{L"Regular hits", 1693966}, {L"Nanos", 555611}, {L"Fast Attack", 219867}, {L"Brawling", 196326}, {L"Damage shield", 1508}, {L"Pet: Rusty", 8400}}},
        {L"Tradewind", dm::Who::Player, {{L"Regular hits", 121681}, {L"Nanos", 91466}, {L"Burst", 42596}}},
        {L"Gearhart", dm::Who::Player, {{L"Regular hits", 134985}, {L"Pet: Clanker", 73715}, {L"Fling Shot", 25459}}},
        {L"Averylongcharactername", dm::Who::Player, {{L"Regular hits", 950}}},
    };
    uint32_t now = 1000;
    uint64_t key = 1;
    for (const Sample& s : samples) {
        for (const auto& [what, total] : s.hits)
            for (int i = 0; i < 10; ++i)
                d.Add(dm::Hit{key, s.who, what, total / 10, wcscmp(what, L"Regular hits") == 0 && i % 3 == 0}, now += 700,
                      [&] { return std::wstring(s.name); }, [] { return std::wstring(L"Eradicator Deimos"); });
        ++key;
    }
    // A session of several fights, the last one with two targets.
    dm::Data many;
    const wchar_t* monsters[] = {L"Rollerrat", L"Ancient Cyborg Commander", L"Minibull", L"Eradicator Deimos", L"Dust Brigade Notum Engineer", L"Tara", L"Leet"};
    uint32_t at0 = 5000;
    for (int f = 0; f < 7; ++f) {
        const int hits = 4 + f * f * 9; // (a second apart: the fight lasts hits - 1 seconds)
        for (int i = 0; i < hits; ++i, at0 += 1000)
            many.Add(dm::Hit{static_cast<uint64_t>(i % 3 + 1), i % 3 == 1 ? dm::Who::You : dm::Who::Player, L"Regular hits", 900 + f * 700 + i % 3 * 150, false, 0,
                             static_cast<uint64_t>(f == 6 && i % 4 == 0 ? 99 : f + 1), 21 * 60 + 5 + f * 9},
                     at0, [&] { return std::wstring(samples[static_cast<size_t>(i % 3)].name); },
                     [&] { return std::wstring(f == 6 && i % 4 == 0 ? L"Rollerrat" : monsters[f]); });
        at0 += dm::kIdleMs + 1; // (from the last hit, a second more: the next one starts a fight)
    }
    const auto fights = many.Fights();
    bool right = fights.size() == 7 && fights[0]->Against() == L"Leet" && many.Fight(1) && many.Fight(1)->Against() == L"Rollerrat" && !many.Fight(8);
    long long sum = 0;
    uint32_t time = 0;
    for (size_t i = 0; i < fights.size(); ++i) {
        const int f = 6 - static_cast<int>(i);
        right = right && fights[i]->id == static_cast<unsigned>(f + 1) && fights[i]->ms == static_cast<uint32_t>(3 + f * f * 9) * 1000 && fights[i]->clock == 21 * 60 + 5 + f * 9;
        sum += fights[i]->total, time += fights[i]->ms;
    }
    // The session's time shown: from its first hit, between the fights too, and on after the last; not while logged out.
    // Its DPM is over the fights' time only.
    const uint32_t lastHit = at0 - dm::kIdleMs - 1 - 1000;
    right = right && sum == many.session.total && many.session.ms == time && many.session.Time() == lastHit - 5000;
    dm::Data full = many;
    full.Tick(lastHit + 4000, true);
    full.Tick(lastHit + 7000, false);
    full.Tick(lastHit + 8000, true);
    right = right && full.session.Time() == many.session.Time() + 5000 && full.fight.Time() == many.fight.Time() &&
            full.session.Dpm(sum) == many.session.Dpm(sum);
    for (int i = 0; i < 150; ++i)
        full.Add(dm::Hit{1, dm::Who::You, L"Nanos", 10}, at0 += dm::kIdleMs + 1, [] { return std::wstring(L"x"); }, [] { return std::wstring(L"y"); });
    right = right && full.Fights().size() == dm::kPastMax + 1 && !full.Fight(1) && full.Fights()[0]->id == 157;
    full.Reset();
    full.Tick(at0 + 60000, true); // (nothing to time before the next hit)
    right = right && full.Fights().empty() && full.session.Time() == 0;
    wprintf(L"meter history: %ls\n", right ? L"right" : L"WRONG");
    struct Shot {
        dm::Data data;
        dp::View view;
        int w, rows, hover;
    };
    dp::View scrolled;
    scrolled.first = 2;
    scrolled.post = true;
    scrolled.channels = 7;
    dp::View list, opened;
    list.tab = opened.tab = dp::Tab::History;
    opened.fight = 4;
    const Shot shots[8] = {{d, {}, dp::kMinW, dp::kMinRows, 1},
                           {d, {dp::Tab::Session}, 420, 9, dp::kReset},
                           {d, {dp::Tab::Fight, 0, true, 2, 0, true, 5}, dp::kMinW, 6, dp::kPostIn},
                           {d, scrolled, dp::kMinW, dp::kMinRows, dp::kPostIn + 1},
                           {{}, {}, dp::kMinW, dp::kMinRows, dp::kNone},
                           {many, list, dp::kMinW, dp::kMinRows, 1},
                           {many, opened, dp::kMinW, dp::kMinRows, dp::kBack},
                           {many, list, 420, 8, dp::kNone}};
    const int pad = 16;
    Canvas c;
    c.Reset(pad * 4 + dp::kMinW * 2 + 420, pad * 4 + dp::Height(6) + dp::Height(9) + dp::Height(8));
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x)
            c.Blend(x, y, 0x2A3A30, 1.0f);
    const int third = pad * 3 + dp::Height(6) + dp::Height(9);
    const POINT at[8] = {{pad, pad}, {pad * 3 + dp::kMinW * 2, pad}, {pad * 2 + dp::kMinW, pad}, {pad, pad * 2 + dp::Height(6)}, {pad * 2 + dp::kMinW, pad * 2 + dp::Height(6)},
                         {pad, third}, {pad * 2 + dp::kMinW, third}, {pad * 3 + dp::kMinW * 2, third}};
    for (int i = 0; i < 8; ++i) {
        Canvas m;
        m.Reset(shots[i].w, dp::Height(shots[i].rows));
        dp::Paint(m, shots[i].data, shots[i].view, shots[i].hover);
        c.Paste(m, at[i].x, at[i].y);
    }
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

void MenuScene(const std::wstring& path)
{
    namespace mp = prk::menu::paint;
    mp::EnsureFonts();
    const std::vector<mp::Feature> features = {
        {L"Floating Combat Text", L"Crisp damage, heal and nano numbers over the target", true},
        {L"Nameplates", L"Framed names, health bars on your targets", true},
        {L"Frames", L"Your health and nano, fight target and nano target", true},
        {L"Timer Bars Locked", L"The game's timer bars stay where you put them", true},
        {L"Minimap", L"Indoors: walls, lifts and the way on  (Alt+M)", true},
        {L"Raid Frames", L"In a raid: everyone's health and nano, click to target  (Alt+R)", true},
        {L"Action Bars", L"The shortcut bars in one frame, with keys and XP", false},
        {L"Buff Frame", L"Buffs and debuffs with the time left", false},
        {L"Missing Buff Alert", L"Icons for nano lines you're missing", true},
        {L"Team Loot Popup", L"Need, Greed or Pass with a timer, and the results", true},
        {L"Team Window Loot Options", L"The team's loot rule and your automatic passes", true},
        {L"Advanced Mission Terminal", L"Map, mission list and chosen reward", true},
        {L"Hide Alien Smoke", L"The heavy smoke under the alien ships", true},
        {L"Alien Mission Map", L"Rooms in green on alien mission maps", false},
    };
    const int pad = 16;
    Canvas c;
    c.Reset(mp::kW + 2 * pad, mp::Height(static_cast<int>(features.size())) + 2 * pad);
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x)
            c.Blend(x, y, 0x2A3A30, 1.0f);
    Canvas m;
    m.Reset(mp::kW, mp::Height(static_cast<int>(features.size())));
    mp::Paint(m, L"0.1.27", features, 4);
    c.Paste(m, pad, pad);
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

// The team window's loot options: as wide as the roll-up column and wider; leading (nothing set yet, rolling for blue
// with the pointer on a box, leader only: no roll rows), a member of a team that rolls, no team.
void TeamLootScene(const std::wstring& path)
{
    namespace tp = prk::teamloot::paint;
    tp::State s[5];
    s[0].canSet = true;
    s[0].rule = tp::kRuleRoll;
    s[0].hover = s[0].open = tp::kPassField;
    s[0].pass = 2;
    s[1].canSet = true;
    s[1].rule = tp::kRuleRoll;
    s[1].level = 3;
    s[1].pass = 5;
    s[1].hover = s[1].open = tp::kLevelField;
    s[2].canSet = true;
    s[2].rule = tp::kRuleLeader;
    s[2].hover = tp::kFirstRule;
    s[3].note = L"leader sets it";
    s[3].rule = tp::kRuleRoll;
    s[3].level = 0;
    s[4].note = L"no team";
    const int widths[2] = {192, 300}, pad = 12;
    Canvas c;
    c.Reset(widths[0] + widths[1] + tp::kListW + 4 * pad, 5 * (tp::kFullH + pad) + pad);
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x)
            c.Blend(x, y, 0x2A3A30, 1.0f);
    for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 2; ++j) {
            Canvas m;
            m.Reset(widths[j], tp::Height(s[i].rule));
            tp::Paint(m, s[i]);
            c.Paste(m, pad + j * (widths[0] + pad), pad + i * (tp::kFullH + pad));
        }
    for (int i = 0; i < 2; ++i) { // the open lists
        Canvas m;
        m.Reset(tp::kListW, tp::ListH(s[i].open));
        tp::PaintList(m, s[i], 3 - i);
        c.Paste(m, widths[0] + widths[1] + 3 * pad, pad + i * (tp::ListH(tp::kPassField) + pad));
    }
    if (!SavePng(c, path))
        fwprintf(stderr, L"couldn't write %ls\n", path.c_str());
    else
        wprintf(L"%ls\n", path.c_str());
}

} // namespace

int wmain(int argc, wchar_t** argv)
{
    if (argc < 2) {
        fwprintf(stderr, L"usage: clarity_preview <out dir> [icons dir]\n");
        return 2;
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const std::wstring dir = argv[1];
    CreateDirectoryW(dir.c_str(), nullptr);
    if (argc >= 3)
        LoadIcons(g_iconDir = argv[2]);
    MarkerScene(dir + L"\\missionmap_markers.png");
    MissionListScene(dir + L"\\missionmap_list.png", 200);
    MissionListScene(dir + L"\\missionmap_list_wide.png", 260);
    RewardScene(dir + L"\\mission_reward.png");
    AurasScene(dir + L"\\auras.png");
    LootScene(dir + L"\\lootroll.png");
    MenuScene(dir + L"\\clarity_menu.png");
    DungeonScene(dir + L"\\minimap_dungeon.png");
    RaidScene(dir + L"\\raid_frames.png");
    MeterScene(dir + L"\\damage_meter.png");
    PostScene(dir + L"\\damage_meter_post.png");
    FriendsScene(dir + L"\\friends.png");
    ItemSearchScene(dir + L"\\item_search.png", argc >= 4 ? argv[3] : L"");
    ItemQualityScene(dir + L"\\item_quality.png");
    TeamLootScene(dir + L"\\teamloot.png");
    Scene(dir + L"\\actionbars.png", 1.0f, false);
    Scene(dir + L"\\actionbars_hide_empty.png", 1.0f, true);
    Scene(dir + L"\\actionbars_large.png", 1.5f, false);
    XpCombos(dir + L"\\actionbars_xp_combos.png");
    BuffScene(dir + L"\\buffs.png", false);
    BuffScene(dir + L"\\buffs_unlocked.png", true);
    BuffScene(dir + L"\\buffs_right_to_left.png", false, true);
    BuffScene(dir + L"\\buffs_blink_half.png", false, false, 0.65f);
    BuffScene(dir + L"\\buffs_blink_low.png", false, false, bp::kBlinkAlpha);
    BuffScene(dir + L"\\buffs_grown.png", true, false, 1.0f, 1);
    CoUninitialize();
    return 0;
}
