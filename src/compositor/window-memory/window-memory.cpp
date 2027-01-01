// The plugin "window-memory": remembers and restores each application's last
// top-level window position (x, y) across launches.
//
// Safety rule: this plugin ONLY adjusts (x, y) and NEVER forces width/height.
// Dialogs, popups, fullscreen windows, tiled windows, and shell overlays are
// left untouched.

#include "window-memory-logic.hpp"

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <memory>
#include <pwd.h>
#include <random>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

#include <wayfire/core.hpp>
#include <wayfire/output.hpp>
#include <wayfire/per-output-plugin.hpp>
#include <wayfire/signal-definitions.hpp>
#include <wayfire/toplevel-view.hpp>
#include <wayfire/util.hpp>
#include <wayfire/workarea.hpp>
#include <wayfire/workspace-set.hpp>

namespace window_memory
{
namespace
{

struct store_state_t
{
    bool loaded = false;
    std::string path;
    position_map_t positions;
};

bool is_safe_absolute_dir(const std::filesystem::path& p)
{
    if (p.empty() || !p.is_absolute())
    {
        return false;
    }
    for (const auto& part : p)
    {
        if (part == "..")
        {
            return false;
        }
    }
    return true;
}

bool read_regular_file_bounded(const std::string& path, std::size_t max_bytes, std::string& out)
{
    out.clear();
    const int fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
    {
        return false;
    }

    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        static_cast<std::size_t>(st.st_size) > max_bytes)
    {
        ::close(fd);
        return false;
    }

    out.reserve(static_cast<std::size_t>(st.st_size));
    char buf[8192];
    for (;;)
    {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n > 0)
        {
            const std::size_t got = static_cast<std::size_t>(n);
            if (out.size() + got > max_bytes)
            {
                out.clear();
                ::close(fd);
                return false;
            }
            out.append(buf, got);
            continue;
        }
        if (n == 0)
        {
            break;
        }
        if (errno == EINTR)
        {
            continue;
        }
        out.clear();
        ::close(fd);
        return false;
    }

    ::close(fd);
    return true;
}

std::string random_temp_suffix()
{
    std::random_device rd;
    const uint64_t r1 = (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd());
    char buf[64];
    std::snprintf(buf, sizeof(buf), ".tmp.%ld.%016llx", static_cast<long>(::getpid()),
                  static_cast<unsigned long long>(r1));
    return std::string(buf);
}

store_state_t& shared_store()
{
    static store_state_t state;
    if (!state.loaded)
    {
        state.loaded = true;
        try
        {
            const char* xdg = std::getenv("XDG_STATE_HOME");
            const char* home = std::getenv("HOME");
            std::filesystem::path base;
            if (xdg && *xdg && is_safe_absolute_dir(std::filesystem::path(xdg)))
            {
                base = std::filesystem::path(xdg);
            }
            else if (home && *home && is_safe_absolute_dir(std::filesystem::path(home)))
            {
                base = std::filesystem::path(home) / ".local" / "state";
            }
            else if (const struct passwd* pw = ::getpwuid(::getuid());
                     pw && pw->pw_dir && *pw->pw_dir &&
                     is_safe_absolute_dir(std::filesystem::path(pw->pw_dir)))
            {
                base = std::filesystem::path(pw->pw_dir) / ".local" / "state";
            }
            else
            {
                return state;
            }

            state.path = (base / "mavernix" / "window-positions.tsv").string();
            std::string raw;
            if (read_regular_file_bounded(state.path, kMaxPositionsFileBytes, raw))
            {
                std::istringstream in(raw);
                state.positions = parse_positions_tsv(in);
            }
        }
        catch (...)
        {
        }
    }
    return state;
}

