# Bundled JetBrains Mono fonts

Desktop Monitor v2 includes unmodified JetBrains Mono Regular and Bold TrueType
fonts so its interface does not depend on a system font installation. The fonts
are loaded for this application only.

Copyright 2020 The JetBrains Mono Project Authors
(https://github.com/JetBrains/JetBrainsMono).

These font files are licensed under the **SIL Open Font License, Version 1.1**.
The complete, unchanged upstream notice and license is retained in
[`qml/fonts/OFL.txt`](../qml/fonts/OFL.txt). The font license is independent of
the application's source-code license. No JetBrains build scripts or source
code are included.

The authoritative source is the official
[JetBrains Mono repository](https://github.com/JetBrains/JetBrainsMono), pinned
to [release v2.304](https://github.com/JetBrains/JetBrainsMono/releases/tag/v2.304),
commit
[`cd5227bd1f61dff3bbd6c814ceaf7ffd95e947d9`](https://github.com/JetBrains/JetBrainsMono/commit/cd5227bd1f61dff3bbd6c814ceaf7ffd95e947d9).
Files were retrieved directly from that commit on 2026-12-16:

| Local file | Pinned upstream source | SHA-256 |
| --- | --- | --- |
| `qml/fonts/JetBrainsMono-Regular.ttf` | [Regular TTF](https://raw.githubusercontent.com/JetBrains/JetBrainsMono/cd5227bd1f61dff3bbd6c814ceaf7ffd95e947d9/fonts/ttf/JetBrainsMono-Regular.ttf) | `a0bf60ef0f83c5ed4d7a75d45838548b1f6873372dfac88f71804491898d138f` |
| `qml/fonts/JetBrainsMono-Bold.ttf` | [Bold TTF](https://raw.githubusercontent.com/JetBrains/JetBrainsMono/cd5227bd1f61dff3bbd6c814ceaf7ffd95e947d9/fonts/ttf/JetBrainsMono-Bold.ttf) | `5590990c82e097397517f275f430af4546e1c45cff408bde4255dad142479dcb` |
| `qml/fonts/OFL.txt` | [Copyright and full license](https://raw.githubusercontent.com/JetBrains/JetBrainsMono/cd5227bd1f61dff3bbd6c814ceaf7ffd95e947d9/OFL.txt) | `30f0c136e3c88e422d0791acd97238870f9054a9729bc34cf2ff0d4ed8cac4ad` |

Validation: both files identify as TrueType fonts; Fontconfig's read-only
`fc-scan` recognizes the family as `JetBrains Mono`, with the expected Regular
and Bold styles and version 2.304. They were not installed into the system or
the user's font directory, renamed, subsetted, converted, or otherwise modified.

Keep the copyright notice and full OFL text with redistributed font copies,
including installed builds that embed them. The source distribution retains
them beside the font files. The installed application exposes the complete
embedded notice and license with `desktop-monitor-v2 --font-license`.
