#include <cassert>
#include <cstdio>
#include <vector>
#include "../src/Core.h"
#include "../src/Flp.h"
#include "../src/Lang.h"

static void testFlp()
{
    std::vector<uint8_t> f { 'F','L','h','d', 6,0,0,0, 0,0, 1,0, 96,0, 'F','L','d','t', 0,0,0,0 };
    auto add = [&] (uint8_t id, std::vector<uint8_t> d)
    {
        f.push_back (id);
        if (id >= 192)
        {
            size_t n = d.size();
            do { f.push_back (static_cast<uint8_t> ((n & 0x7f) | (n > 0x7f ? 0x80 : 0))); n >>= 7; } while (n);
        }
        f.insert (f.end(), d.begin(), d.end());
    };

    double times[2] = { 46264.0, 91320.0 / 86400.0 };
    std::vector<uint8_t> stamp (16);
    std::memcpy (stamp.data(), times, 16);
    std::vector<uint8_t> clips (3 * 60, 0);
    for (int i = 0; i < 3; ++i)
    {
        clips[i * 60 + 5] = 0x50;
        clips[i * 60 + 12] = static_cast<uint8_t> (i % 2);
    }

    add (172, { 1 });   // como o FL 2026 grava
    add (1, { 0 });
    add (237, stamp);
    add (194, { 'O', 0, 'i', 0, 0, 0 });
    add (207, { 'E', 0, 'u', 0, 0, 0 });
    add (65, { 1, 0 });
    add (65, { 2, 0 });
    add (65, { 1, 0 });
    add (64, { 0, 0 });
    add (64, { 1, 0 });
    add (201, { 'a', 0, 0, 0 });
    add (201, { 0, 0 });
    add (224, std::vector<uint8_t> (24 * 10));
    add (99, { 0, 0 });
    add (233, clips);

    const auto s = flp::parse (f.data(), f.size());
    assert (s.valid && s.channels == 2 && s.plugins == 1 && s.notes == 10);
    assert (s.clips == 3 && s.tracks == 2);
    assert (s.patterns == 2);
    assert (s.title == u"Oi" && s.author == u"Eu");
    assert (s.workSeconds >= 91319 && s.workSeconds <= 91320);
    assert (flp::formatDate (s.createdDays) == "30/08/2026");
    assert (! flp::parse (f.data(), f.size() - 5).valid);
}

int main()
{
    using namespace core;
    for (auto& row : lang::table)
        for (auto* value : row)
            assert (value != nullptr && value[0] != 0);
    assert (lang::duration (0, 91300) == "25h21" && lang::duration (1, 120) == "2 min");
    assert (lang::date (0, "30/08/2026") == "08/30/2026" && lang::date (4, "30/08/2026") == "2026/08/30");
    assert (nameScore (L"Talk_To Me", L"Talk To Me") == 2);
    assert (nameScore (L"talktomebeta_2", L"Talk To Me") == 1);
    assert (nameScore (L"outra", L"Talk To Me") == 0);
    assert (nameScore (L"abc2", L"abc") == 0);
    testFlp();
    assert (projectFromTitle (L"beat.flp - FL Studio 21") == L"beat");
    assert (projectFromTitle (L"Minha - Musica.FLP - FL Studio 2024") == L"Minha - Musica");
    assert (projectFromTitle (L"beat.flp* - FL Studio 21") == L"beat");
    assert (projectFromTitle (L"FL Studio 21").empty());
    assert (projectFromTitle (L"beat.zip - FL Studio 21") == L"beat");
    assert (versionFromTitle (L"beat.flp - FL Studio 21") == L"FL Studio 21");
    assert (versionFromTitle (L"FL Studio 2025") == L"FL Studio 2025");
    assert (cycleIndex (0, 4) == 0 && cycleIndex (10, 4) == 1 && cycleIndex (40, 4) == 0);
    assert (formatDuration (59) == "0 min");
    assert (formatDuration (3600) == "1h00");
    assert (formatDuration (11520) == "3h12");
    const auto f = frame (1, "{}");
    assert (f.size() == 10 && f[0] == 1 && f[4] == 2 && f.substr (8) == "{}");
    std::puts ("OK");
}
