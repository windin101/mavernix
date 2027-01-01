// The plugin "window-memory": remembers and restores each application's last
// top-level window position (x, y) across launches.
//
// Safety rule: this plugin ONLY adjusts (x, y) and NEVER forces width/height.
// Dialogs, popups, fullscreen windows, tiled windows, and shell overlays are
// left untouched.

#include "window-memory-logic.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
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
            if (xdg && *xdg)
            {
                base = std::filesystem::path(xdg);
            }
            else if (home && *home)
            {
                base = std::filesystem::path(home) / ".local" / "state";
            }
            else
            {
                return state;
            }

            state.path = (base / "mavernix" / "window-positions.tsv").string();
            std::ifstream in(state.path);
            if (in)
            {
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
            ::chmod(dir.c_str(), 0700);
        }

        const std::string tmp_path = state.path + ".tmp." + std::to_string(::getpid());
        {
            std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
            if (!out)
            {
                return;
            }
            const std::string payload = serialize_positions_tsv(state.positions);
            out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
            out.flush();
            if (!out)
            {
                out.close();
                std::error_code rm_ec;
                std::filesystem::remove(tmp_path, rm_ec);
                return;
            }
        }

        ::chmod(tmp_path.c_str(), 0600);
        std::error_code ren_ec;
        std::filesystem::rename(tmp_path, target, ren_ec);
        if (ren_ec)
        {
            std::error_code rm_ec;
            std::filesystem::remove(tmp_path, rm_ec);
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
    const int cx = geo.x + geo.width / 2;
    const int cy = geo.y + geo.height / 2;
    return cx >= 0 && cx < out_geo.width && cy >= 0 && cy < out_geo.height;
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
    if (!should_remember_app_id(app_id) || out_name.empty())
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

    state.positions[key] = {geo.x, geo.y};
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
        auto& state = shared_store();
        const auto saved = lookup_position(state.positions, app_id, out_name);
        if (!saved.has_value())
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
                existing.push_back({og.x, og.y, og.width, og.height});
            }
        }

        const pos_t target = compute_restored_pos(*saved, {geo.x, geo.y, geo.width, geo.height},
                                                  {wa.x, wa.y, wa.width, wa.height}, existing);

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