void save_store_atomic(store_state_t& state)
{
    if (state.path.empty())
    {
        return;
    }

    try
    {
        const std::filesystem::path target(state.path);
        const std::filesystem::path dir = target.parent_path();
        if (!dir.empty())
        {
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            if (ec)
            {
                return;
            }
            const int dir_fd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (dir_fd < 0)
            {
                return;
            }
            struct stat dir_st{};
            const bool ok_dir =
                (::fstat(dir_fd, &dir_st) == 0 && S_ISDIR(dir_st.st_mode) && dir_st.st_uid == ::getuid());
            if (ok_dir)
            {
                ::fchmod(dir_fd, 0700);
            }
            ::close(dir_fd);
            if (!ok_dir)
            {
                return;
            }
        }

        const std::string payload = serialize_positions_tsv(state.positions);
        std::string tmp_path;
        int fd = -1;
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            tmp_path = state.path + random_temp_suffix();
            fd = ::open(tmp_path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
            if (fd >= 0)
            {
                break;
            }
            if (errno != EEXIST)
            {
                return;
            }
        }
        if (fd < 0)
        {
            return;
        }

        std::size_t written = 0;
        bool write_ok = true;
        while (written < payload.size())
        {
            const ssize_t n = ::write(fd, payload.data() + written, payload.size() - written);
            if (n > 0)
            {
                written += static_cast<std::size_t>(n);
                continue;
            }
            if (n < 0 && errno == EINTR)
            {
                continue;
            }
            write_ok = false;
            break;
        }

        if (write_ok && (::fchmod(fd, 0600) != 0 || ::fsync(fd) != 0))
        {
            write_ok = false;
        }
        if (::close(fd) != 0)
        {
            write_ok = false;
        }

        if (!write_ok)
        {
            ::unlink(tmp_path.c_str());
            return;
        }

        if (::rename(tmp_path.c_str(), state.path.c_str()) != 0)
        {
            ::unlink(tmp_path.c_str());
        }
    }
    catch (...)
    {
    }
}

bool is_eligible_view(const wayfire_toplevel_view& view)
{
    if (!view || !view->get_output())
    {
        return false;
    }
    if (view->role != wf::VIEW_ROLE_TOPLEVEL || view->parent)
    {
        return false;
    }
    if (view->pending_fullscreen() || view->pending_tiled_edges())
    {
        return false;
    }

    const std::string app_id = view->get_app_id();
    if (!should_remember_app_id(app_id))
    {
        return false;
    }

    const auto geo = view->get_pending_geometry();
    return is_rememberable_size(geo.width, geo.height);
}

bool is_on_current_viewport(const wayfire_toplevel_view& view, wf::output_t* output)
{
    const auto geo = view->get_pending_geometry();
    const auto out_geo = output->get_relative_geometry();
    const int64_t cx = static_cast<int64_t>(geo.x) + static_cast<int64_t>(geo.width) / 2;
    const int64_t cy = static_cast<int64_t>(geo.y) + static_cast<int64_t>(geo.height) / 2;
    return cx >= 0 && cx < static_cast<int64_t>(out_geo.width) &&
           cy >= 0 && cy < static_cast<int64_t>(out_geo.height);
}

void record_view_position(const wayfire_toplevel_view& view)
{
    if (!is_eligible_view(view))
    {
        return;
    }

    wf::output_t* output = view->get_output();
    if (!output || !is_on_current_viewport(view, output))
    {
        return;
    }

    const auto geo = view->get_pending_geometry();
    const std::string app_id = sanitize_field(view->get_app_id());
    const std::string out_name = sanitize_field(output->to_string());
    if (!should_remember_app_id(app_id) || out_name.empty() || out_name.size() > kMaxOutputNameLength)
    {
        return;
    }

    auto& state = shared_store();
    const entry_key_t key{app_id, out_name};
    auto it = state.positions.find(key);
    if (it != state.positions.end() && it->second.x == geo.x && it->second.y == geo.y)
    {
        return;
    }

    if (it == state.positions.end() && state.positions.size() >= kMaxSavedEntries)
    {
        state.positions.erase(state.positions.begin());
    }

    state.positions[key] = {static_cast<int>(std::lround(geo.x)), static_cast<int>(std::lround(geo.y))};
    save_store_atomic(state);
}

struct pending_restore_t
{
    std::weak_ptr<wf::toplevel_view_interface_t> view;
    wf::output_t* output = nullptr;
    pos_t pos;
};

} // namespace

class screen_t : public wf::per_output_plugin_instance_t
{
    std::vector<pending_restore_t> pending_restores;
    wf::wl_idle_call apply_pending_idle;

