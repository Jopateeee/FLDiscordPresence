// Lógica sem dependência de Windows ou JUCE (testável em qualquer sistema).
#pragma once
#include <cstdint>
#include <string>

namespace core
{
// "musica.flp - FL Studio 21" -> "musica". Sem nome (projeto novo) -> "".
inline std::wstring projectFromTitle (const std::wstring& title)
{
    const auto cut = title.rfind (L" - FL Studio");
    if (cut == std::wstring::npos)
        return {};

    auto name = title.substr (0, cut);

    while (! name.empty() && (name.back() == L' ' || name.back() == L'*'))
        name.pop_back();

    if (name.size() >= 4)
    {
        auto ext = name.substr (name.size() - 4);
        for (auto& c : ext)
            if (c >= L'A' && c <= L'Z')
                c = static_cast<wchar_t> (c - L'A' + L'a');

        if (ext == L".flp" || ext == L".zip")
            name.resize (name.size() - 4);
    }

    return name;
}

inline std::string formatDuration (int64_t seconds)
{
    const auto minutes = seconds / 60;

    if (minutes < 60)
        return std::to_string (minutes) + " min";

    const auto rest = minutes % 60;
    return std::to_string (minutes / 60) + "h" + (rest < 10 ? "0" : "") + std::to_string (rest);
}

// "musica.flp - FL Studio 21" -> "FL Studio 21".
inline std::wstring versionFromTitle (const std::wstring& title)
{
    const auto start = title.rfind (L"FL Studio");
    return start == std::wstring::npos ? std::wstring (L"FL Studio") : title.substr (start);
}

// Só letras e números, em minúsculas: "Talk_To Me" -> "talktome".
inline std::wstring simplify (const std::wstring& text)
{
    std::wstring out;
    for (auto c : text)
    {
        if (c >= L'A' && c <= L'Z')
            out.push_back (static_cast<wchar_t> (c - L'A' + L'a'));
        else if ((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c > 127)
            out.push_back (c);
    }
    return out;
}

// 2 = mesmo nome; 1 = o arquivo começa com o nome ("talktomebeta_2" / "Talk To Me"); 0 = outro.
inline int nameScore (const std::wstring& fileName, const std::wstring& project)
{
    const auto a = simplify (fileName), b = simplify (project);

    if (b.empty())
        return 0;
    if (a == b)
        return 2;

    return b.size() >= 4 && a.compare (0, b.size(), b) == 0 ? 1 : 0;
}

// Cada linha fica 10 s na tela antes de passar para a próxima.
inline int cycleIndex (int64_t seconds, int count)
{
    return static_cast<int> ((seconds / 10) % count);
}

// Cabeçalho do protocolo local do Discord: opcode e tamanho, little-endian.
inline std::string frame (uint32_t opcode, const std::string& json)
{
    std::string out;
    for (auto value : { opcode, static_cast<uint32_t> (json.size()) })
        for (int i = 0; i < 4; ++i)
            out.push_back (static_cast<char> ((value >> (8 * i)) & 0xff));

    return out + json;
}
}
