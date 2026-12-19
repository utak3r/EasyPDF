![logo](resources/icons/EasyPDF_256.png)

![C++20](https://img.shields.io/badge/C++-20-blue)
![CMake 3.24+](https://img.shields.io/badge/CMake-3.24+-064F8C)
![Qt612](https://img.shields.io/badge/Qt-6.12-064F8C)
[![License](https://img.shields.io/badge/License-Apache_2.0-yellow.svg)](LICENSE)


# Easy PDF
The goal of this app is to have:

- really fast, unbloated app, loading even big PDF documents faster than most popular apps do;
- having more data extraction tools available: extracting whole pages into separate PDF, selected text, exporting images from a document etc.

It's utilizing [PDFium](https://pdfium.googlesource.com/pdfium/+/master/README.md), but without a JavaScript part, which makes it very fast. 
For editing purposes it will be utilizing [QPDF](https://github.com/qpdf/qpdf) library.

It's in its very early stage, so... we'll see where we will go with this :)

Right now it's reading documents, rendering thumbnails, shows ToC, and allows to select and copy the plain text and also images. Yes, it can extract the images from PDF :) 
And one more thing - it's blazing fast! Even for huge files :) 

![EasyPDF view](./docs/screenshot01.jpg)

# Building

## Prerequisites

- **Visual Studio 2022** (MSVC x64 toolset — run commands from *x64 Native Tools Command Prompt for VS 2022*, or initialize `vcvars64.bat`)
- **CMake 3.24+** and **Ninja**
- **Qt 6.12+** (`msvc2022_64`)

PDFium and QPDF binaries are downloaded automatically during configuration into `third_party/`.

> **Note:** When using the auto-downloaded prebuilt QPDF binaries, build in `Release` or `RelWithDebInfo` (MSVC `/MD`). `Debug` (`/MDd`) requires supplying QPDF via `vcpkg`.

## Configure

Release build:

```powershell
cmake -S . -B build-release -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH="C:\path\to\Qt\6.12.0\msvc2022_64"
```

Or `RelWithDebInfo` (for local debugging with prebuilt QPDF):

```powershell
cmake -S . -B build -G Ninja `
  -DCMAKE_BUILD_TYPE=RelWithDebInfo `
  -DCMAKE_PREFIX_PATH="C:\path\to\Qt\6.12.0\msvc2022_64"
```

## Build

```powershell
cmake --build build-release
```

## Deploy

Stages a standalone runnable copy of `EasyPDF.exe` along with PDFium, QPDF, and minimal Qt6 runtime DLLs/plugins into `deploy/` (override destination with `-DEASYPDF_DEPLOY_DIR=<path>` at configure time):

```powershell
cmake --build build-release --target deploy
```

# License

EasyPDF is licensed under the **Apache License, Version 2.0** — see [LICENSE](LICENSE) and [NOTICE](NOTICE) for details and third-party attributions (Qt 6, QPDF, PDFium).


