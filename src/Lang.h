// Todos os textos, em UTF-8. Ordem das colunas: inglês, português, espanhol, russo, japonês.
#pragma once
#include <cstdint>
#include <string>

namespace lang
{
constexpr int count = 5;
const char* const names[count] = { "English", "Português", "Español", "Русский", "日本語" };

enum Key
{
    // itens do Discord (mesma ordem do enum Item do plugin)
    bpm, status, projectTime, created, channels, patterns, plugins, notes, clips, tracks, version, author,
    // status de atividade
    producing, listening, mixing, afk,
    secretProject, unnamedProject,
    // tela
    tabId, tabShow, tabStatus, idHelp, openPortal, showId, hideId, saveId, privateMode, showOnDiscord,
    chooseFile, chooseTitle, activityNow, flWindow, activePanel,
    // mensagens
    needId, noDiscord, connecting, refused, published, otherCopy, noFile, readingFile, readError,
    keyCount
};

const char* const table[keyCount][count] = {
    { "BPM", "BPM", "BPM", "BPM", "BPM" },
    { "Status", "Status", "Estado", "Статус", "ステータス" },
    { "Project time", "Tempo no projeto", "Tiempo en el proyecto", "Время в проекте", "作業時間" },
    { "Created on", "Criado em", "Creado el", "Создан", "作成日" },
    { "Channels", "Canais", "Canales", "Каналы", "チャンネル" },
    { "Patterns", "Patterns", "Patrones", "Паттерны", "パターン" },
    { "Plugins", "Plugins", "Plugins", "Плагины", "プラグイン" },
    { "Notes", "Notas", "Notas", "Ноты", "ノート" },
    { "Clips", "Clips", "Clips", "Клипы", "クリップ" },
    { "Playlist tracks", "Faixas na playlist", "Pistas en la playlist", "Дорожки плейлиста", "プレイリストトラック" },
    { "FL version", "Versão do FL", "Versión de FL", "Версия FL", "FLのバージョン" },
    { "Author in name", "Autor no nome", "Autor en el nombre", "Автор в названии", "名前に作者を表示" },

    { "Producing", "Produzindo", "Produciendo", "Пишет музыку", "制作中" },
    { "Listening", "Ouvindo o projeto", "Escuchando", "Прослушивание", "再生中" },
    { "Mixing", "Mixando", "Mezclando", "Сведение", "ミキシング中" },
    { "AFK for", "AFK há", "AFK desde hace", "Отошёл:", "離席中" },
    { "Secret project", "Projeto secreto", "Proyecto secreto", "Секретный проект", "秘密のプロジェクト" },
    { "Untitled project", "Projeto sem nome", "Proyecto sin nombre", "Проект без названия", "無題のプロジェクト" },

    { "Discord ID", "ID do Discord", "ID de Discord", "Discord ID", "Discord ID" },
    { "Display", "Exibição", "Mostrar", "Показ", "表示" },
    { "Status", "Status", "Estado", "Статус", "状態" },
    { "Create an application on the Discord Developer Portal, copy its Application ID and paste it below.",
      "Crie um aplicativo no Portal de Desenvolvedores do Discord, copie o Application ID e cole abaixo.",
      "Crea una aplicación en el Portal de Desarrolladores de Discord, copia el Application ID y pégalo abajo.",
      "Создайте приложение на портале разработчиков Discord, скопируйте Application ID и вставьте ниже.",
      "Discord Developer Portalでアプリを作成し、Application IDをコピーして下に貼り付けてください。" },
    { "Open Developer Portal", "Abrir o portal", "Abrir el portal", "Открыть портал", "ポータルを開く" },
    { "Show", "Mostrar", "Mostrar", "Показать", "表示" },
    { "Hide", "Ocultar", "Ocultar", "Скрыть", "隠す" },
    { "Save ID", "Salvar ID", "Guardar ID", "Сохранить ID", "IDを保存" },
    { "Private mode (hide project name)", "Modo privado (esconder o nome)", "Modo privado (ocultar el nombre)",
      "Приватный режим (скрыть название)", "プライベートモード（名前を隠す）" },
    { "Show on Discord:", "Mostrar no Discord:", "Mostrar en Discord:", "Показывать в Discord:", "Discordに表示:" },
    { "Choose file", "Escolher arquivo", "Elegir archivo", "Выбрать файл", "ファイルを選択" },
    { "Choose this project's .flp or .zip", "Escolha o .flp ou .zip deste projeto",
      "Elige el .flp o .zip de este proyecto", "Выберите .flp или .zip этого проекта",
      "このプロジェクトの.flpか.zipを選択" },
    { "Activity now", "Atividade agora", "Actividad ahora", "Сейчас", "現在の状態" },
    { "FL window", "Janela do FL", "Ventana de FL", "Окно FL", "FLのウィンドウ" },
    { "Panel under mouse", "Painel sob o mouse", "Panel bajo el ratón", "Панель под мышью", "マウス下のパネル" },

    { "Add your Discord ID in the first tab", "Coloque seu ID na primeira aba", "Añade tu ID en la primera pestaña",
      "Укажите ID на первой вкладке", "最初のタブでIDを入力してください" },
    { "Discord not found (is the app open?)", "Discord não encontrado (o app está aberto?)",
      "Discord no encontrado (¿está abierta la app?)", "Discord не найден (приложение открыто?)",
      "Discordが見つかりません（アプリは起動中ですか？）" },
    { "Connecting...", "Conectando...", "Conectando...", "Подключение...", "接続中..." },
    { "Discord refused (check the ID)", "O Discord recusou (confira o ID)", "Discord rechazó (revisa el ID)",
      "Discord отклонил (проверьте ID)", "Discordに拒否されました（IDを確認）" },
    { "Published on Discord", "Publicado no Discord", "Publicado en Discord", "Опубликовано в Discord",
      "Discordに公開中" },
    { "Another copy of the plugin is active", "Outra cópia do plugin está ativa", "Hay otra copia del plugin activa",
      "Активна другая копия плагина", "別のプラグインが動作中です" },
    { "Project file not found", "Arquivo do projeto não encontrado", "Archivo del proyecto no encontrado",
      "Файл проекта не найден", "プロジェクトファイルが見つかりません" },
    { "Reading", "Dados de", "Datos de", "Данные из", "読み込み元" },
    { "Could not read the file", "Não consegui ler o arquivo", "No se pudo leer el archivo",
      "Не удалось прочитать файл", "ファイルを読み込めません" }
};

inline const char* text (int language, int key)
{
    return table[key][language >= 0 && language < count ? language : 0];
}

inline std::string duration (int language, int64_t seconds)
{
    const auto total = seconds / 60;
    const auto hours = std::to_string (total / 60), minutes = std::to_string (total % 60);

    if (language == 3)
        return (total >= 60 ? hours + " ч " : std::string()) + minutes + " мин";
    if (language == 4)
        return (total >= 60 ? hours + "時間" : std::string()) + minutes + "分";
    if (total < 60)
        return minutes + " min";

    return hours + "h" + (total % 60 < 10 ? "0" : "") + minutes;
}

// Recebe "dd/mm/aaaa" e ajusta a ordem ao idioma.
inline std::string date (int language, const std::string& dmy)
{
    if (dmy.size() != 10)
        return dmy;

    const auto d = dmy.substr (0, 2), m = dmy.substr (3, 2), y = dmy.substr (6);

    if (language == 0)
        return m + "/" + d + "/" + y;
    if (language == 4)
        return y + "/" + m + "/" + d;

    return dmy;
}
}
