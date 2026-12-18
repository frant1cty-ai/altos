# Third-party material

AltOS is MIT licensed (see [LICENSE](LICENSE)). These files come from other projects and keep their own licenses:

| Files | From | License |
| --- | --- | --- |
| `os/fonts/*.otf` | [Inter](https://github.com/rsms/inter), Copyright 2016-2023 The Inter Project Authors | SIL Open Font License 1.1, see [os/fonts/OFL.txt](os/fonts/OFL.txt) |
| `os/photo/stb_image.h` | [stb_image](https://github.com/nothings/stb) by Sean Barrett | Public domain or MIT, your choice (see the end of the file) |
| `os/icons/music.svg` (and its bitmap in `os/altos-icons.h`) | Adapted from [Feather](https://github.com/feathericons/feather), Copyright (c) 2013-2023 Cole Bemis | MIT |
| `os/youtube-tui-main.yml` | Configuration for [youtube-tui](https://github.com/Siriusmart/youtube-tui), based on its default settings | GPL-3.0 |

Other software AltOS installs on the phone (Alpine Linux packages, ncspot, youtube-tui, mpv, Claude Code) is downloaded or
built at install time and is not part of this repository. Map tiles are © OpenStreetMap contributors (ODbL), and the app
shows that credit. No phone firmware, partition backups or keys are in this repository: the tools read them from your own
phone into ignored folders (see `.gitignore`).
