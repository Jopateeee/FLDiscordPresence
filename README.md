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

## License

MIT — see [LICENSE](LICENSE).
