// Leitura (somente leitura) das estatísticas gravadas num .flp.
// O formato não é documentado pela Image-Line; os códigos abaixo vêm de engenharia reversa (PyFLP).
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

namespace flp
{
struct Stats
{
    bool valid = false;
    double createdDays = 0;     // dias desde 30/12/1899
    int64_t workSeconds = 0;
    int patterns = 0, channels = 0, plugins = 0, notes = 0, clips = 0, tracks = 0, totalBars = 0;
    std::u16string title, author;   // da janela de informações do projeto
};

inline uint32_t little (const uint8_t* p, int bytes)
{
    uint32_t value = 0;
    for (int i = 0; i < bytes; ++i)
        value |= static_cast<uint32_t> (p[i]) << (8 * i);
    return value;
}

// Texto UTF-16 little-endian, terminado em zero.
inline std::u16string text (const uint8_t* data, size_t length)
{
    std::u16string out;
    for (size_t i = 0; i + 1 < length; i += 2)
    {
        const auto c = static_cast<char16_t> (little (data + i, 2));
        if (c == 0)
            break;
        out.push_back (c);
    }
    return out;
}

// O tamanho de cada clip muda entre versões do FL. Todo clip tem o valor 20480 na posição 4,
// então procuramos o menor tamanho que respeita isso em todos.
inline size_t clipSize (const uint8_t* data, size_t length)
{
    for (size_t size = 32; size <= 128; size += 4)
    {
        if (length % size != 0)
            continue;

        bool ok = true;
        for (size_t at = 0; at < length && ok; at += size)
            ok = little (data + at + 4, 2) == 20480;

        if (ok)
            return size;
    }
    return 0;
}

inline Stats parseEvents (const uint8_t* file, size_t size, size_t sizeOf172)
{
    Stats stats;

    if (size < 22 || std::memcmp (file, "FLhd", 4) != 0 || std::memcmp (file + 14, "FLdt", 4) != 0)
        return stats;

    std::set<uint32_t> usedTracks, patternIds;
    uint32_t arrangement = 0;
    uint32_t maxTick = 0;
    uint16_t ppq = 96;
    if (size >= 14)
    {
        const uint16_t rawPpq = static_cast<uint16_t> (little (file + 12, 2));
        if (rawPpq > 0 && rawPpq < 32768)
            ppq = rawPpq;
    }
    size_t at = 22;

    while (at < size)
    {
        const uint8_t id = file[at++];
        size_t length = id < 64 ? 1 : id < 128 ? 2 : id < 192 ? 4 : 0;

        if (id == 172)
            length = sizeOf172;

        if (id >= 192) // tamanho variável, 7 bits por byte
        {
            for (int shift = 0; ; shift += 7)
            {
                if (at >= size || shift > 28)
                    return stats;

                const uint8_t byte = file[at++];
                length |= static_cast<size_t> (byte & 0x7f) << shift;

                if ((byte & 0x80) == 0)
                    break;
            }
        }

        if (length > size - at)
            return stats; // arquivo incompleto (ex.: sendo salvo)

        const uint8_t* data = file + at;

        if (id == 65)                         // pattern (pode aparecer mais de uma vez)
            patternIds.insert (little (data, 2));
        else if (id == 64)                    // novo canal
            ++stats.channels;
        else if (id == 99)                    // novo arranjo
            arrangement = little (data, 2);
        else if (id == 201 && length > 2)     // nome interno de um plugin
            ++stats.plugins;
        else if (id == 194)                   // título do projeto
            stats.title = text (data, length);
        else if (id == 207)                   // autor
            stats.author = text (data, length);
        else if (id == 224)                   // notas de um pattern
            stats.notes += static_cast<int> (length / 24);
        else if (id == 233 && length > 0)     // clips da playlist
        {
            if (const auto step = clipSize (data, length))
                for (size_t clip = 0; clip < length; clip += step)
                {
                    ++stats.clips;
                    usedTracks.insert ((arrangement << 16) | little (data + clip + 12, 2));
                    const uint32_t startTick = little (data + clip, 4);
                    const uint32_t durTicks  = little (data + clip + 8, 4);
                    if (startTick < 100000000u && durTicks < 100000000u)
                        maxTick = (std::max) (maxTick, startTick + durTicks);
                }
        }
        else if (id == 237 && length >= 16)   // data de criação e tempo de trabalho
        {
            double days[2];
            std::memcpy (days, data, 16);

            if (days[0] > 0 && days[0] < 100000 && days[1] >= 0 && days[1] < 10000)
            {
                stats.createdDays = days[0];
                stats.workSeconds = static_cast<int64_t> (days[1] * 86400.0);
            }
        }

        at += length;
    }

    stats.tracks = static_cast<int> (usedTracks.size());
    stats.patterns = static_cast<int> (patternIds.size());
    if (maxTick > 0 && ppq > 0)
    {
        const uint32_t ticksPerBar = static_cast<uint32_t> (ppq) * 4u;
        stats.totalBars = static_cast<int> ((maxTick + ticksPerBar - 1u) / ticksPerBar);
    }
    stats.valid = true;
    return stats;
}

// No FL 2026 o evento 172 ocupa 1 byte, e não 4 como o padrão do formato. Se a leitura
// normal não chegar à data do projeto, tentamos a variante nova.
inline Stats parse (const uint8_t* file, size_t size)
{
    const auto usual = parseEvents (file, size, 4);
    if (usual.valid && usual.createdDays > 0)
        return usual;

    const auto recent = parseEvents (file, size, 1);
    return recent.valid && recent.createdDays > 0 ? recent : usual;
}

// Dias desde 30/12/1899 -> "dd/mm/aaaa".
inline std::string formatDate (double days)
{
    // Algoritmo de calendário civil (Howard Hinnant).
    const int64_t z = static_cast<int64_t> (days) - 25569 + 719468;
    const int64_t era = z / 146097;
    const int64_t doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153;
    const int day = static_cast<int> (doy - (153 * mp + 2) / 5 + 1);
    const int month = static_cast<int> (mp < 10 ? mp + 3 : mp - 9);
    const int year = static_cast<int> (yoe + era * 400 + (month <= 2 ? 1 : 0));

    char text[32];
    std::snprintf (text, sizeof (text), "%02d/%02d/%04d", day, month, year);
    return text;
}
}
