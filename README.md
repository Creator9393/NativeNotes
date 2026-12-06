# NativeNotes

**NativeNotes** is a lightweight, native Windows Markdown and plain-text editor
for local notes. Your files stay in ordinary folders; no account or cloud
service is required.

[한국어 README](README.ko.md) · [GitHub](https://github.com/Creator9393/NativeNotes)
· [Website](https://nativenotes.pages.dev/) (planned)

## Highlights

- Native C++ editing with syntax highlighting, Markdown editing and reading views.
- Vaults, tabs and pinned tabs, split editing/reading, and session recovery.
- Wiki links, backlinks, hierarchical tags, outline and local link graph.
- Markdown tables, callouts, task lists, images and highlighted code blocks.
- Twelve light/dark theme combinations and Korean/English display languages.
- Whole-vault search, file drag-and-drop and image attachments.
- Large-file safeguards, encoding detection and local crash recovery.

## Screenshots

Screenshots will be added before the beta release using the
[fictional sample vault](docs/sample-vault/Start%20Here.md).

| Editing and reading | Themes | Backlinks, outline and local graph |
| --- | --- | --- |
| Screenshot placeholder | Screenshot placeholder | Screenshot placeholder |

## Install or run portable

Download the Windows x64 installer or portable ZIP from
[Releases](https://github.com/Creator9393/NativeNotes/releases).
Development builds are identified by the `-dev` suffix. If the Releases page
does not exist yet, public downloads are not available.

- **Installer:** per-user installation by default, without administrator
  access. Choose shortcuts, Win+R commands, Open with and context-menu
  registration. NativeNotes does not replace your chosen default apps.
- **Portable:** extract the ZIP and run `NativeNotes.exe`. Keep
  `NativeNotes.portable` next to the executable; settings and sessions stay in
  the adjacent `NativeNotes-data` folder. No automatic Windows integration.
- **Uninstall:** use Windows Installed apps. The default option keeps user notes
  and settings. Registry entries owned by setup are restored from their backup.

Development builds are unsigned. Windows SmartScreen may show an unknown
publisher warning. Check the download source and its integrity; do not run a
file that you do not trust. You do not need to disable Windows security.

See [installation details](docs/install.md).

## Keyboard shortcuts

| Action | Shortcut |
| --- | --- |
| New note | Ctrl+N / Ctrl+T |
| Open file | Ctrl+O |
| Save / save all | Ctrl+S / Ctrl+Shift+S |
| Find / replace | Ctrl+F / Ctrl+H |
| Search vault | Ctrl+Shift+F |
| Bold | Ctrl+B |
| Split view | Ctrl+\ |
| Next / previous tab | Ctrl+Tab / Ctrl+Shift+Tab |
| Settings | Ctrl+, |
| Shortcut list | F1 |

## Updates and privacy

Check for updates from the Help menu. The optional weekly update check only
queries public GitHub release metadata; it does not upload notes or settings,
or install an update automatically. Notes, search indexes and sessions are local.

## Build from source

See [build instructions](docs/build.md). Use `build.cmd package` to compile the
Windows x64 app and generate the installer and portable ZIP.

See [performance measurements](docs/benchmark.md) for the documented isolated
startup and file-open benchmark (Korean).

## License and support

NativeNotes is distributed under the [MIT License](LICENSE). See
[third-party notices](THIRD-PARTY-NOTICES.md) for Scintilla, Lexilla and Tabler Icons.

If NativeNotes is useful to you, you can [support Ryui on Ko-fi](https://ko-fi.com/creator9393).
