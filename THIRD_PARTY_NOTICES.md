# Third-party notices

The original Virtual Audio Device code and documentation are licensed under
[Apache License 2.0](LICENSE). The following components retain their own licenses.

| Component | Version or revision | License and source | Use and local changes |
|---|---|---|---|
| Microsoft Windows Driver Samples – Simple Audio Sample | `ef7c3074748ab05726c3a9161d3256118efd76e2` | [Original source](https://github.com/microsoft/Windows-driver-samples/tree/ef7c3074748ab05726c3a9161d3256118efd76e2/audio/simpleaudiosample), [Microsoft Public License](third_party/windows-driver-samples/LICENSE) | Modified and vendored in `driver/VirtualAudioDriver/` and `driver/package/`. This entire driver subtree and package project retain MS-PL. See [the changes and origin](third_party/windows-driver-samples/README.md). |
| Qt Base – Qt Core, Qt GUI and Qt Widgets, Windows platform plugin | 6.10.3, MSVC 2022 x64 reference build | [Qt source](https://code.qt.io/cgit/qt/qtbase.git/tag/?h=v6.10.3), [Qt licensing](https://doc.qt.io/qt-6.10/licensing.html), [Qt bundled third-party licenses](https://doc.qt.io/qt-6.10/licenses-used-in-qt.html) | Unmodified build dependency. The GUI dynamically links Qt. Qt offers LGPL-3.0 and other licensing options for these modules. |
| QtEntryPoint | 6.10.3 | [Qt third-party licensing entry](https://doc.qt.io/qt-6.10/licenses-used-in-qt.html#additional-information) documents BSD-3-Clause and commercial licensing | Unmodified small entry-point library linked by the Windows Qt binaries. |
| Microsoft Visual Studio / MSVC v145, Windows SDK, WDK | Visual Studio 2026, Windows SDK/WDK 10.0.28000.0 reference | [Microsoft download and terms](https://learn.microsoft.com/en-us/windows-hardware/drivers/download-the-wdk) | Separately installed Microsoft toolchains. SDK 10.0.26100.0 is also used to build the user-mode targets. Repository contains project files and sample-derived code only. |
| GitHub Actions checkout, install-qt-action | v7.0.1 and v4.5.0 | [actions/checkout](https://github.com/actions/checkout), [jurplel/install-qt-action](https://github.com/jurplel/install-qt-action) | External build automation invoked by full commit SHA. |

Qt libraries, MSVC libraries, SDK/WDK packages, and commercial Qt packages are
obtained from their distributors. A binary release containing Qt requires a
separate review of the actual DLLs and plugins, the applicable notices and
licenses, access to corresponding Qt sources, and the LGPL replacement and
reverse-engineering requirements. See [Qt LGPL guidance](https://www.qt.io/licensing/open-source-lgpl-obligations).

The archived screenshot in `docs/reports/assets/` shows the project's own
historical Qt interface. The application's graphics are drawn by project code
and use system fonts and symbols.
