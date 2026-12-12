#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include "Core.h"
#include "Discord.h"
#include "Flp.h"
#include "Find.h"
#include "Lang.h"

namespace
{
juce::String U (const char* text) { return juce::String::fromUTF8 (text); }

juce::String fromFlp (const std::u16string& text)
{
    using Type = juce::CharPointer_UTF16::CharType;
    return juce::String (juce::CharPointer_UTF16 (reinterpret_cast<const Type*> (text.c_str()))).trim();
}

// Procura a janela principal do FL dentro do próprio processo.
struct WindowSearch { std::wstring main, fallback; };

BOOL CALLBACK findFlWindow (HWND window, LPARAM param)
{
    DWORD pid = 0;
    GetWindowThreadProcessId (window, &pid);
    if (pid != GetCurrentProcessId())
        return TRUE;

    // InternalGetWindowText não manda mensagem para a thread da interface (evita travamento).
    wchar_t title[512] = {}, type[128] = {};
    InternalGetWindowText (window, title, 512);
    GetClassNameW (window, type, 128);

    auto& search = *reinterpret_cast<WindowSearch*> (param);

    if (std::wstring (type) == L"TFruityLoopsMainForm")
        search.main = title;
    else if (std::wstring (title).find (L"FL Studio") != std::wstring::npos)
        search.fallback = title;

    return TRUE;
}

std::wstring flWindowTitle()
{
    WindowSearch search;
    EnumWindows (findFlWindow, reinterpret_cast<LPARAM> (&search));
    return search.main.empty() ? search.fallback : search.main;
}

// "26.1.4.5589" (versão do executável) -> "v26.1.4 [build 5589]".
juce::String flBuild()
{
    const auto version = juce::File::getSpecialLocation (juce::File::hostApplicationPath).getVersion();
    const auto parts = juce::StringArray::fromTokens (version, ".", "");

    if (parts.size() < 4)
        return version;

    return "v" + parts[0] + "." + parts[1] + "." + parts[2] + " [build " + parts[3] + "]";
}

// Momento em que o FL Studio foi aberto (segundos Unix).
juce::int64 processStartTime()
{
    FILETIME created, exited, kernel, user;
    if (! GetProcessTimes (GetCurrentProcess(), &created, &exited, &kernel, &user))
        return juce::Time::currentTimeMillis() / 1000;

    ULARGE_INTEGER value;
    value.LowPart = created.dwLowDateTime;
    value.HighPart = created.dwHighDateTime;
    return static_cast<juce::int64> (value.QuadPart / 10000000ULL - 11644473600ULL);
}

juce::File settingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
             .getChildFile ("FLDRP").getChildFile ("client_id.txt");
}

juce::File optionsFile() { return settingsFile().getSiblingFile ("opcoes.xml"); }

enum Item { itemBpm, itemStatus, itemTime, itemCreated, itemChannels, itemPatterns,
            itemPlugins, itemNotes, itemClips, itemTracks, itemVersion, itemAuthor, itemCount };

static_assert ((int) lang::author == (int) itemAuthor, "Lang.h deve seguir a ordem dos itens");

enum Mode { modeProducing, modeListening, modeMixing, modeAway };

constexpr juce::int64 awayAfterMs = 2 * 60 * 1000;

// Painel do FL sob o mouse (classe da janela). "TFXForm" é o mixer.
juce::String panelUnderMouse()
{
    POINT point;
    if (! GetCursorPos (&point))
        return {};

    for (auto window = WindowFromPoint (point); window != nullptr; window = GetParent (window))
    {
        DWORD pid = 0;
        GetWindowThreadProcessId (window, &pid);
        if (pid != GetCurrentProcessId())
            return {};

        wchar_t type[128] = {};
        GetClassNameW (window, type, 128);
        const juce::String name (type);

        if (name.endsWith ("Form"))
            return name;
    }

    return {};
}

// Se houver várias cópias do plugin no projeto, só uma fala com o Discord.
std::atomic<void*> owner { nullptr };
}

