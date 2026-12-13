#include <juce_audio_utils/juce_audio_utils.h>
#include <uiautomation.h>
#include <shobjidl.h>
#include <atomic>
#include <vector>
#include "Core.h"
#include "Discord.h"
#include "Flp.h"
#include "Find.h"
#include "Lang.h"

namespace
{
//==============================================================================
// Hooks internos no processo do FL Studio (x64):
// 1) IAT Hook em CreateFileW na FLEngine_x64.dll para capturar o arquivo aberto no Browser
// 2) VTable Hook em ITaskbarList3::SetProgressValue para capturar o progresso real da exportação
//==============================================================================
namespace process_hooks
{
    juce::CriticalSection hookMutex;
    juce::String lastOpenedBrowserFile;
    juce::int64 lastOpenedBrowserMs = 0;

    std::atomic<uint64_t> taskbarCompleted { 0 };
    std::atomic<uint64_t> taskbarTotal { 0 };
    std::atomic<juce::int64> taskbarUpdateMs { 0 };

    using CreateFileWFn = HANDLE (WINAPI*) (LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
    CreateFileWFn origCreateFileW = nullptr;
    void** iatSlotCreateFileW = nullptr;

    using SetProgressValueFn = HRESULT (STDMETHODCALLTYPE*) (ITaskbarList3*, HWND, ULONGLONG, ULONGLONG);
    SetProgressValueFn origSetProgressValue = nullptr;
    void** vtableSlotSetProgressValue = nullptr;

    bool isSupportedBrowserExt (const juce::String& fileName)
    {
        static const char* const exts[] = {
            ".wav", ".mp3", ".ogg", ".flac", ".aif", ".aiff", ".m4a", ".wma", ".opus",
            ".fst", ".fxp", ".fxb", ".mid", ".midi", ".fsc", ".sf2", ".dwp", ".nki",
            ".rx2", ".rex", ".syn", ".speech"
        };
        const auto lower = fileName.toLowerCase();
        for (const auto* ext : exts)
            if (lower.endsWith (ext))
                return true;
        return false;
    }

    HANDLE WINAPI hookedCreateFileW (LPCWSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode,
                                     LPSECURITY_ATTRIBUTES lpSecurityAttributes, DWORD dwCreationDisposition,
                                     DWORD dwFlagsAndAttributes, HANDLE hTemplateFile)
    {
        if (lpFileName != nullptr && dwCreationDisposition == OPEN_EXISTING && (dwDesiredAccess & GENERIC_READ) != 0)
        {
            const juce::String fullPath (lpFileName);
            if (fullPath.length() > 4)
            {
                const int slash = juce::jmax (fullPath.lastIndexOfChar ('\\'), fullPath.lastIndexOfChar ('/'));
                const auto baseName = slash >= 0 ? fullPath.substring (slash + 1) : fullPath;

                if (baseName.isNotEmpty()
                    && ! baseName.startsWithIgnoreCase ("FL")
                    && isSupportedBrowserExt (baseName))
                {
                    const juce::ScopedLock sl (hookMutex);
                    lastOpenedBrowserFile = baseName;
                    lastOpenedBrowserMs = juce::Time::currentTimeMillis();
                }
            }
        }

        return origCreateFileW (lpFileName, dwDesiredAccess, dwShareMode, lpSecurityAttributes,
                                dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    }

    HRESULT STDMETHODCALLTYPE hookedSetProgressValue (ITaskbarList3* self, HWND hwnd,
                                                      ULONGLONG ullCompleted, ULONGLONG ullTotal)
    {
        if (ullTotal > 0 && ullCompleted <= ullTotal)
        {
            taskbarCompleted.store (ullCompleted);
            taskbarTotal.store (ullTotal);
            taskbarUpdateMs.store (juce::Time::currentTimeMillis());
        }

        return origSetProgressValue (self, hwnd, ullCompleted, ullTotal);
    }

    bool patchPointer (void** slot, void* newFunc, void** outOrig)
    {
        if (slot == nullptr || newFunc == nullptr)
            return false;

        DWORD oldProtect = 0;
        if (! VirtualProtect (slot, sizeof (void*), PAGE_READWRITE, &oldProtect))
            return false;

        if (outOrig != nullptr && *outOrig == nullptr)
            *outOrig = *slot;

        *slot = newFunc;
        VirtualProtect (slot, sizeof (void*), oldProtect, &oldProtect);
        return true;
    }

    void installIatCreateFileW (HMODULE mod)
    {
        if (mod == nullptr || iatSlotCreateFileW != nullptr)
            return;

        auto* base = reinterpret_cast<uint8_t*> (mod);
        auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*> (base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE)
            return;

        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*> (base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE)
            return;

        const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (dir.VirtualAddress == 0 || dir.Size == 0)
            return;

        auto* imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*> (base + dir.VirtualAddress);
        for (; imp->Name != 0; ++imp)
        {
            const char* dllName = reinterpret_cast<const char*> (base + imp->Name);
            if (_stricmp (dllName, "kernel32.dll") != 0 && _stricmp (dllName, "api-ms-win-core-file-l1-1-0.dll") != 0)
                continue;

            auto* origThunk = reinterpret_cast<IMAGE_THUNK_DATA*> (base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
            auto* firstThunk = reinterpret_cast<IMAGE_THUNK_DATA*> (base + imp->FirstThunk);

            for (; origThunk->u1.AddressOfData != 0; ++origThunk, ++firstThunk)
            {
                if (IMAGE_SNAP_BY_ORDINAL (origThunk->u1.Ordinal))
                    continue;

                auto* byName = reinterpret_cast<IMAGE_IMPORT_BY_NAME*> (base + origThunk->u1.AddressOfData);
                if (strcmp (reinterpret_cast<const char*> (byName->Name), "CreateFileW") == 0)
                {
                    void** slot = reinterpret_cast<void**> (&firstThunk->u1.Function);
                    if (patchPointer (slot, reinterpret_cast<void*> (&hookedCreateFileW),
                                      reinterpret_cast<void**> (&origCreateFileW)))
                    {
                        iatSlotCreateFileW = slot;
                    }
                    return;
                }
            }
        }
    }

    void installTaskbarHook()
    {
        if (vtableSlotSetProgressValue != nullptr)
            return;

        ITaskbarList3* tb = nullptr;
        if (SUCCEEDED (CoCreateInstance (CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                                         IID_ITaskbarList3, reinterpret_cast<void**> (&tb))) && tb != nullptr)
        {
            if (SUCCEEDED (tb->HrInit()))
            {
                void** vtable = *reinterpret_cast<void***> (tb);
                // ITaskbarList3::SetProgressValue é o índice 9 na vtable
                void** slot = &vtable[9];
                if (patchPointer (slot, reinterpret_cast<void*> (&hookedSetProgressValue),
                                  reinterpret_cast<void**> (&origSetProgressValue)))
                {
                    vtableSlotSetProgressValue = slot;
                }
            }
            tb->Release();
        }
    }

    void install()
    {
        if (HMODULE flEngine = GetModuleHandleW (L"FLEngine_x64.dll"))
            installIatCreateFileW (flEngine);
        else if (HMODULE flExe = GetModuleHandleW (nullptr))
            installIatCreateFileW (flExe);

        installTaskbarHook();
    }

    void uninstall()
    {
        if (iatSlotCreateFileW != nullptr && origCreateFileW != nullptr)
        {
            patchPointer (iatSlotCreateFileW, reinterpret_cast<void*> (origCreateFileW), nullptr);
            iatSlotCreateFileW = nullptr;
        }
        if (vtableSlotSetProgressValue != nullptr && origSetProgressValue != nullptr)
        {
            patchPointer (vtableSlotSetProgressValue, reinterpret_cast<void*> (origSetProgressValue), nullptr);
            vtableSlotSetProgressValue = nullptr;
        }
    }

    juce::String recentBrowserFile (juce::int64 nowMs, juce::int64 maxAgeMs = 15000)
    {
        const juce::ScopedLock sl (hookMutex);
        if (lastOpenedBrowserFile.isNotEmpty() && (nowMs - lastOpenedBrowserMs) <= maxAgeMs)
            return lastOpenedBrowserFile;
        return {};
    }

    juce::String recentTaskbarProgress (juce::int64 nowMs)
    {
        const auto age = nowMs - taskbarUpdateMs.load();
        const auto tot = taskbarTotal.load();
        const auto cur = taskbarCompleted.load();
        if (age <= 4000 && tot > 0 && cur <= tot)
        {
            const int pct = (int) ((cur * 100ULL) / tot);
            return juce::String (pct) + "%";
        }
        return {};
    }
}

// Remove caracteres de controle ASCII (< 0x20), DEL (0x7F), caracteres de largura zero
// e símbolos privados (Private Use Area U+E000..U+F8FF) que o Delphi/FL Studio injeta
// para formatação de ícone/cor e que viram quadrados vazios ("▯") no Discord!
juce::String sanitizeDiscordText (const juce::String& raw)
{
    juce::String out;
    out.preallocateBytes ((size_t) raw.getNumBytesAsUTF8() + 4);

    auto ptr = raw.getCharPointer();
    while (! ptr.isEmpty())
    {
        const juce::juce_wchar c = ptr.getAndAdvance();

        // Ignora caracteres de controle (exceto espaço normal), DEL, BOM/Zero-Width e PUA do FL Studio
        if (c < 0x20
            || c == 0x7F
            || (c >= 0x80 && c <= 0x9F)
            || (c >= 0x200B && c <= 0x200F)
            || c == 0xFEFF
            || (c >= 0xE000 && c <= 0xF8FF)
            || c == 0xFFFD)
        {
            continue;
        }

        out += juce::String::charToString (c);
    }

    return out.trim();
}

juce::String U (const char* text) { return juce::String::fromUTF8 (text); }

juce::String fromFlp (const std::u16string& text)
{
    using Type = juce::CharPointer_UTF16::CharType;
    return sanitizeDiscordText (juce::String (juce::CharPointer_UTF16 (reinterpret_cast<const Type*> (text.c_str()))));
}

// Procura a janela principal do FL dentro do próprio processo.
struct WindowSearch { HWND mainHwnd = nullptr; std::wstring main, fallback; };

BOOL CALLBACK findFlWindow (HWND window, LPARAM param)
{
    DWORD pid = 0;
    GetWindowThreadProcessId (window, &pid);
    if (pid != GetCurrentProcessId())
        return TRUE;

    wchar_t title[512] = {}, type[128] = {};
    InternalGetWindowText (window, title, 512);
    GetClassNameW (window, type, 128);

    auto& search = *reinterpret_cast<WindowSearch*> (param);

    if (std::wstring (type) == L"TFruityLoopsMainForm")
    {
        search.mainHwnd = window;
        search.main = title;
    }
    else if (std::wstring (title).find (L"FL Studio") != std::wstring::npos)
    {
        search.fallback = title;
    }

    return TRUE;
}

WindowSearch flMainWindow()
{
    WindowSearch search;
    EnumWindows (findFlWindow, reinterpret_cast<LPARAM> (&search));
    return search;
}

std::wstring flWindowTitle()
{
    const auto search = flMainWindow();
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

enum Mode
{
    modeProducing,
    modeListeningSong,
    modeListeningPattern,
    modeMixing,
    modePianoRoll,
    modeChannelRack,
    modeBrowser,
    modeSettings,
    modePlugin,
    modeRecording,
    modeRendering,
    modeAway
};

constexpr juce::int64 awayAfterMs = 2 * 60 * 1000;

// Limpa sufixos de roteamento e wrapper do FL no título de um plugin:
// "Serum (Mixer track 1)" -> "Serum" | "FabFilter Pro-Q 3 [Master]" -> "FabFilter Pro-Q 3"
juce::String cleanPluginTitle (const juce::String& rawTitle)
{
    auto name = sanitizeDiscordText (rawTitle);

    if (name.startsWithIgnoreCase ("Wrapper:"))
        name = name.substring (8).trim();

    // Remove parênteses finais como "(Mixer track 1)", "(Insert 2)", "(Master)", "(bridged)", "(64bit)"
    while (name.endsWithChar (')'))
    {
        const int open = name.lastIndexOfChar ('(');
        if (open > 1)
            name = name.substring (0, open).trim();
        else
            break;
    }

    while (name.endsWithChar (']'))
    {
        const int open = name.lastIndexOfChar ('[');
        if (open > 1)
            name = name.substring (0, open).trim();
        else
            break;
    }

    // Remove prefixo de slot/canal se vier no formato "Slot 1 - ValhallaVintageVerb"
    const int dashIdx = name.indexOf (" - ");
    if (dashIdx > 0 && name.substring (0, dashIdx).startsWithIgnoreCase ("Slot "))
        name = name.substring (dashIdx + 3).trim();

    return name;
}

bool isSettingsWindow (const juce::String& className, const juce::String& title)
{
    if (className == "TEnvForm"
        || className == "TMIDIForm"
        || className == "TAudioForm"
        || className == "TGeneralForm"
        || className == "TFileForm"
        || className == "TProjectInfoForm"
        || className == "TSystemForm")
        return true;

    const auto t = title.trim();
    if (t.equalsIgnoreCase ("Settings")
        || t.startsWithIgnoreCase ("Settings -")
        || t.endsWithIgnoreCase ("- Settings")
        || t.equalsIgnoreCase ("System settings")
        || t.equalsIgnoreCase ("MIDI settings")
        || t.equalsIgnoreCase ("Audio settings")
        || t.equalsIgnoreCase ("General settings")
        || t.equalsIgnoreCase ("File settings")
        || t.equalsIgnoreCase ("Project info")
        || t.equalsIgnoreCase ("Project general settings"))
        return true;

    return false;
}

bool isSelfPluginTitle (const juce::String& title)
{
    const auto cleaned = cleanPluginTitle (title);
    return cleaned.containsIgnoreCase ("Discord Presence")
        || cleaned.containsIgnoreCase ("FL Discord Presence")
        || cleaned.equalsIgnoreCase ("FLDRP")
        || title.containsIgnoreCase ("Discord Presence");
}

bool isFlSystemWindow (const juce::String& className, const juce::String& title)
{
    if (className == "TFruityLoopsMainForm"
        || className == "TFXForm"
        || className == "TPianoRollForm"
        || className == "TPianoRoll"
        || className == "TStepSeqForm"
        || className == "TChannelsForm"
        || className == "TBrowserForm"
        || className == "TSampleBrowserForm"
        || className == "TQuickFontCacheForm"
        || className == "TNewStuffForm"
        || className == "TAboutForm"
        || className == "TEventEditForm"
        || className == "TPlaylistForm"
        || isSettingsWindow (className, title))
        return true;

    const auto t = title.trim();
    if (t.isEmpty()
        || isSelfPluginTitle (t)
        || t.startsWithIgnoreCase ("FL Studio")
        || t.equalsIgnoreCase ("Mixer")
        || t.startsWithIgnoreCase ("Mixer -")
        || t.equalsIgnoreCase ("Playlist")
        || t.startsWithIgnoreCase ("Playlist -")
        || t.equalsIgnoreCase ("Channel rack")
        || t.equalsIgnoreCase ("Piano roll")
        || t.startsWithIgnoreCase ("Piano roll -")
        || t.equalsIgnoreCase ("Browser")
        || t.startsWithIgnoreCase ("Browser -")
        || t.equalsIgnoreCase ("Hint bar")
        || t.equalsIgnoreCase ("Tool bar")
        || t.equalsIgnoreCase ("Toolbar"))
        return true;

    return false;
}

struct WindowCandidate
{
    HWND hwnd = nullptr;
    juce::String className;
    juce::String title;
};

// Inspeciona a hierarquia acima de um ponto ou foco para achar o Form/Plugin ativo.
WindowCandidate inspectWindowChain (HWND start)
{
    WindowCandidate fallback;

    for (auto w = start; w != nullptr; w = GetParent (w))
    {
        DWORD pid = 0;
        GetWindowThreadProcessId (w, &pid);
        if (pid != GetCurrentProcessId())
            break;

        wchar_t type[128] = {}, title[256] = {};
        GetClassNameW (w, type, 128);
        InternalGetWindowText (w, title, 256);

        const juce::String cls (type);
        const juce::String ttl = sanitizeDiscordText (juce::String (title));

        if (fallback.hwnd == nullptr && cls.endsWith ("Form"))
            fallback = { w, cls, ttl };

        // Se achou um wrapper/plugin ou janela específica com título válido, retorna logo
        if (cls == "TPluginForm" || cls == "TWrapperForm"
            || (cls.endsWith ("Form") && cls != "TFruityLoopsMainForm"))
        {
            return { w, cls, ttl };
        }
    }

    return fallback;
}

struct ForegroundInfo
{
    bool ours = false;
    HWND hwnd = nullptr;
    HWND activeFormHwnd = nullptr;
    juce::String type;
    juce::String title;
};

ForegroundInfo foregroundInfo()
{
    auto window = GetForegroundWindow();
    if (window == nullptr)
        return {};

    DWORD pid = 0;
    GetWindowThreadProcessId (window, &pid);
    if (pid != GetCurrentProcessId())
        return {};

    wchar_t type[128] = {}, title[256] = {};
    GetClassNameW (window, type, 128);
    InternalGetWindowText (window, title, 256);

    juce::String cls (type);
    juce::String ttl = sanitizeDiscordText (juce::String (title));
    HWND activeForm = window;

    // No FL Studio (Delphi VCL), GetGUIThreadInfo revela exatamente o controle/painel/plugin
    // que recebeu o foco ou está ativo no topo da pilha MDI/Z-order dentro da thread da UI.
    GUITHREADINFO gui { sizeof (GUITHREADINFO) };
    if (GetGUIThreadInfo (GetWindowThreadProcessId (window, nullptr), &gui))
    {
        HWND focusTarget = gui.hwndFocus != nullptr ? gui.hwndFocus : gui.hwndActive;
        if (focusTarget != nullptr && focusTarget != window)
        {
            const auto chain = inspectWindowChain (focusTarget);
            if (chain.hwnd != nullptr && chain.className != "TFruityLoopsMainForm")
            {
                activeForm = chain.hwnd;
                cls = chain.className;
                if (chain.title.isNotEmpty())
                    ttl = chain.title;
            }
        }
    }

    return { true, window, activeForm, cls, ttl };
}

WindowCandidate panelUnderMouseInfo()
{
    POINT point;
    if (! GetCursorPos (&point))
        return {};

    auto w = WindowFromPoint (point);
    if (w == nullptr)
        return {};

    DWORD pid = 0;
    GetWindowThreadProcessId (w, &pid);
    if (pid != GetCurrentProcessId())
        return {};

    return inspectWindowChain (w);
}

// Extrai o nome + extensão do arquivo selecionado/hover no Browser do FL Studio
// (ex: "kick_01.wav", "Lead_Serum.fst", "Loop.mp3", "Preset.fxp", "Score.fsc", "Midi.mid")
juce::String extractBrowserFileName (const juce::String& raw)
{
    auto text = sanitizeDiscordText (raw);
    if (text.isEmpty())
        return {};

    // Remove prefixos comuns da Hint Bar / Browser do FL
    for (const auto* prefix : { "Browser:", "Browser -", "Preview:", "Sample:", "File:", "Selected:" })
        if (text.startsWithIgnoreCase (prefix))
            text = text.substring ((int) strlen (prefix)).trim();

    if (text.containsChar ('\\'))
        text = text.fromLastOccurrenceOf ("\\", false, false).trim();
    if (text.containsChar ('/'))
        text = text.fromLastOccurrenceOf ("/", false, false).trim();

    static const char* const validExts[] = {
        ".wav", ".mp3", ".ogg", ".flac", ".aif", ".aiff", ".m4a", ".wma", ".opus",
        ".fst", ".fxp", ".fxb", ".mid", ".midi", ".fsc", ".sf2", ".dwp", ".nki",
        ".rx2", ".rex", ".zip", ".syn", ".speech"
    };

    const auto lower = text.toLowerCase();
    for (const auto* ext : validExts)
    {
        const int extPos = lower.indexOf (ext);
        if (extPos > 0)
        {
            const int afterExt = extPos + (int) strlen (ext);
            if (afterExt == text.length()
                || ! juce::CharacterFunctions::isLetterOrDigit (text[afterExt]))
            {
                int startPos = extPos - 1;
                while (startPos > 0)
                {
                    const auto ch = text[startPos - 1];
                    if (ch == '\\' || ch == '/' || ch == ':' || ch == '|' || ch == '\n' || ch == '\r' || ch == '\t')
                        break;
                    if (startPos >= 3 && text.substring (startPos - 3, startPos) == " - ")
                        break;
                    --startPos;
                }

                const auto candidate = text.substring (startPos, afterExt).trim();
                if (candidate.length() > (int) strlen (ext)
                    && ! candidate.endsWithIgnoreCase (".flp")
                    && ! candidate.equalsIgnoreCase ("FL.exe")
                    && ! candidate.equalsIgnoreCase ("FL64.exe"))
                {
                    return candidate;
                }
            }
        }
    }

    return {};
}

// Varre todos os elementos UI Automation dentro da janela do Browser (ou do FL) buscando
// o item selecionado (SelectionItemPattern / LegacyIAccessible / Focus / Hover)
juce::String queryUiaBrowserSelection (HWND browserHwnd, HWND mainHwnd)
{
    IUIAutomation* uia = nullptr;
    if (FAILED (CoCreateInstance (__uuidof (CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof (IUIAutomation), reinterpret_cast<void**> (&uia))) || uia == nullptr)
        return {};

    juce::String result;

    auto extractFromElement = [] (IUIAutomationElement* elem) -> juce::String
    {
        if (elem == nullptr)
            return {};

        BSTR bstr = nullptr;
        if (SUCCEEDED (elem->get_CurrentName (&bstr)) && bstr != nullptr)
        {
            const juce::String name (bstr);
            SysFreeString (bstr);
            auto found = extractBrowserFileName (name);
            if (found.isNotEmpty())
                return found;
        }

        // Em controles Delphi VCL / customizados, o texto do nó selecionado muitas vezes fica no ValuePattern
        IUIAutomationValuePattern* valPat = nullptr;
        if (SUCCEEDED (elem->GetCurrentPatternAs (UIA_ValuePatternId, __uuidof (IUIAutomationValuePattern),
                                                  reinterpret_cast<void**> (&valPat))) && valPat != nullptr)
        {
            BSTR vstr = nullptr;
            if (SUCCEEDED (valPat->get_CurrentValue (&vstr)) && vstr != nullptr)
            {
                const juce::String val (vstr);
                SysFreeString (vstr);
                auto found = extractBrowserFileName (val);
                if (found.isNotEmpty())
                {
                    valPat->Release();
                    return found;
                }
            }
            valPat->Release();
        }

        // LegacyIAccessible (MSAA) — usado pelo Delphi VCL para Hint Bar e itens da árvore do Browser
        IUIAutomationLegacyIAccessiblePattern* accPat = nullptr;
        if (SUCCEEDED (elem->GetCurrentPatternAs (UIA_LegacyIAccessiblePatternId, __uuidof (IUIAutomationLegacyIAccessiblePattern),
                                                  reinterpret_cast<void**> (&accPat))) && accPat != nullptr)
        {
            BSTR astr = nullptr;
            if (SUCCEEDED (accPat->get_CurrentName (&astr)) && astr != nullptr)
            {
                auto found = extractBrowserFileName (juce::String (astr));
                SysFreeString (astr);
                if (found.isNotEmpty())
                {
                    accPat->Release();
                    return found;
                }
            }
            BSTR vstr = nullptr;
            if (SUCCEEDED (accPat->get_CurrentValue (&vstr)) && vstr != nullptr)
            {
                auto found = extractBrowserFileName (juce::String (vstr));
                SysFreeString (vstr);
                if (found.isNotEmpty())
                {
                    accPat->Release();
                    return found;
                }
            }
            accPat->Release();
        }

        return {};
    };

    // 1. Tenta o elemento focado
    IUIAutomationElement* focusedElem = nullptr;
    if (SUCCEEDED (uia->GetFocusedElement (&focusedElem)) && focusedElem != nullptr)
    {
        int pid = 0;
        if (SUCCEEDED (focusedElem->get_CurrentProcessId (&pid)) && pid == (int) GetCurrentProcessId())
            result = extractFromElement (focusedElem);
        focusedElem->Release();
    }

    // 2. Se achou a janela do Browser (TBrowserForm / TSampleBrowserForm), procura filhos com IsSelected = True
    HWND targetRoot = (browserHwnd != nullptr) ? browserHwnd : mainHwnd;
    if (result.isEmpty() && targetRoot != nullptr)
    {
        IUIAutomationElement* root = nullptr;
        if (SUCCEEDED (uia->ElementFromHandle (targetRoot, &root)) && root != nullptr)
        {
            VARIANT varTrue;
            varTrue.vt = VT_BOOL;
            varTrue.boolVal = VARIANT_TRUE;

            IUIAutomationCondition* selCond = nullptr;
            if (SUCCEEDED (uia->CreatePropertyCondition (UIA_SelectionItemIsSelectedPropertyId, varTrue, &selCond)) && selCond != nullptr)
            {
                IUIAutomationElementArray* selElems = nullptr;
                if (SUCCEEDED (root->FindAll (TreeScope_Descendants, selCond, &selElems)) && selElems != nullptr)
                {
                    int len = 0;
                    selElems->get_Length (&len);
                    for (int i = 0; i < len && result.isEmpty(); ++i)
                    {
                        IUIAutomationElement* el = nullptr;
                        if (SUCCEEDED (selElems->GetElement (i, &el)) && el != nullptr)
                        {
                            result = extractFromElement (el);
                            el->Release();
                        }
                    }
                    selElems->Release();
                }
                selCond->Release();
            }

            // 3. Varre os elementos visíveis dentro da janela alvo (Browser e Hint Bar da janela principal)
            if (result.isEmpty())
            {
                IUIAutomationCondition* trueCond = nullptr;
                if (SUCCEEDED (uia->CreateTrueCondition (&trueCond)) && trueCond != nullptr)
                {
                    IUIAutomationElementArray* allElems = nullptr;
                    if (SUCCEEDED (root->FindAll (TreeScope_Descendants, trueCond, &allElems)) && allElems != nullptr)
                    {
                        int len = 0;
                        allElems->get_Length (&len);
                        for (int i = 0; i < len && i < 200 && result.isEmpty(); ++i)
                        {
                            IUIAutomationElement* el = nullptr;
                            if (SUCCEEDED (allElems->GetElement (i, &el)) && el != nullptr)
                            {
                                result = extractFromElement (el);
                                el->Release();
                            }
                        }
                        allElems->Release();
                    }
                    trueCond->Release();
                }
            }

            root->Release();
        }
    }

    // 3b. Se procurou só na janela do Browser e não achou, varre também a janela principal (Hint Bar do FL Studio)
    if (result.isEmpty() && browserHwnd != nullptr && mainHwnd != nullptr && browserHwnd != mainHwnd)
    {
        IUIAutomationElement* mainRoot = nullptr;
        if (SUCCEEDED (uia->ElementFromHandle (mainHwnd, &mainRoot)) && mainRoot != nullptr)
        {
            IUIAutomationCondition* trueCond = nullptr;
            if (SUCCEEDED (uia->CreateTrueCondition (&trueCond)) && trueCond != nullptr)
            {
                IUIAutomationElementArray* mainElems = nullptr;
                if (SUCCEEDED (mainRoot->FindAll (TreeScope_Descendants, trueCond, &mainElems)) && mainElems != nullptr)
                {
                    int len = 0;
                    mainElems->get_Length (&len);
                    for (int i = 0; i < len && i < 250 && result.isEmpty(); ++i)
                    {
                        IUIAutomationElement* el = nullptr;
                        if (SUCCEEDED (mainElems->GetElement (i, &el)) && el != nullptr)
                        {
                            result = extractFromElement (el);
                            el->Release();
                        }
                    }
                    mainElems->Release();
                }
                trueCond->Release();
            }
            mainRoot->Release();
        }
    }

    // 4. Por último, tenta o elemento sob o cursor do mouse
    if (result.isEmpty())
    {
        POINT pt;
        if (GetCursorPos (&pt))
        {
            IUIAutomationElement* hoverElem = nullptr;
            if (SUCCEEDED (uia->ElementFromPoint (pt, &hoverElem)) && hoverElem != nullptr)
            {
                int pid = 0;
                if (SUCCEEDED (hoverElem->get_CurrentProcessId (&pid)) && pid == (int) GetCurrentProcessId())
                    result = extractFromElement (hoverElem);
                hoverElem->Release();
            }
        }
    }

    uia->Release();
    return result;
}

// Lê textos da Hint Bar e controles filhos da janela do Browser / MainForm (via WM_GETTEXT e InternalGetWindowText)
struct BrowserScanContext
{
    juce::String foundFile;
    HWND browserHwnd = nullptr;
};

juce::String readWindowTextFull (HWND hwnd)
{
    wchar_t buf[512] = {};
    DWORD_PTR len = 0;
    if (SendMessageTimeoutW (hwnd, WM_GETTEXT, 512, reinterpret_cast<LPARAM> (buf),
                             SMTO_ABORTIFHUNG | SMTO_BLOCK, 15, &len) != 0 && len > 0)
    {
        return sanitizeDiscordText (juce::String (buf));
    }

    InternalGetWindowText (hwnd, buf, 512);
    return sanitizeDiscordText (juce::String (buf));
}

BOOL CALLBACK scanChildWindowsForBrowser (HWND hwnd, LPARAM param)
{
    if (! IsWindowVisible (hwnd))
        return TRUE;

    auto& ctx = *reinterpret_cast<BrowserScanContext*> (param);

    wchar_t cls[128] = {};
    GetClassNameW (hwnd, cls, 128);
    const juce::String className (cls);

    if (className == "TBrowserForm" || className == "TSampleBrowserForm")
        ctx.browserHwnd = hwnd;

    if (ctx.foundFile.isEmpty())
    {
        const auto text = readWindowTextFull (hwnd);
        if (text.isNotEmpty())
        {
            const auto candidate = extractBrowserFileName (text);
            if (candidate.isNotEmpty())
                ctx.foundFile = candidate;
        }
    }

    return TRUE;
}

juce::String detectBrowserFile (HWND mainHwnd, HWND activeBrowserHwnd, const juce::String& activeTitle)
{
    // 0. Prioridade máxima: arquivo realmente aberto/previewed pelo FLEngine_x64.dll no Browser
    auto hookedFile = process_hooks::recentBrowserFile (juce::Time::currentTimeMillis());
    if (hookedFile.isNotEmpty())
        return hookedFile;

    // 1. Tenta pelo título da própria janela ativa/hover
    auto direct = extractBrowserFileName (activeTitle);
    if (direct.isNotEmpty())
        return direct;

    // 2. Varre controles filhos da janela principal (Hint Bar, TBrowserForm, TQuickTree, etc.)
    HWND browserHwnd = activeBrowserHwnd;
    if (mainHwnd != nullptr)
    {
        BrowserScanContext ctx;
        EnumChildWindows (mainHwnd, scanChildWindowsForBrowser, reinterpret_cast<LPARAM> (&ctx));
        if (browserHwnd == nullptr)
            browserHwnd = ctx.browserHwnd;
        if (ctx.foundFile.isNotEmpty())
            return ctx.foundFile;
    }

    // 3. Tenta via UI Automation (captura o nó selecionado/focado ou sob o mouse no Browser do FL)
    auto uiaFile = queryUiaBrowserSelection (browserHwnd, mainHwnd);
    if (uiaFile.isNotEmpty())
        return uiaFile;

    return {};
}

// Extrai o progresso da exportação no formato "108 - 161" a partir de textos ou UI Automation da janela de renderização
juce::String parseExportProgressFromText (const juce::String& rawText)
{
    const auto text = sanitizeDiscordText (rawText);
    if (text.isEmpty())
        return {};

    // Ignora textos típicos de configuração que possuem números mas não são barra de progresso
    if (text.containsIgnoreCase ("kbps")
        || text.containsIgnoreCase ("bit")
        || text.containsIgnoreCase ("hz")
        || text.containsIgnoreCase ("point")
        || text.containsIgnoreCase ("sinc")
        || text.containsIgnoreCase ("depth")
        || text.containsIgnoreCase ("mb")
        || text.containsIgnoreCase ("kb"))
        return {};

    // Ignora horários no formato MM:SS ou HH:MM:SS (ex: "01:23")
    if (text.containsChar (':') && ! text.containsChar ('/') && ! text.containsChar ('-'))
        return {};

    juce::String normalized = text;
    normalized = normalized.replace ("/", " ")
                           .replace ("-", " ")
                           .replace ("(", " ")
                           .replace (")", " ")
                           .replace ("[", " ")
                           .replace ("]", " ")
                           .replace ("of", " ")
                           .replace ("de", " ");
    const auto tokens = juce::StringArray::fromTokens (normalized, " ", "");

    for (int i = 0; i + 1 < tokens.size(); ++i)
    {
        const auto& a = tokens[i];
        const auto& b = tokens[i + 1];
        if (a.isNotEmpty() && b.isNotEmpty()
            && a.containsOnly ("0123456789") && b.containsOnly ("0123456789"))
        {
            const int cur = a.getIntValue();
            const int tot = b.getIntValue();
            if (tot > 1 && cur >= 0 && cur <= tot)
                return juce::String (cur) + " - " + juce::String (tot);
        }
    }

    return {};
}

// Extrai o nome do arquivo de áudio sendo exportado (ex: "MinhaMusica.mp3" -> "MinhaMusica")
juce::String parseExportFileNameFromText (const juce::String& raw)
{
    auto text = raw.trim();
    if (text.isEmpty())
        return {};

    // Remove prefixos comuns da janela de renderização do FL ("Rendering to ", "Exporting ", "To: ", etc.)
    for (const auto* prefix : { "Rendering to", "Rendering", "Exporting to", "Exporting", "Output file:", "File:" })
        if (text.startsWithIgnoreCase (prefix))
            text = text.substring ((int) strlen (prefix)).trim();

    if (text.containsChar ('\\'))
        text = text.fromLastOccurrenceOf ("\\", false, false).trim();
    if (text.containsChar ('/'))
        text = text.fromLastOccurrenceOf ("/", false, false).trim();

    static const char* const exportExts[] = { ".mp3", ".wav", ".ogg", ".flac", ".mid", ".zip" };
    const auto lower = text.toLowerCase();

    for (const auto* ext : exportExts)
    {
        const int extPos = lower.indexOf (ext);
        if (extPos > 0)
        {
            const int afterExt = extPos + (int) strlen (ext);
            if (afterExt == text.length() || ! juce::CharacterFunctions::isLetterOrDigit (text[afterExt]))
            {
                int startPos = extPos - 1;
                while (startPos > 0)
                {
                    const auto ch = text[startPos - 1];
                    if (ch == '\\' || ch == '/' || ch == ':' || ch == '|' || ch == '"' || ch == '\n' || ch == '\r')
                        break;
                    if (startPos >= 3 && text.substring (startPos - 3, startPos) == " - ")
                        break;
                    --startPos;
                }

                // Retorna o nome sem a extensão (ex: "MinhaMusica.mp3" -> "MinhaMusica")
                const auto stem = text.substring (startPos, extPos).trim();
                if (stem.isNotEmpty() && ! stem.equalsIgnoreCase ("untitled"))
                    return stem;
            }
        }
    }

    return {};
}

struct ExportScanContext
{
    bool found = false;
    HWND renderHwnd = nullptr;
    juce::String progress;
    juce::String fileName;
    std::vector<int> numbers;
};

BOOL CALLBACK scanExportChildren (HWND hwnd, LPARAM param)
{
    if (! IsWindowVisible (hwnd))
        return TRUE;

    auto& ctx = *reinterpret_cast<ExportScanContext*> (param);
    const auto text = readWindowTextFull (hwnd).trim();

    if (text.isEmpty())
        return TRUE;

    if (ctx.fileName.isEmpty())
        ctx.fileName = parseExportFileNameFromText (text);

    if (ctx.progress.isEmpty())
        ctx.progress = parseExportProgressFromText (text);

    if (text.containsOnly ("0123456789"))
    {
        const int val = text.getIntValue();
        if (val >= 0 && val <= 100000)
            ctx.numbers.push_back (val);
    }

    return TRUE;
}

void queryUiaExportDetails (HWND renderHwnd, juce::String& outProgress, juce::String& outFileName)
{
    if (renderHwnd == nullptr)
        return;

    IUIAutomation* uia = nullptr;
    if (FAILED (CoCreateInstance (__uuidof (CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof (IUIAutomation), reinterpret_cast<void**> (&uia))) || uia == nullptr)
        return;

    IUIAutomationElement* root = nullptr;
    if (SUCCEEDED (uia->ElementFromHandle (renderHwnd, &root)) && root != nullptr)
    {
        IUIAutomationCondition* trueCond = nullptr;
        if (SUCCEEDED (uia->CreateTrueCondition (&trueCond)) && trueCond != nullptr)
        {
            IUIAutomationElementArray* elems = nullptr;
            if (SUCCEEDED (root->FindAll (TreeScope_Descendants, trueCond, &elems)) && elems != nullptr)
            {
                int len = 0;
                elems->get_Length (&len);
                std::vector<int> nums;

                for (int i = 0; i < len && i < 150; ++i)
                {
                    IUIAutomationElement* el = nullptr;
                    if (SUCCEEDED (elems->GetElement (i, &el)) && el != nullptr)
                    {
                        BSTR bstr = nullptr;
                        if (SUCCEEDED (el->get_CurrentName (&bstr)) && bstr != nullptr)
                        {
                            const juce::String name (bstr);
                            SysFreeString (bstr);

                            const auto trimmed = name.trim();
                            if (outFileName.isEmpty())
                                outFileName = parseExportFileNameFromText (trimmed);
                            if (outProgress.isEmpty())
                                outProgress = parseExportProgressFromText (trimmed);

                            if (trimmed.isNotEmpty() && trimmed.containsOnly ("0123456789"))
                            {
                                const int v = trimmed.getIntValue();
                                if (v >= 0 && v <= 100000)
                                    nums.push_back (v);
                            }
                        }

                        IUIAutomationValuePattern* valPat = nullptr;
                        if (SUCCEEDED (el->GetCurrentPatternAs (UIA_ValuePatternId, __uuidof (IUIAutomationValuePattern),
                                                                reinterpret_cast<void**> (&valPat))) && valPat != nullptr)
                        {
                            BSTR vstr = nullptr;
                            if (SUCCEEDED (valPat->get_CurrentValue (&vstr)) && vstr != nullptr)
                            {
                                const juce::String valStr (vstr);
                                SysFreeString (vstr);
                                if (outFileName.isEmpty())
                                    outFileName = parseExportFileNameFromText (valStr);
                                if (outProgress.isEmpty())
                                    outProgress = parseExportProgressFromText (valStr);
                            }
                            valPat->Release();
                        }

                        IUIAutomationLegacyIAccessiblePattern* accPat = nullptr;
                        if (SUCCEEDED (el->GetCurrentPatternAs (UIA_LegacyIAccessiblePatternId, __uuidof (IUIAutomationLegacyIAccessiblePattern),
                                                                reinterpret_cast<void**> (&accPat))) && accPat != nullptr)
                        {
                            BSTR astr = nullptr;
                            if (SUCCEEDED (accPat->get_CurrentName (&astr)) && astr != nullptr)
                            {
                                const juce::String accStr (astr);
                                SysFreeString (astr);
                                if (outFileName.isEmpty())
                                    outFileName = parseExportFileNameFromText (accStr);
                                if (outProgress.isEmpty())
                                    outProgress = parseExportProgressFromText (accStr);
                            }
                            BSTR vstr = nullptr;
                            if (SUCCEEDED (accPat->get_CurrentValue (&vstr)) && vstr != nullptr)
                            {
                                const juce::String accVal (vstr);
                                SysFreeString (vstr);
                                if (outFileName.isEmpty())
                                    outFileName = parseExportFileNameFromText (accVal);
                                if (outProgress.isEmpty())
                                    outProgress = parseExportProgressFromText (accVal);
                            }
                            accPat->Release();
                        }

                        // Também lê RangeValuePattern (barra de progresso nativa do Windows/FL: Value e Maximum)
                        if (outProgress.isEmpty())
                        {
                            IUIAutomationRangeValuePattern* rangePat = nullptr;
                            if (SUCCEEDED (el->GetCurrentPatternAs (UIA_RangeValuePatternId, __uuidof (IUIAutomationRangeValuePattern),
                                                                    reinterpret_cast<void**> (&rangePat))) && rangePat != nullptr)
                            {
                                double curVal = 0.0, maxVal = 0.0;
                                if (SUCCEEDED (rangePat->get_CurrentValue (&curVal)) && SUCCEEDED (rangePat->get_CurrentMaximum (&maxVal)))
                                {
                                    const int c = juce::roundToInt (curVal);
                                    const int m = juce::roundToInt (maxVal);
                                    if (m > 1 && c >= 0 && c <= m)
                                        outProgress = juce::String (c) + " - " + juce::String (m);
                                }
                                rangePat->Release();
                            }
                        }

                        el->Release();
                    }
                }

                if (outProgress.isEmpty() && nums.size() >= 2)
                {
                    for (size_t i = 0; i + 1 < nums.size(); ++i)
                    {
                        if (nums[i + 1] > 1 && nums[i] <= nums[i + 1])
                        {
                            outProgress = juce::String (nums[i]) + " - " + juce::String (nums[i + 1]);
                            break;
                        }
                    }
                }

                elems->Release();
            }
            trueCond->Release();
        }
        root->Release();
    }

    uia->Release();
}

BOOL CALLBACK findExportWindow (HWND window, LPARAM param)
{
    DWORD pid = 0;
    GetWindowThreadProcessId (window, &pid);
    if (pid != GetCurrentProcessId() || ! IsWindowVisible (window))
        return TRUE;

    wchar_t cls[128] = {};
    GetClassNameW (window, cls, 128);
    const juce::String className (cls);

    // Ignora a própria janela principal (TFruityLoopsMainForm), que pode ter o nome do projeto
    // contendo a palavra "Export" ou "Render" no título!
    if (className == "TFruityLoopsMainForm")
        return TRUE;

    const auto text = readWindowTextFull (window);

    // No FL Studio, a janela de exportação/renderização é uma caixa de diálogo própria (ex: TWaveRenderForm / TRenderForm)
    // ou janela cujo título contém "Rendering" / "Exporting" / "Export project"
    const bool isRenderClass = className.containsIgnoreCase ("Render") || className.containsIgnoreCase ("Export");
    const bool isRenderTitle = text.containsIgnoreCase ("Rendering")
                            || text.containsIgnoreCase ("Exporting")
                            || text.startsWithIgnoreCase ("Render")
                            || text.startsWithIgnoreCase ("Export");

    if (isRenderClass || isRenderTitle)
    {
        auto& ctx = *reinterpret_cast<ExportScanContext*> (param);
        ctx.found = true;
        ctx.renderHwnd = window;
        ctx.progress = parseExportProgressFromText (text);
        ctx.fileName = parseExportFileNameFromText (text);
        return FALSE;
    }

    return TRUE;
}

struct ExportStatus
{
    bool exporting = false;
    juce::String progress; // ex: "108 - 161"
    juce::String fileName; // ex: "MinhaMusica"
};

ExportStatus checkExportStatus()
{
    ExportScanContext ctx;
    EnumWindows (findExportWindow, reinterpret_cast<LPARAM> (&ctx));
    if (! ctx.found)
        return {};

    if ((ctx.progress.isEmpty() || ctx.fileName.isEmpty()) && ctx.renderHwnd != nullptr)
    {
        EnumChildWindows (ctx.renderHwnd, scanExportChildren, reinterpret_cast<LPARAM> (&ctx));
        if (ctx.progress.isEmpty() && ctx.numbers.size() >= 2)
        {
            for (size_t i = 0; i + 1 < ctx.numbers.size(); ++i)
            {
                if (ctx.numbers[i + 1] > 1 && ctx.numbers[i] <= ctx.numbers[i + 1])
                {
                    ctx.progress = juce::String (ctx.numbers[i]) + " - " + juce::String (ctx.numbers[i + 1]);
                    break;
                }
            }
        }
    }

    if ((ctx.progress.isEmpty() || ctx.fileName.isEmpty()) && ctx.renderHwnd != nullptr)
        queryUiaExportDetails (ctx.renderHwnd, ctx.progress, ctx.fileName);

    return { true, ctx.progress, ctx.fileName };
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

    // O áudio passa direto; lemos BPM, reprodução, gravação e indícios de Song vs Pattern.
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override
    {
        if (auto* head = getPlayHead())
            if (auto position = head->getPosition())
            {
                const bool isPlay = position->getIsPlaying();
                playing = isPlay;
                recording = position->getIsRecording();
                if (auto tempo = position->getBpm())
                    bpm = *tempo;

                // No FL Studio: em modo Pattern, o loop costuma ficar ativo (1-4 compassos curtos)
                // ou a posição em compassos reinicia dentro do tamanho da pattern; em Song mode,
                // a timeline avança continuamente sem loop de pattern curto.
                nonRealtimeRender = isNonRealtime();
                if (auto ppq = position->getPpqPosition())
                    lastPpq = *ppq;

                if (isPlay)
                {

                    bool hasShortLoop = false;
                    if (position->getIsLooping())
                    {
                        if (auto loopPts = position->getLoopPoints())
                        {
                            const double span = loopPts->ppqEnd - loopPts->ppqStart;
                            if (span > 0.0 && span <= 64.0) // até 16 compassos em loop = Pattern
                                hasShortLoop = true;
                        }
                    }
                    isLoopingShort = hasShortLoop;
                }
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
        if (current == modeRendering)
        {
            const juce::ScopedLock lock (mutex);
            if (currentExportProgress.isNotEmpty())
                return tr (lang::rendering) + " - " + currentExportProgress;
            return tr (lang::rendering);
        }
        if (current == modeRecording)
            return tr (lang::recording);
        if (current == modeSettings)
            return tr (lang::inSettings);
        if (current == modePlugin)
        {
            const juce::ScopedLock lock (mutex);
            return tr (lang::usingPlugin) + " " + currentPlugin;
        }
        if (current == modeBrowser)
        {
            const juce::ScopedLock lock (mutex);
            if (currentBrowserFile.isNotEmpty())
                return tr (lang::inBrowser) + " - " + currentBrowserFile;
            return tr (lang::inBrowser);
        }
        if (current == modePianoRoll)
            return tr (lang::pianoRoll);
        if (current == modeChannelRack)
            return tr (lang::channelRack);
        if (current == modeListeningPattern)
            return tr (lang::listeningPattern);
        if (current == modeListeningSong)
            return tr (lang::listeningSong);
        if (current == modeMixing)
            return tr (lang::mixing);

        return tr (lang::producing);
    }

    juce::String getCurrentPlugin() const { const juce::ScopedLock lock (mutex); return currentPlugin; }

    juce::String getFileText() const
    {
        const int key = fileKey;
        const juce::ScopedLock lock (mutex);
        return key == lang::readingFile ? tr (key) + " " + fileName : tr (key);
    }

    juce::String getPanel() const { const juce::ScopedLock lock (mutex); return panel; }
    juce::int64 getTotal() const    { return fileSeconds >= 0 ? fileSeconds.load() : totalSeconds.load(); }

    std::atomic<bool> privateMode { false };

    void setFlpFile (const juce::String& path)
    {
        const juce::ScopedLock lock (mutex);
        flpPath = path;
    }

    void chooseFile (const juce::String& path)
    {
        const juce::ScopedLock lock (mutex);
        flpPath = path;
        chosenByUser = true;
        bindPending = true;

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

    void saveOptions()
    {
        juce::XmlElement xml ("Opcoes");
        xml.setAttribute ("shown", shown.load());
        xml.setAttribute ("folders", folders.joinIntoString ("\n"));
        xml.setAttribute ("language", language.load());
        optionsFile().getParentDirectory().createDirectory();
        xml.writeTo (optionsFile());
    }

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

    void refreshStats (const juce::String& projectName)
    {
        auto path = getFlpPath();
        int message = lang::noFile;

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
                            totalProjectBars = result.totalBars;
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

    void updateProject()
    {
        const auto search = flMainWindow();
        const auto title = search.main.empty() ? search.fallback : search.main;
        projectName = juce::String (core::projectFromTitle (title).c_str());
        flVersion = juce::String (core::versionFromTitle (title).c_str());
        {
            const juce::ScopedLock lock (mutex);
            windowTitle = juce::String (title.c_str());
            cachedMainHwnd = search.mainHwnd;
        }
        refreshStats (projectName);
    }

    juce::String buildActivity()
    {
        juce::String name (projectName);
        if (name.isEmpty() && mode == modeRendering)
        {
            const juce::ScopedLock lock (mutex);
            if (currentExportFileName.isNotEmpty())
                name = currentExportFileName;
        }

        const auto author = stats.valid && isShown (itemAuthor) ? fromFlp (stats.author) : juce::String();

        if (author.isNotEmpty() && name.isNotEmpty())
        {
            const auto projectTitle = fromFlp (stats.title);
            name = (projectTitle.isNotEmpty() ? projectTitle : name + ".flp") + ", [" + author + "]";
        }

        if (privateMode)         name = tr (lang::secretProject);
        else if (name.isEmpty()) name = tr (lang::unnamedProject);

        juce::StringArray parts, statPages;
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

        for (int i = 0; i < parts.size(); i += 3)
        {
            auto line = parts[i];
            for (int j = i + 1; j < juce::jmin (i + 3, parts.size()); ++j)
                line << " | " << parts[j];
            statPages.add (line);
        }

        add (statPages, itemTime, duration (getTotal()));
        if (stats.valid && stats.createdDays > 0)
            add (statPages, itemCreated, U (lang::date (language, flp::formatDate (stats.createdDays)).c_str()));
        if (isShown (itemVersion))
            statPages.add (flVersion + " " + flBuild());

        juce::StringArray timeline;
        const auto statusText = getActivityText();
        if (statPages.isEmpty())
        {
            if (isShown (itemStatus))
                timeline.add (statusText);
        }
        else
        {
            for (int i = 0; i < statPages.size(); ++i)
            {
                if (isShown (itemStatus))
                    timeline.add (statusText);
                timeline.add (statPages[i]);
            }
        }

        const auto nowSec = juce::Time::currentTimeMillis() / 1000;
        auto info = timeline.isEmpty() ? juce::String()
                                       : timeline[static_cast<int> ((nowSec / 8) % timeline.size())];

        const int currentMode = mode;
        const bool isActiveActivity = currentMode != modeProducing;

        if (isActiveActivity && isShown (itemStatus))
            info = statusText;

        auto* times = new juce::DynamicObject();
        times->setProperty ("start", processStartTime());

        auto* assets = new juce::DynamicObject();
        assets->setProperty ("large_image", "fl");
        assets->setProperty ("large_text", "FL Studio");

        const auto cleanDetails = sanitizeDiscordText (name).paddedRight (' ', 2).substring (0, 127);
        const auto cleanState = sanitizeDiscordText (info).substring (0, 127);

        auto* activity = new juce::DynamicObject();
        activity->setProperty ("details", cleanDetails);
        if (cleanState.isNotEmpty())
            activity->setProperty ("state", cleanState);
        activity->setProperty ("timestamps", juce::var (times));
        activity->setProperty ("assets", juce::var (assets));

        return juce::JSON::toString (juce::var (activity), true);
    }

    void updateMode (juce::int64 elapsedMs)
    {
        const auto now = juce::Time::currentTimeMillis();

        const auto foreground = foregroundInfo();
        const bool focused = foreground.ours;
        auto expStatus = checkExportStatus();
        if (! expStatus.exporting && nonRealtimeRender.load())
            expStatus.exporting = true;
        const bool exporting = expStatus.exporting;

        if (exporting && expStatus.progress.isEmpty())
        {
            // 1. Tenta pelo hook da barra de progresso da Taskbar do Windows (ITaskbarList3)
            expStatus.progress = process_hooks::recentTaskbarProgress (now);

            // 2. Fallback: calcula compasso atual vs total de compassos do .flp via render offline
            if (expStatus.progress.isEmpty())
            {
                const int totBars = totalProjectBars.load();
                const double curPpq = lastPpq.load();
                if (totBars > 0 && curPpq > 0.0)
                {
                    const int curBar = juce::jlimit (1, totBars, (int) (curPpq / 4.0) + 1);
                    expStatus.progress = juce::String (curBar) + " - " + juce::String (totBars);
                }
            }
        }

        LASTINPUTINFO input { sizeof (LASTINPUTINFO), 0 };
        GetLastInputInfo (&input);
        const auto idleMs = static_cast<juce::int64> (GetTickCount() - input.dwTime);

        if (playing || recording || exporting)
            lastActive = now;
        else if (focused)
            lastActive = juce::jmax (lastActive, now - idleMs);

        const auto awayMs = now - lastActive;
        const auto hoveredInfo = focused ? panelUnderMouseInfo() : WindowCandidate {};
        const auto hovered = hoveredInfo.className;

        HWND mainHwnd = nullptr;
        {
            const juce::ScopedLock lock (mutex);
            mainHwnd = cachedMainHwnd;
        }

        // Identifica diretamente qual janela/painel está em foco ou sob o cursor do usuário neste instante
        auto classifyTarget = [&] (const juce::String& cls, const juce::String& ttl, juce::String& outPlugin) -> int
        {
            if (isSettingsWindow (cls, ttl))
                return modeSettings;

            if (cls == "TPianoRollForm" || cls == "TPianoRoll" || ttl.startsWithIgnoreCase ("Piano roll"))
                return modePianoRoll;

            if (cls == "TStepSeqForm" || cls == "TChannelsForm" || ttl.equalsIgnoreCase ("Channel rack"))
                return modeChannelRack;

            if (cls == "TBrowserForm" || cls == "TSampleBrowserForm" || ttl.startsWithIgnoreCase ("Browser"))
                return modeBrowser;

            if (cls == "TFXForm" || ttl.startsWithIgnoreCase ("Mixer"))
                return modeMixing;

            if (cls == "TPlaylistForm" || ttl.startsWithIgnoreCase ("Playlist"))
                return modeProducing;

            if (ttl.isNotEmpty() && ! isFlSystemWindow (cls, ttl))
            {
                const auto candidate = cleanPluginTitle (ttl);
                if (candidate.isNotEmpty() && ! isSelfPluginTitle (candidate))
                {
                    outPlugin = candidate;
                    return modePlugin;
                }
            }

            return -1; // Indeterminado (ex: barra de ferramentas ou janela principal neutra)
        };

        int directTargetMode = -1;
        juce::String directPlugin;

        if (focused)
        {
            // 1. Primeiro olha para a janela/painel que está focado no topo (activeForm / foreground)
            if (foreground.type != "TFruityLoopsMainForm")
                directTargetMode = classifyTarget (foreground.type, foreground.title, directPlugin);

            // 2. Se o foco está na janela principal (painéis docked do FL), olha para o painel onde o mouse está mexendo
            if (directTargetMode == -1 && hoveredInfo.hwnd != nullptr && hoveredInfo.className != "TFruityLoopsMainForm")
                directTargetMode = classifyTarget (hoveredInfo.className, hoveredInfo.title, directPlugin);
        }

        // Atualiza rastreamento do Browser se estiver nele ou acabamos de sair dele sem entrar em outro painel
        const bool inBrowser = (directTargetMode == modeBrowser);
        juce::String detectedBrowserFile;
        if (inBrowser || (directTargetMode == -1 && focused && (now - lastBrowserSeenMs) < 4000))
        {
            HWND browserHwnd = (hovered == "TBrowserForm" || hovered == "TSampleBrowserForm")
                                 ? hoveredInfo.hwnd
                                 : ((foreground.type == "TBrowserForm" || foreground.type == "TSampleBrowserForm")
                                      ? foreground.activeFormHwnd
                                      : nullptr);
            detectedBrowserFile = detectBrowserFile (mainHwnd,
                                                     browserHwnd,
                                                     hoveredInfo.title.isNotEmpty() ? hoveredInfo.title : foreground.title);
        }

        // Song vs Pattern quando está tocando (playing)
        const double currentPpq = lastPpq.load();
        if (playing)
        {
            if (isLoopingShort.load() || (prevPpq > 0.0 && currentPpq < prevPpq && prevPpq <= 64.0))
                detectedPatternPlay = true;
            else if (currentPpq > 64.0 || directTargetMode == modeProducing || directTargetMode == modeMixing)
                detectedPatternPlay = false;
        }
        else
        {
            detectedPatternPlay = false;
        }
        prevPpq = currentPpq;

        // Se o usuário mudou explicitamente para outro painel/janela, limpa o hold anterior na hora!
        if (directTargetMode != -1 && directTargetMode != lastDirectMode)
        {
            lastPluginSeenMs = 0;
            heldPluginName.clear();
            lastBrowserSeenMs = 0;
            heldBrowserFile.clear();
            lastPianoRollSeenMs = 0;
            lastChannelRackSeenMs = 0;
            lastPlayingSeenMs = 0;
        }
        if (directTargetMode != -1)
            lastDirectMode = directTargetMode;

        // Atualiza timestamps apenas do que está ativo agora
        if (directTargetMode == modePlugin && directPlugin.isNotEmpty())
        {
            heldPluginName = directPlugin;
            lastPluginSeenMs = now;
        }
        else if (directTargetMode == modeBrowser)
        {
            lastBrowserSeenMs = now;
            if (detectedBrowserFile.isNotEmpty())
                heldBrowserFile = detectedBrowserFile;
        }
        else if (directTargetMode == modePianoRoll)
        {
            lastPianoRollSeenMs = now;
        }
        else if (directTargetMode == modeChannelRack)
        {
            lastChannelRackSeenMs = now;
        }

        if (playing)
        {
            lastPlayingSeenMs = now;
            heldIsPattern = detectedPatternPlay || directTargetMode == modeChannelRack || directTargetMode == modePianoRoll;
        }

        // Hold curto (4s) usado APENAS quando o cursor/foco passa momentaneamente pela barra superior neutra (directTargetMode == -1)
        constexpr juce::int64 briefHoldMs = 4000;
        const bool neutralArea = (directTargetMode == -1);
        const bool holdPlugin      = neutralArea && (now - lastPluginSeenMs) < briefHoldMs && heldPluginName.isNotEmpty();
        const bool holdBrowser     = neutralArea && (now - lastBrowserSeenMs) < briefHoldMs;
        const bool holdPianoRoll   = neutralArea && (now - lastPianoRollSeenMs) < briefHoldMs;
        const bool holdChannelRack = neutralArea && (now - lastChannelRackSeenMs) < briefHoldMs;
        const bool holdPlaying     = (now - lastPlayingSeenMs) < 2500;

        awaySeconds = awayMs / 1000;

        int nextMode = modeProducing;
        juce::String activePlugin;
        juce::String activeBrowserFile;

        if (exporting)
        {
            nextMode = modeRendering;
        }
        else if (recording)
        {
            nextMode = modeRecording;
        }
        else if (awayMs >= awayAfterMs)
        {
            nextMode = modeAway;
        }
        else if (directTargetMode == modeSettings)
        {
            nextMode = modeSettings;
        }
        else if (directTargetMode == modePlugin || holdPlugin)
        {
            nextMode = modePlugin;
            activePlugin = directPlugin.isNotEmpty() ? directPlugin : heldPluginName;
        }
        else if (directTargetMode == modeBrowser || holdBrowser)
        {
            nextMode = modeBrowser;
            activeBrowserFile = detectedBrowserFile.isNotEmpty() ? detectedBrowserFile : heldBrowserFile;
        }
        else if (directTargetMode == modePianoRoll || holdPianoRoll)
        {
            nextMode = modePianoRoll;
        }
        else if (directTargetMode == modeChannelRack || holdChannelRack)
        {
            nextMode = modeChannelRack;
        }
        else if (directTargetMode == modeMixing)
        {
            nextMode = modeMixing;
        }
        else if (directTargetMode == modeProducing && ! playing)
        {
            nextMode = modeProducing;
        }
        else if (playing || holdPlaying)
        {
            const bool isPat = playing ? (detectedPatternPlay || directTargetMode == modeChannelRack || directTargetMode == modePianoRoll) : heldIsPattern;
            nextMode = isPat ? modeListeningPattern : modeListeningSong;
        }

        mode = nextMode;

        if (mode != modeAway && (focused || playing || exporting))
            pendingMs += elapsedMs;

        totalSeconds += pendingMs / 1000;
        pendingMs %= 1000;

        const juce::ScopedLock lock (mutex);
        if (hovered.isNotEmpty())
            panel = hovered;
        currentPlugin = activePlugin;
        currentBrowserFile = activeBrowserFile;
        currentExportProgress = expStatus.progress;
        if (expStatus.exporting)
        {
            if (expStatus.fileName.isNotEmpty())
                currentExportFileName = expStatus.fileName;
        }
        else
        {
            currentExportFileName.clear();
        }
    }

    void run() override
    {
        CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED);
        process_hooks::install();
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
                continue;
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

            const juce::uint32 minInterval = (mode == modeRendering) ? 1500 : 5000;
            if (activity != lastSent && (lastSent.isEmpty() || now - lastSendTime >= minInterval))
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
        process_hooks::uninstall();
        CoUninitialize();
    }

    juce::CriticalSection mutex;
    HWND cachedMainHwnd = nullptr;
    juce::String clientId, flpPath, fileName, panel;
    juce::String currentPlugin, heldPluginName;
    juce::String currentBrowserFile, heldBrowserFile;
    juce::String currentExportProgress, currentExportFileName;
    std::atomic<int> language { 0 }, connection { lang::connecting }, fileKey { lang::noFile },
                     mode { modeProducing };
    std::atomic<juce::int64> awaySeconds { 0 };
    juce::int64 lastActive = 0, pendingMs = 0;
    juce::int64 lastPluginSeenMs = 0, lastBrowserSeenMs = 0, lastPianoRollSeenMs = 0,
                lastChannelRackSeenMs = 0, lastPlayingSeenMs = 0;
    int lastDirectMode = -1;
    bool detectedPatternPlay = false, heldIsPattern = false;
    double prevPpq = 0.0;
    juce::String loadedPath, searchedName;
    juce::uint32 searchedAt = 0;
    juce::String matchKey, boundName, windowTitle;
    bool chosenByUser = false, bindPending = false;
    bool matchResult = false;
    juce::int64 countedAtLoad = 0;
    juce::int64 loadedTime = 0;
    flp::Stats stats;
    std::atomic<juce::int64> totalSeconds { 0 };
    std::atomic<double> bpm { 120.0 };
    std::atomic<double> lastPpq { 0.0 };
    std::atomic<bool> playing { false };
    std::atomic<bool> recording { false };
    std::atomic<bool> nonRealtimeRender { false };
    std::atomic<bool> isLoopingShort { false };
    std::atomic<int> totalProjectBars { 0 };
    std::atomic<int> shown { (1 << itemCount) - 1 };
    juce::StringArray folders;
    juce::String projectName, flVersion;
    std::atomic<juce::int64> fileSeconds { -1 };
};

#include "Editor.h"

juce::AudioProcessorEditor* PresenceProcessor::createEditor() { return new PresenceEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PresenceProcessor(); }
