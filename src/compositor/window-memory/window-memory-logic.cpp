#include "window-memory-logic.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>

namespace window_memory
{

namespace
{

bool starts_with(const std::string& s, const char* prefix)
{
    const std::string p(prefix);
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

bool parse_int(const std::string& s, int& out)
{
    if (s.empty())
    {
        return false;
    }
    char* end = nullptr;
    const long val = std::strtol(s.c_str(), &end, 10);
    if (!end || *end != '\0')
    {
        return false;
    }
    if (val < -100000 || val > 100000)
    {
        return false;
    }
    out = static_cast<int>(val);
    return true;
}

} // namespace

bool should_remember_app_id(const std::string& app_id)
{
    if (app_id.empty())
    {
        return false;
    }

    for (unsigned char ch : app_id)
    {
        if (std::iscntrl(ch))
        {
            return false;
        }
    }

    if (app_id == "mavernix-dock" || app_id == "mavernix-panel" || app_id == "mavernix-desktop" ||
        app_id == "quickshell" || app_id == "wofi" || app_id == "rofi")
    {
        return false;
    }

    if (starts_with(app_id, "mavernix-dock") || starts_with(app_id, "mavernix-panel") ||
        starts_with(app_id, "desktop-") || starts_with(app_id, "org.quickshell."))
    {
        return false;
    }

    return true;
}

bool is_rememberable_size(int w, int h)
{
    return w >= kMinRememberWidth && h >= kMinRememberHeight;
}

std::string sanitize_field(const std::string& s)
{
    std::string out;
    out.reserve(s.size());
    for (char ch : s)
    {
        if (ch == '\t' || ch == '\r' || ch == '\n')
        {
            continue;
        }
        out.push_back(ch);
    }
    return out;
}

position_map_t parse_positions_tsv(std::istream& in)
{
    position_map_t map;
    std::string line;
    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (line.empty() || line[0] == '#')
        {
            continue;
        }

        const std::size_t t1 = line.find('\t');
        if (t1 == std::string::npos)
        {
            continue;
        }
        const std::size_t t2 = line.find('\t', t1 + 1);
        if (t2 == std::string::npos)
        {
            continue;
        }
        const std::size_t t3 = line.find('\t', t2 + 1);
        if (t3 == std::string::npos)
        {
            continue;
        }
        if (line.find('\t', t3 + 1) != std::string::npos)
        {
            continue;
        }

        const std::string raw_app_id = line.substr(0, t1);
        const std::string output = sanitize_field(line.substr(t1 + 1, t2 - t1 - 1));
        const std::string xs = line.substr(t2 + 1, t3 - t2 - 1);
        const std::string ys = line.substr(t3 + 1);

        int x = 0;
        int y = 0;
        if (!should_remember_app_id(raw_app_id) || output.empty() || !parse_int(xs, x) || !parse_int(ys, y))
        {
            continue;
        }
        const std::string app_id = sanitize_field(raw_app_id);

        if (map.size() >= kMaxSavedEntries && map.find({app_id, output}) == map.end())
        {
            continue;
        }
        map[{app_id, output}] = {x, y};
    }

    return map;
}

std::string serialize_positions_tsv(const position_map_t& map)
{
    std::ostringstream out;
    out << "# app_id\toutput\tx\ty\n";
    std::size_t count = 0;
    for (const auto& [key, pos] : map)
    {
        if (count >= kMaxSavedEntries)
        {
            break;
        }
        if (!should_remember_app_id(key.app_id))
        {
            continue;
        }
        const std::string app_id = sanitize_field(key.app_id);
        const std::string output = sanitize_field(key.output);
        if (output.empty())
        {
            continue;
        }
        out << app_id << '\t' << output << '\t' << pos.x << '\t' << pos.y << '\n';
        ++count;
    }
    return out.str();
}

std::optional<pos_t> lookup_position(const position_map_t& map, const std::string& app_id,
                                     const std::string& output_name)
{
    if (!should_remember_app_id(app_id))
    {
        return std::nullopt;
    }

    auto it = map.find({app_id, output_name});
    if (it != map.end())
    {
        return it->second;
    }

    for (const auto& [key, pos] : map)
    {
        if (key.app_id == app_id)
        {
            return pos;
        }
    }

    return std::nullopt;
}

pos_t compute_restored_pos(pos_t saved, rect_t window_geo, rect_t workarea,
                           const std::vector<rect_t>& same_app_existing)
{
    if (workarea.w <= 0 || workarea.h <= 0)
    {
        return saved;
    }

    const int max_x = std::max(workarea.x, workarea.x + workarea.w - window_geo.w);
    const int max_y = std::max(workarea.y, workarea.y + workarea.h - window_geo.h);

    int x = std::clamp(saved.x, workarea.x, max_x);
    int y = std::clamp(saved.y, workarea.y, max_y);

    auto collides = [&](int cx, int cy) {
        for (const auto& other : same_app_existing)
        {
            if (std::abs(other.x - cx) <= kCascadeThresholdPx &&
                std::abs(other.y - cy) <= kCascadeThresholdPx)
            {
                return true;
            }
        }
        return false;
    };

    for (int attempt = 1; attempt <= kMaxCascadeAttempts && collides(x, y); ++attempt)
    {
        int next_x = x + kCascadeStepPx;
        int next_y = y + kCascadeStepPx;
        if (next_x > max_x)
        {
            next_x = std::clamp(workarea.x + kCascadeStepPx * (attempt % 4), workarea.x, max_x);
        }
        if (next_y > max_y)
        {
            next_y = std::clamp(workarea.y + kCascadeStepPx * (attempt % 4), workarea.y, max_y);
        }
        x = next_x;
        y = next_y;
    }

    return {x, y};
}

} // namespace window_memory