//==============================================================================
class PresenceProcessor : public juce::AudioProcessor, private juce::Thread
{
public:
    PresenceProcessor()
        : AudioProcessor (BusesProperties()
              .withInput ("In", juce::AudioChannelSet::stereo(), true)
              .withOutput ("Out", juce::AudioChannelSet::stereo(), true)),
          juce::Thread ("DiscordPresence")
    {
        clientId = settingsFile().loadFileAsString().trim();

        if (auto xml = juce::parseXML (optionsFile()))
        {
            shown = xml->getIntAttribute ("shown", (1 << itemCount) - 1);
            folders.addLines (xml->getStringAttribute ("folders"));
            language = juce::jlimit (0, lang::count - 1, xml->getIntAttribute ("language", 0));
        }
        startThread();
    }

    ~PresenceProcessor() override
    {
        stopThread (3000);
        void* self = this;
        owner.compare_exchange_strong (self, nullptr);
    }

    // O áudio passa direto; só lemos o BPM e se está tocando.
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override
    {
        if (auto* head = getPlayHead())
            if (auto position = head->getPosition())
            {
                playing = position->getIsPlaying();
                if (auto tempo = position->getBpm())
                    bpm = *tempo;
            }
    }

    void setClientId (const juce::String& id)
    {
        const juce::ScopedLock lock (mutex);
        clientId = id.retainCharacters ("0123456789");
        settingsFile().getParentDirectory().createDirectory();
        settingsFile().replaceWithText (clientId);
    }

    juce::String getClientId() const { const juce::ScopedLock lock (mutex); return clientId; }
    int getConnectionKey() const { return connection; }
    bool isPublished() const     { return connection == lang::published; }
    int getLanguage() const      { return language; }

    void setLanguage (int value)
    {
        const juce::ScopedLock lock (mutex);
        language = juce::jlimit (0, lang::count - 1, value);
        saveOptions();
    }

    juce::String getActivityText() const
    {
        const int current = mode;

        if (current == modeAway)
            return tr (lang::afk) + " " + duration (awaySeconds);

        return tr (current == modeMixing ? lang::mixing : current == modeListening ? lang::listening
                                                                                  : lang::producing);
    }

    juce::String getFileText() const
    {
        const int key = fileKey;
        const juce::ScopedLock lock (mutex);
        return key == lang::readingFile ? tr (key) + " " + fileName : tr (key);
    }

    juce::String getPanel() const { const juce::ScopedLock lock (mutex); return panel; }
    // Tempo do FL (lido do arquivo) quando houver; senão, o contador do plugin.
    juce::int64 getTotal() const     { return fileSeconds >= 0 ? fileSeconds.load() : totalSeconds.load(); }

    std::atomic<bool> privateMode { false };

    void setFlpFile (const juce::String& path)
    {
        const juce::ScopedLock lock (mutex);
        flpPath = path;
    }

    // Escolha feita no botão: vale para o projeto aberto, mesmo que o nome não bata.
    void chooseFile (const juce::String& path)
    {
        const juce::ScopedLock lock (mutex);
        flpPath = path;
        chosenByUser = true;
        bindPending = true;

        // A pasta escolhida passa a fazer parte da busca automática.
        folders.addIfNotAlreadyThere (juce::File (path).getParentDirectory().getFullPathName());
        saveOptions();
    }

    bool isShown (int item) const { return (shown.load() & (1 << item)) != 0; }

    void setShown (int item, bool on)
    {
        const juce::ScopedLock lock (mutex);
        shown = on ? (shown.load() | (1 << item)) : (shown.load() & ~(1 << item));
        saveOptions();
    }

    juce::String getWindowTitle() const { const juce::ScopedLock lock (mutex); return windowTitle; }
    juce::String getFlpPath() const { const juce::ScopedLock lock (mutex); return flpPath; }

    void getStateInformation (juce::MemoryBlock& data) override
    {
        juce::XmlElement xml ("DiscordPresence");
        xml.setAttribute ("total", juce::String (totalSeconds.load()));
        xml.setAttribute ("private", privateMode.load());
        xml.setAttribute ("flp", getFlpPath());
        {
            const juce::ScopedLock lock (mutex);
            xml.setAttribute ("chosen", chosenByUser);
            xml.setAttribute ("bound", boundName);
        }
        copyXmlToBinary (xml, data);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
        {
            totalSeconds = xml->getStringAttribute ("total").getLargeIntValue();
            privateMode = xml->getBoolAttribute ("private");
            setFlpFile (xml->getStringAttribute ("flp"));
            const juce::ScopedLock lock (mutex);
            chosenByUser = xml->getBoolAttribute ("chosen");
            boundName = xml->getStringAttribute ("bound");
            bindPending = false;
        }
    }

