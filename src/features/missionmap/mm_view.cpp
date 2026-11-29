#include "mm_view.h"

#include <algorithm>
#include <cmath>

namespace prk::missionmap::view {

bool LevelPixel(const planet::Map& map, int level, const Place& p, float* x, float* y)
{
    auto z = map.zones.find(p.zone);
    if (z == map.zones.end() || level < 0 || level >= static_cast<int>(map.levels.size()))
        return false;
    planet::Pixel(z->second, map.levels[static_cast<size_t>(level)], p.x, p.z, x, y);
    return true;
}

bool FitOnLevel(const planet::Map& map, const std::vector<Place>& places, int level, float w, float h, View* out, bool* fits)
{
    *fits = false;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    int n = 0;
    for (const Place& p : places) {
        float px, py;
        if (!LevelPixel(map, level, p, &px, &py))
            continue;
        x0 = std::min(x0, px), y0 = std::min(y0, py), x1 = std::max(x1, px), y1 = std::max(y1, py);
        ++n;
    }
    if (n == 0)
        return false;
    *out = View{level, kFitMinScale, (x0 + x1) * 0.5f, (y0 + y1) * 0.5f}; // the smallest step unless a larger one fits
    const float margin = 24.0f; // GUI units: room for a marker at the edge
    for (int i = kUnscaled; i >= kFitMinScale; --i)
        if ((x1 - x0) * kScales[i] <= w - 2 * margin && (y1 - y0) * kScales[i] <= h - 2 * margin) {
            out->scale = i;
            *fits = true;
            break;
        }
    Clamp(map, out, w, h);
    return true;
}

View ToLevel(const planet::Map& map, const View& v, int level)
{
    const int n = static_cast<int>(map.levels.size());
    if (level < 0 || level >= n || v.level < 0 || v.level >= n)
        return v;
    const planet::Level& a = map.levels[static_cast<size_t>(v.level)];
    const planet::Level& b = map.levels[static_cast<size_t>(level)];
    // x = (...) * width + left; y = height - (... * height + top): the same fractions on every level.
    const float fx = (v.cx - a.left) / static_cast<float>(a.right - a.left);
    const float fy = (static_cast<float>(a.bottom - a.top) - v.cy - a.top) / static_cast<float>(a.bottom - a.top);
    View out;
    out.level = level;
    out.scale = kUnscaled;
    out.cx = fx * (b.right - b.left) + b.left;
    out.cy = static_cast<float>(b.bottom - b.top) - fy * (b.bottom - b.top) - b.top;
    return out;
}

void Clamp(const planet::Map& map, View* v, float w, float h)
{
    if (v->level < 0 || v->level >= static_cast<int>(map.levels.size()))
        return;
    const planet::Level& l = map.levels[static_cast<size_t>(v->level)];
    const float s = v->Scale();
    const float pw = static_cast<float>(l.cols * l.texture), ph = static_cast<float>(l.rows * l.texture);
    auto axis = [](float c, float view, float size) { // view: the area in level pixels
        if (size <= view)
            return size * 0.5f; // smaller than the area: centred
        return std::clamp(c, view * 0.5f, size - view * 0.5f);
    };
    v->cx = axis(v->cx, w / s, pw);
    v->cy = axis(v->cy, h / s, ph);
}

} // namespace prk::missionmap::view
