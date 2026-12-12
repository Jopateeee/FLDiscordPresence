# FL Discord Presence

A VST3 plugin that shows your FL Studio project on Discord (Rich Presence):
project name, time worked, BPM and other stats — read straight from the `.flp`.

![Status](https://img.shields.io/badge/platform-Windows-blue)
![License](https://img.shields.io/badge/license-MIT-green)

## Installation

**Easy way:** download the `.exe` installer from the [Releases page](../../releases)
of this repository and run it as administrator.

**Building it yourself:** see [LEIA-ME.md](LEIA-ME.md) (in Portuguese).

## Features

- Project name (with author, if filled in), BPM, total time, channels,
  patterns, plugins, notes, clips and tracks — read from the `.flp`, even inside a `.zip`.
- Status: Producing, Listening, Mixing or AFK.
- Private mode, to hide the project name.
- 5 languages: English (default), Portuguese, Spanish, Russian and Japanese.
- Automatic search for the project file, with a manual fallback.

## How it works

FL Studio doesn't hand this information to a VST plugin directly. The plugin
reads the FL window title and the contents of the `.flp` itself (an
undocumented format; see `src/Flp.h`).

To show anything on Discord, the plugin needs a **Discord Application ID**
(it's free and only takes a minute):

1. Go to the [Discord Developer Portal](https://discord.com/developers/applications)
   and sign in with your Discord account.
2. Click **New Application**, name it (e.g. "FL Studio"), accept the terms
   and click **Create**. This name is what shows up on your profile.
3. On the **General Information** page, find **Application ID** and click
   **Copy**.
4. *(Optional)* Under **Rich Presence > Art Assets**, upload an image and
   name it `fl` — it'll be used as the large icon.
5. Open the plugin in FL Studio, paste the ID into the **Discord ID** tab and
   click **Save ID**.
6. Make sure activity sharing is turned on in your Discord privacy settings.

You only need the Application ID — never a bot token or client secret.

## License

MIT — see [LICENSE](LICENSE).
