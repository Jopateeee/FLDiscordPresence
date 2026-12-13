# FL Discord Presence

A 64-bit VST3 plugin for Windows that displays your live FL Studio activity on Discord Rich Presence — including project stats, real-time Browser sample previews, and live export progress.

![Platform](https://img.shields.io/badge/platform-Windows%20x64-blue)
![Format](https://img.shields.io/badge/format-VST3-purple)
![License](https://img.shields.io/badge/license-MIT-green)

<!-- Optional: add a screenshot of your Discord profile & plugin UI here -->
<!-- ![Preview](assets/preview.png) -->

## Features

- **Project Stats:** Project name (with author, if set), BPM, time worked, channels, patterns, plugins, notes, clips, and tracks — parsed directly from the `.flp` (including `.zip` project packages).
- **Live Activity Status:** Automatically detects **Producing**, **Listening**, **Mixing**, **Exporting** (with real-time `%` or bar progress), and **AFK**.
- **Real-Time Browser Detection:** Displays the exact sample or preset name and extension when previewing files in the FL Studio Browser, even if file extensions are hidden in Windows or FL Studio.
- **Privacy & Localization:** Built-in **Private Mode** to hide project names, plus support for **5 languages** (English, Portuguese, Spanish, Russian, and Japanese).
- **Smart Project Detection:** Automatically locates the active `.flp` file, with a manual browse fallback.

## Installation & Usage

1. Download the latest `.exe` installer from the [Releases page](../../releases) and run it as administrator.
2. Open FL Studio, scan for new plugins if needed, and load **FL Discord Presence** onto any Mixer insert (such as the **Master** track) in your project or default template.

> **Building from source:** See [LEIA-ME.md](LEIA-ME.md) (in Portuguese).

## Discord Setup

To display status updates on your profile, the plugin needs a free **Discord Application ID**:

1. Go to the [Discord Developer Portal](https://discord.com/developers/applications) and sign in.
2. Click **New Application**, give it a name (e.g., `FL Studio`), accept the terms, and click **Create**.
3. On the **General Information** page, copy your **Application ID**.
4. *(Optional)* Under **Rich Presence > Art Assets**, upload an image named `fl` to use as the main icon.
5. Open the plugin UI in FL Studio, paste the ID into the **Discord ID** tab, and click **Save ID**.
6. Ensure **Activity Privacy** is enabled in your Discord user settings.

> Only the **Application ID** is required — never share or enter a bot token or client secret.

## How It Works

FL Studio does not expose project metadata or UI states through standard VST3 parameters. Under the hood, the plugin combines window-title tracking, a custom `.flp` binary parser (`src/Flp.h`), and lightweight in-process hooks (`CreateFileW` on `FLEngine_x64.dll` and Windows `ITaskbarList3`) to read browser file previews and render progress in real time.

## License

MIT — see [LICENSE](LICENSE).