    const juce::String getName() const override { return "FL Discord Presence"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

private:
    juce::String tr (int key) const { return U (lang::text (language, key)); }

    juce::String duration (juce::int64 seconds) const
    {
        return U (lang::duration (language, seconds).c_str());
    }

    void saveOptions() // chamar com o mutex travado
    {
        juce::XmlElement xml ("Opcoes");
        xml.setAttribute ("shown", shown.load());
        xml.setAttribute ("folders", folders.joinIntoString ("\n"));
        xml.setAttribute ("language", language.load());
        optionsFile().getParentDirectory().createDirectory();
        xml.writeTo (optionsFile());
    }

    // Guarda a última resposta para não abrir o zip a cada segundo.
    bool isProject (const juce::String& path, const juce::String& name)
    {
        const juce::File file (path);
        const auto key = path + "|" + name + "|"
                         + juce::String (file.getLastModificationTime().toMilliseconds());

        if (key != matchKey)
        {
            matchKey = key;
            matchResult = find::matches (file, name);
        }

        return matchResult;
    }

    bool isChosen (const juce::String& path, const juce::String& name)
    {
        const juce::ScopedLock lock (mutex);

        if (bindPending)
        {
            boundName = name;
            bindPending = false;
        }

        return chosenByUser && boundName == name && juce::File (path).existsAsFile();
    }

    // Relê o .flp só quando ele muda (ou seja, quando você salva).
    void refreshStats (const juce::String& projectName)
    {
        auto path = getFlpPath();
        int message = lang::noFile;

        // Procura sozinho quando o nome muda e, depois, a cada 60 s (pega versões mais novas).
        const auto now = juce::Time::getMillisecondCounter();

        if (projectName.isNotEmpty() && (projectName != searchedName || now - searchedAt > 60000))
        {
            const bool keepChosen = isChosen (path, projectName);
            juce::StringArray extra;
            {
                const juce::ScopedLock lock (mutex);
                extra = folders;
            }

            const auto found = find::projectFile (projectName, extra, *this);
            searchedName = projectName;
            searchedAt = now;

            // Um arquivo escolhido à mão só é trocado por outro de mesmo nome e mais novo.
            if (found.existsAsFile()
                && (! keepChosen
                    || (find::nameScore (found, projectName) == 2
                        && found.getLastModificationTime() > juce::File (path).getLastModificationTime())))
            {
                path = found.getFullPathName();
                const juce::ScopedLock lock (mutex);
                flpPath = path;
                chosenByUser = false;
            }
        }

        const bool chosen = isChosen (path, projectName);

        if (path.isEmpty())
        {
            stats = {};
        }
        else
        {
            const juce::File file (path);

            // Evita mostrar dados de outro projeto (template, "Salvar como"...).
            if (! chosen && ! isProject (path, projectName))
            {
                stats = {};
                loadedPath.clear();
            }
            else
            {
                const auto modified = file.getLastModificationTime().toMilliseconds();

                if (path != loadedPath || modified != loadedTime)
                {
                    if (path != loadedPath)
                        stats = {};

                    juce::MemoryBlock data;
                    if (find::load (file, projectName, data))
                    {
                        const auto result = flp::parse (static_cast<const uint8_t*> (data.getData()), data.getSize());
                        if (result.valid)
                        {
                            stats = result;
                            countedAtLoad = totalSeconds;
                            loadedPath = path;
                            loadedTime = modified;
                        }
                    }
                }

                message = stats.valid ? lang::readingFile : lang::readError;
            }
        }

        fileSeconds = stats.valid ? stats.workSeconds
                                      + juce::jmax ((juce::int64) 0, totalSeconds.load() - countedAtLoad)
                                  : -1;

        fileKey = message;
        const juce::ScopedLock lock (mutex);
        fileName = juce::File (path).getFileName();
    }

    // Lê a janela e o arquivo; funciona mesmo com o Discord fechado.
    void updateProject()
    {
        const auto title = flWindowTitle();
        projectName = juce::String (core::projectFromTitle (title).c_str());
        flVersion = juce::String (core::versionFromTitle (title).c_str());
        {
            const juce::ScopedLock lock (mutex);
            windowTitle = juce::String (title.c_str());
        }
        refreshStats (projectName);
    }

    juce::String buildActivity()
    {
        juce::String name (projectName);
        const auto author = stats.valid && isShown (itemAuthor) ? fromFlp (stats.author) : juce::String();

        // Com autor preenchido: "Título, [Autor]" (ou "projeto.flp, [Autor]" sem título).
        if (author.isNotEmpty() && name.isNotEmpty())
        {
            const auto projectTitle = fromFlp (stats.title);
            name = (projectTitle.isNotEmpty() ? projectTitle : name + ".flp") + ", [" + author + "]";
        }

        if (privateMode)         name = tr (lang::secretProject);
        else if (name.isEmpty()) name = tr (lang::unnamedProject);

        // Itens curtos vão de três em três; os longos aparecem sozinhos.
        juce::StringArray parts, lines;
        auto add = [this] (juce::StringArray& list, Item item, const juce::String& value)
        {
            if (isShown (item))
                list.add (tr (item) + ": " + value);
        };

        add (parts, itemBpm, juce::String (juce::roundToInt (bpm.load())));
        if (stats.valid)
        {
            add (parts, itemChannels, juce::String (stats.channels));
            add (parts, itemPatterns, juce::String (stats.patterns));
            add (parts, itemPlugins, juce::String (stats.plugins));
            add (parts, itemNotes, juce::String (stats.notes));
            add (parts, itemClips, juce::String (stats.clips));
            add (parts, itemTracks, juce::String (stats.tracks));
        }

        if (isShown (itemStatus))
            lines.add (getActivityText());

        for (int i = 0; i < parts.size(); i += 3)
        {
            auto line = parts[i];
            for (int j = i + 1; j < juce::jmin (i + 3, parts.size()); ++j)
                line << " | " << parts[j];
            lines.add (line);
        }

        add (lines, itemTime, duration (getTotal()));
        if (stats.valid && stats.createdDays > 0)
            add (lines, itemCreated, U (lang::date (language, flp::formatDate (stats.createdDays)).c_str()));
        if (isShown (itemVersion))
            lines.add (flVersion + " " + flBuild());

        auto info = lines.isEmpty() ? juce::String()
            : lines[core::cycleIndex (juce::Time::currentTimeMillis() / 1000, lines.size())];

        // Ausente: o AFK fica fixo até você voltar.
        if (mode == modeAway && isShown (itemStatus))
            info = getActivityText();

        auto* times = new juce::DynamicObject();
        times->setProperty ("start", processStartTime());

        auto* assets = new juce::DynamicObject();
        assets->setProperty ("large_image", "fl");
        assets->setProperty ("large_text", "FL Studio");

        auto* activity = new juce::DynamicObject();
        activity->setProperty ("details", name.paddedRight (' ', 2).substring (0, 127));
        if (info.isNotEmpty())
            activity->setProperty ("state", info);
        activity->setProperty ("timestamps", juce::var (times));
        activity->setProperty ("assets", juce::var (assets));

        return juce::JSON::toString (juce::var (activity), true);
    }

    // Decide o que você está fazendo e soma o tempo de trabalho.
    void updateMode (juce::int64 elapsedMs)
    {
        const auto now = juce::Time::currentTimeMillis();

        DWORD pid = 0;
        GetWindowThreadProcessId (GetForegroundWindow(), &pid);
        const bool focused = pid == GetCurrentProcessId();

        LASTINPUTINFO input { sizeof (LASTINPUTINFO), 0 };
        GetLastInputInfo (&input);
        const auto idleMs = static_cast<juce::int64> (GetTickCount() - input.dwTime);

        if (playing)
            lastActive = now;
        else if (focused)
            lastActive = juce::jmax (lastActive, now - idleMs);

        const auto awayMs = now - lastActive;
        const auto hovered = focused ? panelUnderMouse() : juce::String();

        awaySeconds = awayMs / 1000;
        mode = awayMs >= awayAfterMs                 ? modeAway
             : hovered == "TFXForm" && idleMs < 15000 ? modeMixing
             : playing                               ? modeListening
                                                     : modeProducing;

        if (mode != modeAway && (focused || playing))
            pendingMs += elapsedMs;

        totalSeconds += pendingMs / 1000;
        pendingMs %= 1000;

        if (hovered.isNotEmpty())
        {
            const juce::ScopedLock lock (mutex);
            panel = hovered;
        }
    }

    void run() override
    {
        DiscordPipe discord;
        juce::String connectedId, lastSent;
        juce::uint32 lastSendTime = 0, lastTick = juce::Time::getMillisecondCounter();
        lastActive = juce::Time::currentTimeMillis();

        while (! threadShouldExit())
        {
            wait (1000);

            void* expected = nullptr;
            if (! owner.compare_exchange_strong (expected, this) && expected != this)
            {
                lastTick = juce::Time::getMillisecondCounter();
                connection = lang::otherCopy;
                continue;
            }

            const auto now = juce::Time::getMillisecondCounter();
            updateMode (juce::jmin (now - lastTick, (juce::uint32) 5000));
            lastTick = now;

            updateProject();

            const auto id = getClientId();
            if (id.isEmpty())
            {
                connection = lang::needId;
                continue;
            }

            if (id != connectedId)
                discord.close();

            if (! discord.isOpen())
            {
                // Tenta reconectar no máximo a cada 10 s.
                if (id == connectedId && now - lastSendTime < 10000)
                    continue;

                connectedId = id;
                lastSendTime = now;
                lastSent.clear();

                if (! discord.open (("{\"v\":1,\"client_id\":\"" + id + "\"}").toStdString()))
                {
                    connection = lang::noDiscord;
                    continue;
                }

                connection = lang::connecting;
                continue; // espera o Discord responder antes de publicar
            }

            const auto error = discord.poll();
            if (error.empty() == false)
            {
                connection = lang::refused;
                continue;
            }

            if (! discord.isOpen())
            {
                connection = lang::refused;
                continue;
            }

            const auto activity = buildActivity();

            // O Discord limita a frequência: no mínimo 5 s entre atualizações.
            if (activity != lastSent && (lastSent.isEmpty() || now - lastSendTime >= 5000))
            {
                const auto message = "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":"
                                     + juce::String ((int) GetCurrentProcessId())
                                     + ",\"activity\":" + activity + "},\"nonce\":\""
                                     + juce::Uuid().toString() + "\"}";

                if (discord.send (1, message.toStdString()))
                {
                    lastSent = activity;
                    lastSendTime = now;
                    connection = lang::published;
                }
            }
        }
    }

    juce::CriticalSection mutex;
    juce::String clientId, flpPath, fileName, panel;
    std::atomic<int> language { 0 }, connection { lang::connecting }, fileKey { lang::noFile },
                     mode { modeProducing };
    std::atomic<juce::int64> awaySeconds { 0 };
    juce::int64 lastActive = 0, pendingMs = 0;
    juce::String loadedPath, searchedName;  // usados só pela thread do Discord
    juce::uint32 searchedAt = 0;
    juce::String matchKey, boundName, windowTitle;
    bool chosenByUser = false, bindPending = false;
    bool matchResult = false;
    juce::int64 countedAtLoad = 0;    // contador no momento da última leitura do .flp
    juce::int64 loadedTime = 0;
    flp::Stats stats;
    std::atomic<juce::int64> totalSeconds { 0 };
    std::atomic<double> bpm { 120.0 };
    std::atomic<bool> playing { false };
    std::atomic<int> shown { (1 << itemCount) - 1 };
    juce::StringArray folders;                 // protegido pelo mutex
    juce::String projectName, flVersion;       // usados só pela thread do Discord
    std::atomic<juce::int64> fileSeconds { -1 };
};

#include "Editor.h"

juce::AudioProcessorEditor* PresenceProcessor::createEditor() { return new PresenceEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PresenceProcessor(); }