    void apply_pending()
    {
        auto items = std::move(pending_restores);
        pending_restores.clear();

        for (const auto& item : items)
        {
            auto view_ptr = item.view.lock();
            if (!view_ptr)
            {
                continue;
            }
            wayfire_toplevel_view view{view_ptr.get()};
            if (view->get_output() != item.output || !view->is_mapped())
            {
                continue;
            }
            if (!is_eligible_view(view))
            {
                continue;
            }

            auto geo = view->get_pending_geometry();
            if (geo.x != item.pos.x || geo.y != item.pos.y)
            {
                geo.x = item.pos.x;
                geo.y = item.pos.y;
                view->set_geometry(geo);
            }
        }
    }

    wf::signal::connection_t<wf::view_mapped_signal> on_mapped = [this](wf::view_mapped_signal* event) {
        auto toplevel = wf::toplevel_cast(event->view);
        if (!is_eligible_view(toplevel) || toplevel->get_output() != output)
        {
            return;
        }

        const std::string app_id = sanitize_field(toplevel->get_app_id());
        const std::string out_name = sanitize_field(output->to_string());
        if (out_name.empty() || out_name.size() > kMaxOutputNameLength)
        {
            return;
        }
        auto& state = shared_store();
        const auto saved = lookup_position(state.positions, app_id, out_name);
        if (!saved.has_value())
        {
            return;
        }

        if (!output || !output->workarea || !output->wset())
        {
            return;
        }

        const auto geo = toplevel->get_pending_geometry();
        const auto wa = output->workarea->get_workarea();

        std::vector<rect_t> existing;
        for (const auto& other : output->wset()->get_views(wf::WSET_MAPPED_ONLY))
        {
            if (!other || other == toplevel || !other->is_mapped())
            {
                continue;
            }
            if (other->get_app_id() == app_id)
            {
                const auto og = other->get_pending_geometry();
                existing.push_back({static_cast<int>(std::lround(og.x)), static_cast<int>(std::lround(og.y)),
                                    static_cast<int>(std::lround(og.width)), static_cast<int>(std::lround(og.height))});
            }
        }

        const pos_t target = compute_restored_pos(
            *saved,
            {static_cast<int>(std::lround(geo.x)), static_cast<int>(std::lround(geo.y)),
             static_cast<int>(std::lround(geo.width)), static_cast<int>(std::lround(geo.height))},
            {static_cast<int>(std::lround(wa.x)), static_cast<int>(std::lround(wa.y)),
             static_cast<int>(std::lround(wa.width)), static_cast<int>(std::lround(wa.height))},
            existing);

        auto updated = geo;
        updated.x = target.x;
        updated.y = target.y;
        toplevel->set_geometry(updated);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
        event->is_positioned = true;
#pragma GCC diagnostic pop

        // Re-check once on idle in case the place plugin runs after us.
        pending_restores.push_back({toplevel->weak_from_this(), output, target});
        if (!apply_pending_idle.is_connected())
        {
            apply_pending_idle.run_once([this]() { apply_pending(); });
        }
    };

    wf::signal::connection_t<wf::view_change_workspace_signal> on_let_go =
        [](wf::view_change_workspace_signal* event) { record_view_position(event->view); };

    wf::signal::connection_t<wf::view_pre_unmap_signal> on_pre_unmap = [](wf::view_pre_unmap_signal* event) {
        record_view_position(wf::toplevel_cast(event->view));
    };

    wf::signal::connection_t<wf::view_unmapped_signal> on_unmapped = [](wf::view_unmapped_signal* event) {
        record_view_position(wf::toplevel_cast(event->view));
    };

  public:
    void init() override
    {
        (void)shared_store();
        output->connect(&on_mapped);
        output->connect(&on_let_go);
        output->connect(&on_pre_unmap);
        output->connect(&on_unmapped);
    }

    void fini() override
    {
        apply_pending_idle.disconnect();
        pending_restores.clear();
        on_mapped.disconnect();
        on_let_go.disconnect();
        on_pre_unmap.disconnect();
        on_unmapped.disconnect();
    }
};

} // namespace window_memory

DECLARE_WAYFIRE_PLUGIN(wf::per_output_plugin_t<window_memory::screen_t>);
