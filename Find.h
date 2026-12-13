// Procura o .flp do projeto aberto a partir do nome que aparece na janela do FL.
#pragma once
#include <juce_core/juce_core.h>
#include <windows.h>
#include <algorithm>
#include <vector>
#include "Core.h"
#include "Flp.h"

namespace find
{
inline std::wstring wide (const juce::String& text) { return std::wstring (text.toWideCharPointer()); }

// Escolhe o .flp dentro do zip: o que tiver o nome mais parecido, senão o primeiro.
inline int zipEntry (juce::ZipFile& zip, const juce::String& name)
{
    int best = -1, bestScore = -1;

    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        const auto path = zip.getEntry (i)->filename.replaceCharacter ('\\', '/');
        const auto last = path.fromLastOccurrenceOf ("/", false, false);

        if (! last.endsWithIgnoreCase (".flp"))
            continue;

        const int score = core::nameScore (wide (last.dropLastCharacters (4)), wide (name));
        if (score > bestScore)
        {
            best = i;
            bestScore = score;
        }
    }

    return best;
}

// Cópias de segurança do FL nunca entram na busca automática.
inline bool isBackup (const juce::File& file)
{
    const auto name = file.getFileName();
    return name.containsIgnoreCase ("(overwritten") || name.containsIgnoreCase ("(autosaved")
        || file.getParentDirectory().getFileName().equalsIgnoreCase ("Backup");
}

// Comparação só pelos nomes (do arquivo e do .flp dentro do zip).
inline int nameScore (const juce::File& file, const juce::String& name)
{
    if (! file.existsAsFile() || ! file.hasFileExtension ("flp;zip") || isBackup (file))
        return 0;

    int score = core::nameScore (wide (file.getFileNameWithoutExtension()), wide (name));

    if (score < 2 && file.hasFileExtension ("zip"))
    {
        juce::ZipFile zip (file);
        const int index = zipEntry (zip, name);

        if (index >= 0)
        {
            const auto entry = zip.getEntry (index)->filename.replaceCharacter ('\\', '/')
                                  .fromLastOccurrenceOf ("/", false, false);
            score = juce::jmax (score, core::nameScore (wide (entry.dropLastCharacters (4)), wide (name)));
        }
    }

    return score;
}

// Lê os bytes do .flp, direto ou de dentro do zip (nada é extraído para o disco).
inline bool load (const juce::File& file, const juce::String& name, juce::MemoryBlock& data)
{
    if (! file.hasFileExtension ("zip"))
        return file.loadFileAsData (data);

    juce::ZipFile zip (file);
    const int index = zipEntry (zip, name);

    if (index < 0 || zip.getEntry (index)->uncompressedSize > 200 * 1024 * 1024)
        return false;

    std::unique_ptr<juce::InputStream> stream (zip.createStreamForEntry (index));
    return stream != nullptr && stream->readIntoMemoryBlock (data) > 0;
}

// O FL pode mostrar na janela o título do projeto (F11), e não o nome do arquivo.
inline bool titleMatches (const juce::File& file, const juce::String& name)
{
    juce::MemoryBlock data;
    if (isBackup (file) || ! load (file, name, data))
        return false;

    const auto stats = flp::parse (static_cast<const uint8_t*> (data.getData()), data.getSize());
    using Type = juce::CharPointer_UTF16::CharType;
    const juce::String title (juce::CharPointer_UTF16 (reinterpret_cast<const Type*> (stats.title.c_str())));

    return stats.valid && core::nameScore (wide (title), wide (name)) == 2;
}

inline bool matches (const juce::File& file, const juce::String& name)
{
    return nameScore (file, name) > 0 || (file.existsAsFile() && titleMatches (file, name));
}

using Files = std::vector<juce::File>;

// Olha os caminhos de .flp que o FL guarda no registro (só leitura).
inline void searchRegistry (HKEY parent, const wchar_t* subKey, Files& files, int depth = 0)
{
    HKEY key = nullptr;
    if (depth > 6 || RegOpenKeyExW (parent, subKey, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;

    for (DWORD i = 0; ; ++i)
    {
        wchar_t valueName[512], data[2048] = {};
        DWORD nameLength = 512, bytes = sizeof (data) - sizeof (wchar_t), type = 0;
        const auto result = RegEnumValueW (key, i, valueName, &nameLength, nullptr, &type,
                                           reinterpret_cast<BYTE*> (data), &bytes);
        if (result == ERROR_NO_MORE_ITEMS)
            break;

        if (result == ERROR_SUCCESS && type == REG_SZ)
        {
            const juce::String text (data);
            if (juce::File::isAbsolutePath (text))
                {
                const juce::File file (text);
                if (file.hasFileExtension ("flp;zip") && file.existsAsFile())
                    files.push_back (file);
            }
        }
    }

    for (DWORD i = 0; ; ++i)
    {
        wchar_t child[256];
        DWORD length = 256;
        if (RegEnumKeyExW (key, i, child, &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
            break;

        searchRegistry (key, child, files, depth + 1);
    }

    RegCloseKey (key);
}

// Ordem de confiança: mesmo nome, mesmo título interno, nome começando igual.
// Em cada etapa vale o arquivo salvo mais recentemente.
inline juce::File projectFile (const juce::String& name, const juce::StringArray& extraFolders,
                               const juce::Thread& thread)
{
    Files files;
    searchRegistry (HKEY_CURRENT_USER, L"Software\\Image-Line", files);

    juce::StringArray folders (extraFolders);
    folders.add (juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getFullPathName());
    folders.add (juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getFullPathName());
    folders.add (juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                     .getChildFile ("Downloads").getFullPathName());

    for (const auto& folder : folders)
    {
        const auto deadline = juce::Time::getMillisecondCounter() + 1500; // por pasta

        for (const auto& entry : juce::RangedDirectoryIterator (juce::File (folder), true, "*.flp;*.zip"))
        {
            files.push_back (entry.getFile());

            if (thread.threadShouldExit() || juce::Time::getMillisecondCounter() > deadline)
                break;
        }
    }

    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
    {
        return a.getLastModificationTime() > b.getLastModificationTime();
    });

    juce::File similar;

    for (const auto& file : files)
    {
        if (thread.threadShouldExit())
            return {};

        const int score = nameScore (file, name);
        if (score == 2)
            return file;
        if (score == 1 && similar == juce::File())
            similar = file;
    }

    const auto deadline = juce::Time::getMillisecondCounter() + 3000;

    for (size_t i = 0; i < files.size() && i < 60; ++i)
    {
        if (thread.threadShouldExit() || juce::Time::getMillisecondCounter() > deadline)
            break;

        if (titleMatches (files[i], name))
            return files[i];
    }

    return similar;
}
}
