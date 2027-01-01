#pragma once

#include <istream>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace window_memory
{

constexpr std::size_t kMaxSavedEntries = 256;
constexpr std::size_t kMaxAppIdLength = 256;
constexpr std::size_t kMaxOutputNameLength = 128;
constexpr std::size_t kMaxPositionsFileBytes = 256 * 1024;
constexpr int kMinRememberWidth = 120;
constexpr int kMinRememberHeight = 100;
constexpr int kCascadeThresholdPx = 16;
constexpr int kCascadeStepPx = 28;
constexpr int kMaxCascadeAttempts = 8;

struct rect_t
{
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};

struct pos_t
{
    int x = 0;
    int y = 0;
};

struct entry_key_t
{
    std::string app_id;
    std::string output;

    bool operator<(const entry_key_t& other) const
    {
        if (app_id != other.app_id)
        {
            return app_id < other.app_id;
        }
        return output < other.output;
    }

    bool operator==(const entry_key_t& other) const
    {
        return app_id == other.app_id && output == other.output;
    }
};

using position_map_t = std::map<entry_key_t, pos_t>;

bool should_remember_app_id(const std::string& app_id);
bool is_rememberable_size(int w, int h);
std::string sanitize_field(const std::string& s);

position_map_t parse_positions_tsv(std::istream& in);
std::string serialize_positions_tsv(const position_map_t& map);

std::optional<pos_t> lookup_position(const position_map_t& map, const std::string& app_id,
                                     const std::string& output_name);

pos_t compute_restored_pos(pos_t saved, rect_t window_geo, rect_t workarea,
                           const std::vector<rect_t>& same_app_existing);

} // namespace window_memory
