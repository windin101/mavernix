#include "window-memory-logic.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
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

bool has_control_char(const std::string& s)
{
    for (unsigned char ch : s)
    {
        if (std::iscntrl(ch))
        {
            return true;
        }
    }
    return false;
}

bool should_remember_app_id(const std::string& app_id)
{
    if (app_id.empty() || app_id.size() > kMaxAppIdLength)
    {
        return false;
    }

    if (has_control_char(app_id))
    {
        return false;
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
    for (unsigned char ch : s)
    {
        if (std::iscntrl(ch))
        {
            continue;
        }
        out.push_back(static_cast<char>(ch));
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
        const std::string raw_output = line.substr(t1 + 1, t2 - t1 - 1);
        const std::string xs = line.substr(t2 + 1, t3 - t2 - 1);
        const std::string ys = line.substr(t3 + 1);

        int x = 0;
        int y = 0;
        if (!should_remember_app_id(raw_app_id) || raw_output.empty() ||
            raw_output.size() > kMaxOutputNameLength || has_control_char(raw_output) ||
            !parse_int(xs, x) || !parse_int(ys, y))
        {
            continue;
        }
        const std::string app_id = sanitize_field(raw_app_id);
        const std::string output = sanitize_field(raw_output);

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
        if (output.empty() || output.size() > kMaxOutputNameLength)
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
        return {window_geo.x, window_geo.y};
    }

    const int64_t wa_x = workarea.x;
    const int64_t wa_y = workarea.y;
    const int64_t max_x = std::max(wa_x, wa_x + static_cast<int64_t>(workarea.w) - static_cast<int64_t>(window_geo.w));
    const int64_t max_y = std::max(wa_y, wa_y + static_cast<int64_t>(workarea.h) - static_cast<int64_t>(window_geo.h));

    int64_t x = std::clamp(static_cast<int64_t>(saved.x), wa_x, max_x);
    int64_t y = std::clamp(static_cast<int64_t>(saved.y), wa_y, max_y);

    auto collides = [&](int64_t cx, int64_t cy) {
        for (const auto& other : same_app_existing)
        {
            if (std::llabs(static_cast<int64_t>(other.x) - cx) <= kCascadeThresholdPx &&
                std::llabs(static_cast<int64_t>(other.y) - cy) <= kCascadeThresholdPx)
            {
                return true;
            }
        }
        return false;
    };

    for (int attempt = 1; attempt <= kMaxCascadeAttempts && collides(x, y); ++attempt)
    {
        int64_t next_x = x + kCascadeStepPx;
        int64_t next_y = y + kCascadeStepPx;
        if (next_x > max_x)
        {
            next_x = std::clamp(wa_x + static_cast<int64_t>(kCascadeStepPx) * (attempt % 4), wa_x, max_x);
        }
        if (next_y > max_y)
        {
            next_y = std::clamp(wa_y + static_cast<int64_t>(kCascadeStepPx) * (attempt % 4), wa_y, max_y);
        }
        x = next_x;
        y = next_y;
    }

    return {static_cast<int>(x), static_cast<int>(y)};
}

} // namespace window_memory
