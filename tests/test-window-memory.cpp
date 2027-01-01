#include "window-memory-logic.hpp"

#include <climits>
#include <sstream>
#include <QtTest/QtTest>

class TestWindowMemory : public QObject
{
    Q_OBJECT

  private slots:
    void appIdFiltering();
    void tsvRoundTripAndSanitization();
    void tsvCapAtMaxEntries();
    void lookupExactAndFallback();
    void computeRestoredPositionAndClamping();
    void computeCascadeOnCollision();
};

void TestWindowMemory::appIdFiltering()
{
    QVERIFY(window_memory::should_remember_app_id("mavernix-finder"));
    QVERIFY(window_memory::should_remember_app_id("mavernix-notes"));
    QVERIFY(window_memory::should_remember_app_id("google-chrome"));

    QVERIFY(!window_memory::should_remember_app_id(""));
    QVERIFY(!window_memory::should_remember_app_id("mavernix-dock"));
    QVERIFY(!window_memory::should_remember_app_id("mavernix-panel-top"));
    QVERIFY(!window_memory::should_remember_app_id("desktop-menu"));
    QVERIFY(!window_memory::should_remember_app_id("quickshell"));
    QVERIFY(!window_memory::should_remember_app_id("org.quickshell.desktop"));
    QVERIFY(!window_memory::should_remember_app_id("bad\nid"));
    QVERIFY(!window_memory::should_remember_app_id(std::string(window_memory::kMaxAppIdLength + 1, 'a')));
    QVERIFY(window_memory::should_remember_app_id(std::string(window_memory::kMaxAppIdLength, 'a')));

    QVERIFY(!window_memory::is_rememberable_size(100, 100));
    QVERIFY(!window_memory::is_rememberable_size(120, 80));
    QVERIFY(window_memory::is_rememberable_size(120, 100));
}

void TestWindowMemory::tsvRoundTripAndSanitization()
{
    window_memory::position_map_t map;
    map[{"mavernix-notes", "DP-1"}] = {120, 64};
    map[{"mavernix-finder", "HDMI-A-1"}] = {300, 140};
    map[{"bad\tapp", "DP-1"}] = {1, 2};
    map[{"mavernix-dock", "DP-1"}] = {0, 0};

    const std::string tsv = window_memory::serialize_positions_tsv(map);
    std::istringstream in(tsv);
    const auto parsed = window_memory::parse_positions_tsv(in);

    QCOMPARE(parsed.size(), static_cast<std::size_t>(2));
    QCOMPARE(parsed.at({"mavernix-notes", "DP-1"}).x, 120);
    QCOMPARE(parsed.at({"mavernix-notes", "DP-1"}).y, 64);
    QCOMPARE(parsed.at({"mavernix-finder", "HDMI-A-1"}).x, 300);
    QCOMPARE(parsed.at({"mavernix-finder", "HDMI-A-1"}).y, 140);

    std::istringstream noisy("# comment\n\nmalformed\napp\tDP-1\tnotnum\t10\n"
                             "app\tDP-1\t10\t20\textra\n"
                             "app\t" + std::string(window_memory::kMaxOutputNameLength + 1, 'D') + "\t10\t20\n"
                             "app\tDP\x07-1\t10\t20\n"
                             "mavernix-news\tDP-2\t88\t99\n");
    const auto noisyParsed = window_memory::parse_positions_tsv(noisy);
    QCOMPARE(noisyParsed.size(), static_cast<std::size_t>(1));
    QCOMPARE(noisyParsed.at({"mavernix-news", "DP-2"}).x, 88);
    QCOMPARE(noisyParsed.at({"mavernix-news", "DP-2"}).y, 99);
}

