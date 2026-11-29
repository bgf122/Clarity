#include "planet.h"

#include "log.h"

#include <wincodec.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace prk::planet {

namespace {

constexpr double kOriginX = 31022.0, kOriginZ = 24880.0, kSpanX = 18751.0, kSpanZ = 24115.0;

thread_local IWICImagingFactory* t_wic = nullptr;

std::string Attr(const std::string& line, const char* name)
{
    const std::string key = std::string(" ") + name + "=\"";
    const size_t a = line.find(key);
    if (a == std::string::npos)
        return {};
    const size_t b = line.find('"', a + key.size());
    return b == std::string::npos ? std::string() : line.substr(a + key.size(), b - a - key.size());
}

std::wstring Widen(std::string s)
{
    for (char& c : s)
        if (c == '/')
            c = '\\';
    return std::wstring(s.begin(), s.end());
}

} // namespace

void Load(Map& pm, const std::wstring& dir, const std::string& indexFile, const char* who)
{
    pm = Map{};
    pm.loaded = true;
    std::ifstream index(dir + Widen(indexFile));
    if (!index) {
        Log("[%s] planet map index %s not found", who, indexFile.c_str());
        return;
    }
    std::string line, coordsFile, tileFile;
    std::vector<Level> levels;
    auto fileIndex = [&](const std::string& name) {
        for (size_t i = 0; i < pm.files.size(); ++i)
            if (pm.files[i].name == name)
                return static_cast<int>(i);
        pm.files.push_back(TileFile{name, dir + Widen(name), {}, 0});
        return static_cast<int>(pm.files.size() - 1);
    };
    while (std::getline(index, line)) {
        std::istringstream in(line);
        std::string key;
        in >> key;
        if (key == "CoordsFile")
            in >> coordsFile;
        else if (key == "File")
            in >> tileFile;
        else if (key == "TextureSize") {
            levels.emplace_back();
            in >> levels.back().texture;
            levels.back().file = tileFile.empty() ? -1 : fileIndex(tileFile);
        } else if (levels.empty())
            continue;
        else if (key == "Tiles")
            in >> levels.back().cols >> levels.back().rows;
        else if (key == "MapRect")
            in >> levels.back().left >> levels.back().top >> levels.back().right >> levels.back().bottom;
        else if (key == "FilePos") {
            uint32_t pos = 0;
            in >> pos;
            levels.back().pos.push_back(pos);
        }
    }
    for (TileFile& f : pm.files) {
        WIN32_FILE_ATTRIBUTE_DATA fa{};
        if (GetFileAttributesExW(f.path.c_str(), GetFileExInfoStandard, &fa))
            f.size = (static_cast<uint64_t>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow;
    }
    for (const Level& l : levels)
        if (l.file >= 0 && pm.files[static_cast<size_t>(l.file)].size > 0 && l.cols > 0 && l.rows > 0 && l.cols < 16384 &&
            l.rows < 16384 && l.pos.size() == static_cast<size_t>(l.cols) * l.rows && l.right > l.left && l.bottom > l.top)
            pm.levels.push_back(l);
    if (pm.levels.empty() || coordsFile.empty()) {
        Log("[%s] planet map index %s not understood (or its tile files missing)", who, indexFile.c_str());
        return;
    }
    for (const Level& l : pm.levels) {
        std::vector<uint32_t>& sorted = pm.files[static_cast<size_t>(l.file)].sortedPos;
        sorted.insert(sorted.end(), l.pos.begin(), l.pos.end());
    }
    for (TileFile& f : pm.files)
        std::sort(f.sortedPos.begin(), f.sortedPos.end());
    std::ifstream coords(dir + Widen(coordsFile));
    while (std::getline(coords, line)) {
        if (line.find("<Playfield") == std::string::npos)
            continue;
        Zone zc;
        const std::string id = Attr(line, "id");
        if (id.empty())
            continue;
        zc.x = static_cast<float>(atof(Attr(line, "x").c_str()));
        zc.z = static_cast<float>(atof(Attr(line, "z").c_str()));
        const std::string xs = Attr(line, "xscale"), zs = Attr(line, "zscale");
        zc.xscale = xs.empty() ? 1.0f : static_cast<float>(atof(xs.c_str()));
        zc.zscale = zs.empty() ? 1.0f : static_cast<float>(atof(zs.c_str()));
        zc.name = Attr(line, "name");
        pm.zones[static_cast<uint32_t>(atoi(id.c_str()))] = zc;
    }
    pm.ok = !pm.zones.empty();
    for (const Level& l : pm.levels)
        Log("[%s] planet map level: %dx%d tiles of %d px from %s", who, l.cols, l.rows, l.texture,
            pm.files[static_cast<size_t>(l.file)].name.c_str());
    Log("[%s] planet map %s: %zu levels, %zu zones%s", who, indexFile.c_str(), pm.levels.size(), pm.zones.size(),
        pm.ok ? "" : " - no zones in its coordinates file");
}

void Pixel(const Zone& z, const Level& l, float x, float zz, float* px, float* py)
{
    const double w = l.right - l.left, h = l.bottom - l.top;
    *px = static_cast<float>((z.x + x - kOriginX) * (w / kSpanX) * z.xscale + l.left);
    *py = static_cast<float>(h - ((z.z + zz - kOriginZ) * (h / kSpanZ) * z.zscale + l.top));
}

void PixelsPerMetre(const Zone& z, const Level& l, float* ppmX, float* ppmZ)
{
    *ppmX = static_cast<float>((l.right - l.left) / kSpanX * z.xscale);
    *ppmZ = static_cast<float>((l.bottom - l.top) / kSpanZ * z.zscale);
}

bool DecodePng(const uint8_t* data, size_t n, std::vector<uint32_t>* out, int* w, int* h)
{
    if (!t_wic) {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); // the thread's COM, if it has none yet
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&t_wic)))) {
            t_wic = nullptr;
            return false;
        }
    }
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    bool ok = false;
    UINT uw = 0, uh = 0;
    if (SUCCEEDED(t_wic->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(data), static_cast<DWORD>(n))) &&
        SUCCEEDED(t_wic->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(t_wic->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                   WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(conv->GetSize(&uw, &uh)) && uw > 0 && uh > 0 && uw <= 1024 && uh <= 1024) {
        out->assign(static_cast<size_t>(uw) * uh, 0);
        ok = SUCCEEDED(conv->CopyPixels(nullptr, uw * 4, uw * uh * 4, reinterpret_cast<BYTE*>(out->data())));
        *w = static_cast<int>(uw);
        *h = static_cast<int>(uh);
    }
    if (conv)
        conv->Release();
    if (frame)
        frame->Release();
    if (decoder)
        decoder->Release();
    if (stream)
        stream->Release();
    return ok;
}

bool ReadTile(const Map& pm, int level, int col, int row, std::vector<uint32_t>* argb, int* w, int* h)
{
    if (level < 0 || level >= static_cast<int>(pm.levels.size()))
        return false;
    const Level& l = pm.levels[static_cast<size_t>(level)];
    if (col < 0 || row < 0 || col >= l.cols || row >= l.rows)
        return false;
    const uint32_t pos = l.pos[static_cast<size_t>(col) * l.rows + row];
    const TileFile& file = pm.files[static_cast<size_t>(l.file)];
    auto next = std::upper_bound(file.sortedPos.begin(), file.sortedPos.end(), pos);
    const uint64_t end = next != file.sortedPos.end() ? *next : file.size;
    if (end <= pos || end - pos > (4u << 20))
        return false;
    std::vector<uint8_t> png(static_cast<size_t>(end - pos));
    std::ifstream f(file.path, std::ios::binary);
    f.seekg(pos);
    if (!f.read(reinterpret_cast<char*>(png.data()), static_cast<std::streamsize>(png.size())))
        return false;
    return DecodePng(png.data(), png.size(), argb, w, h);
}

} // namespace prk::planet
