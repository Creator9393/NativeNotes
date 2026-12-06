# Building NativeNotes

## Requirements

- Windows 10/11 x64.
- Visual Studio C++ desktop tools and Windows SDK, including MSVC and NMAKE.
- Windows .NET Framework 4.x (for building the installer and portable archive).
- Scintilla **5.5.2** and Lexilla **5.5.5** headers and x64 DLLs.

The development directory `work/` is deliberately excluded from Git because
it contains local dependencies and may also contain private test/browser data.
Do not copy it into a public repository. Obtain the two clean upstream packages
from [Scintilla downloads](https://www.scintilla.org/ScintillaDownload.html) and
[Lexilla](https://www.scintilla.org/Lexilla.html).

Extract the releases so these files exist under the repository root:

```text
work/scintilla-src/scintilla-master/include/Scintilla.h
work/scintilla-src/scintilla-master/win32/scintilla.mak
work/lexilla-src/lexilla-master/include/Lexilla.h
work/lexilla-src/lexilla-master/src/lexilla.mak
work/native-notes/outputs/Scintilla.dll
work/native-notes/outputs/lexilla.dll
```

To build the DLLs, use an x64 Native Tools Command Prompt for Visual Studio:

- In Scintilla's `win32` directory, run `nmake -f scintilla.mak`.
- In Lexilla's `src` directory, run
  `nmake -f lexilla.mak SCINTILLA_INCLUDE=../../../scintilla-src/scintilla-master/include`.
- Copy `Scintilla.dll` and `lexilla.dll` from the respective dependency
  `bin` directories into `work/native-notes/outputs/`.

Keep the dependency source trees and their original license files intact.

## Build and tests

From the repository root:

```bat
build.cmd
run-tests.cmd
build.cmd package
```

`build.cmd package-only` repackages an already built app. The installer tests
use isolated temporary file locations and a virtual registry. All published
development artifacts are written to `outputs/NativeNotes-dev/`; the
application and package names do not include user-specific file paths.

## Before publishing

- Keep `work/`, `.build/`, `outputs/`, private backups and old test binaries
  out of the source commit. The root ignore rules allowlist public folders.
- Preserve test fixture byte encoding and line endings through `.gitattributes`.
- Review the visible file list before any commit; do not add ignored files
  with Git's force option. Do not publish private notes or browser profiles.
- Upload verified installer/ZIP binaries as release assets, not into source Git.
- Use only the fictional sample vault for release screenshots.
- User settings, notes, and account data are never distribution assets.
