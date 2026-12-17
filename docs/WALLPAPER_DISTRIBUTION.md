# Wallpaper distribution confirmation — Task 21

On 2026-12-17 the project owner confirmed that `CyberpunkNeon.png` was generated
using the owner's own ChatGPT account and requested updated notices and finished
v2 downloads. This authorizes inclusion and redistribution with the Cyberdeck v2
repository, project downloads and previews, superseding the earlier unresolved
record. The confirmation is recorded in [the image notice](../qml/images/NOTICE.txt).

The permission is supplied by the project owner. OpenAI's
[Content terms](https://openai.com/policies/row-terms-of-use/#content) describe
output rights between OpenAI and its user, to the extent permitted by law.
This records AI generation and owner authorization without a human-authorship,
uniqueness or exclusive-copyright claim. C2PA metadata is retained; its signature
was not independently validated. No repository ownership is assigned to OpenAI
by the notice. The existing Apache 2.0 code license remains unchanged.

## Scope

Current README, changelog, contributor guidance, project notices and documentation
now describe the confirmed provenance and permission. Task 14 and Task 20 receipts
retain their historical observations with explicit superseding annotations.
Font OFL and explicit integration MIT notices are unchanged.

The PNG remains exactly 1,792,706 bytes, 1672×941 pixels, SHA-256
`92c160d8dabf518dbe017401b1ace6380245d59d675a6365f0fdae5053184cc0`.
Only documentation/notices changed, including `qml/images/NOTICE.txt`, which is
embedded in the runtime resources. No application source, QML layout, wallpaper
pixels, installer behavior or host installation changed.

## Verification and downloads

Three fresh builds passed against the same frozen 171 code/build/integration/
test/workflow files. Relative to Task 20, the only changed embedded resource is
`qml/images/NOTICE.txt`; all application, QML, installer and adapter code is
byte-identical. The local environment was Debian 13, Qt 6.8.2 and GCC 14.2.

| Pass | Build | LayerShellQt | Suites | Passing entries | Failures/skips | Test time |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Debug | ON | 19 | 647 | 0 / 0 | 125.37 s |
| 2 | Release | OFF | 19 | 647 | 0 / 0 | 83.62 s |
| 3 | Debug | ON | 19 | 647 | 0 / 0 | 123.99 s |

The image and Apache/OFL/font/MIT asset bytes remain unchanged. Before/after
comparisons matched v1's 72 tracked entries, 16 installed configuration entries,
six referencing configuration files and 75 original theme/shell files or
symlink targets. V1 remains clean at `cd3e944`, and both its HUD and the existing
v2 native desktop service remain active. The host's v2 KDE taskbar activation
remains applied. No host installation was updated.

Source file links, notice scope, whitespace, image identity and unchanged-code
checks passed. The source archive, checksum and Git bundle are regenerated from
the completed clean commit and checked against its tracked blobs and modes.
Older immutable source snapshots retain their historical notices. Local logs
are retained in `build/verification/task-FvQ24VNe` and
`../../work/task21-wallpaper`, relative to the checkout.

Native platform limits remain those in [the README](../README.md#compatibility)
and earlier native receipts. This notice update does not claim new physical
Ubuntu, X11, multi-monitor or fractional-scaling validation and does not publish
or tag a remote release.
