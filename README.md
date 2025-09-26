# FFMPlay - FFmpeg Media Player

A C++ media player built with FFmpeg library, featuring hardware-accelerated video decoding.

## Features

- Hardware-accelerated video decoding (D3D12VA, D3D11VA, DXVA2, CUDA, QSV)
- Prioritized hardware decoder selection for optimal performance
- Support for multiple video formats through FFmpeg
- Low-latency video playback optimized for streaming
- Modern C++20 implementation

## Hardware Decoder Priority

The player automatically selects the best available hardware decoder in the following priority order:

1. **D3D12VA** - Latest Direct3D 12 Video Acceleration (best performance)
2. **CUDA/NVDEC** - NVIDIA hardware acceleration
3. **D3D11VA** - Direct3D 11 Video Acceleration
4. **QSV** - Intel Quick Sync Video
5. **DXVA2** - Legacy DirectX Video Acceleration

## Prerequisites

- Windows 10/11
- Visual Studio 2019 or later
- CMake 3.20 or later
- vcpkg package manager
- FFmpeg libraries
- OpenCV libraries

## Building

1. Set up vcpkg and install dependencies:
   ```bash
   vcpkg install ffmpeg opencv
   ```

2. Configure the project:
   ```bash
   mkdir build
   cd build
   cmake .. -DCMAKE_TOOLCHAIN_FILE=path/to/vcpkg/scripts/buildsystems/vcpkg.cmake
   ```

3. Build the project:
   ```bash
   cmake --build . --config Debug
   ```

## Usage

```cpp
#include "ffmpeg_decoder.h"

FfmpegDecoder decoder;
std::string inputFile = "path/to/video.mp4";
bool forceSoftware = false; // Set to true to disable hardware acceleration

if (decoder.openInput(inputFile, forceSoftware)) {
    decoder.startPlayback();
    // Process frames...
}
```

## Project Structure

```
├── src/
│   ├── main.cpp
│   └── player/
│       └── ffmpeg/
│           └── ffmpeg_decoder.h
├── include/
│   ├── env.h
│   └── ffmpeg.h
└── CMakeLists.txt
```

## License

[Add your license here]

## Contributing

[Add contributing guidelines here]