void TestWindowMemory::tsvCapAtMaxEntries()
{
    window_memory::position_map_t map;
    for (int i = 0; i < 300; ++i)
    {
        map[{"app-" + std::to_string(i), "DP-1"}] = {i, i + 1};
    }
    const std::string tsv = window_memory::serialize_positions_tsv(map);
    std::istringstream in(tsv);
    const auto parsed = window_memory::parse_positions_tsv(in);
    QCOMPARE(parsed.size(), window_memory::kMaxSavedEntries);
}

void TestWindowMemory::lookupExactAndFallback()
{
    window_memory::position_map_t map;
    map[{"mavernix-notes", "DP-1"}] = {100, 50};
    map[{"mavernix-notes", "HDMI-A-1"}] = {400, 80};

    const auto exact = window_memory::lookup_position(map, "mavernix-notes", "HDMI-A-1");
    QVERIFY(exact.has_value());
    QCOMPARE(exact->x, 400);
    QCOMPARE(exact->y, 80);

    const auto fallback = window_memory::lookup_position(map, "mavernix-notes", "eDP-1");
    QVERIFY(fallback.has_value());
    QCOMPARE(fallback->x, 100);
    QCOMPARE(fallback->y, 50);

    QVERIFY(!window_memory::lookup_position(map, "missing-app", "DP-1").has_value());
    QVERIFY(!window_memory::lookup_position(map, "mavernix-dock", "DP-1").has_value());
}

void TestWindowMemory::computeRestoredPositionAndClamping()
{
    const window_memory::rect_t workarea{0, 28, 1920, 1052};
    const window_memory::rect_t win{0, 0, 1000, 700};

    // Normal in-bounds position preserved verbatim
    const auto ok = window_memory::compute_restored_pos({150, 90}, win, workarea, {});
    QCOMPARE(ok.x, 150);
    QCOMPARE(ok.y, 90);

    // Above menu bar clamps down to workarea.y
    const auto topClamp = window_memory::compute_restored_pos({150, 5}, win, workarea, {});
    QCOMPARE(topClamp.x, 150);
    QCOMPARE(topClamp.y, 28);

    // Off-screen from disconnected monitor clamps inside workarea
    const auto offClamp = window_memory::compute_restored_pos({2600, 1400}, win, workarea, {});
    QCOMPARE(offClamp.x, 920);
    QCOMPARE(offClamp.y, 380);

    // Negative X clamps to left edge
    const auto leftClamp = window_memory::compute_restored_pos({-200, 100}, win, workarea, {});
    QCOMPARE(leftClamp.x, 0);
    QCOMPARE(leftClamp.y, 100);

    // Empty workarea keeps window_geo.{x,y} instead of returning unclamped saved position
    const auto emptyWa = window_memory::compute_restored_pos({5000, 5000}, {40, 60, 800, 600}, {0, 0, 0, 0}, {});
    QCOMPARE(emptyWa.x, 40);
    QCOMPARE(emptyWa.y, 60);

    // Extreme coordinates do not trigger signed integer overflow
    const auto extreme = window_memory::compute_restored_pos({INT_MAX, INT_MIN}, {0, 0, 800, 600},
                                                             {0, 28, 1920, 1052}, {});
    QCOMPARE(extreme.x, 1120);
    QCOMPARE(extreme.y, 28);
}

void TestWindowMemory::computeCascadeOnCollision()
{
    const window_memory::rect_t workarea{0, 28, 1920, 1052};
    const window_memory::rect_t win{0, 0, 800, 600};

    std::vector<window_memory::rect_t> existing{{120, 100, 800, 600}};
    const auto cascaded = window_memory::compute_restored_pos({120, 100}, win, workarea, existing);
    QCOMPARE(cascaded.x, 148);
    QCOMPARE(cascaded.y, 128);

    existing.push_back({148, 128, 800, 600});
    const auto cascaded2 = window_memory::compute_restored_pos({120, 100}, win, workarea, existing);
    QCOMPARE(cascaded2.x, 176);
    QCOMPARE(cascaded2.y, 156);
}

QTEST_MAIN(TestWindowMemory)
#include "test-window-memory.moc"
