# Building from source

You need CMake 3.22 or later, a C++20 compiler and Git. Libraries are included as submodules:
JUCE 8 (AGPLv3), clap-juce-extensions (MIT), Catch2 (BSL-1.0).

```
git clone --recursive <this repository's URL>
cd Kern-Q
```

## macOS (Xcode Command Line Tools)
A universal build (Apple Silicon + Intel, macOS 11+) is set up in CMakeLists.txt.
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target deq_VST3 deq_AU deq_CLAP --parallel
A=build/deq/deq_artefacts/Release
codesign --force --deep -s - "$A/VST3/Kern-Q.vst3" "$A/AU/Kern-Q.component" "$A/CLAP/Kern-Q.clap"
```

## Linux (Ubuntu/Debian)
```
sudo apt install build-essential cmake git pkg-config libasound2-dev libx11-dev libxext-dev libxrandr-dev \
  libxinerama-dev libxcursor-dev libxcomposite-dev libfreetype-dev libfontconfig1-dev libgl1-mesa-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target deq_VST3 deq_CLAP --parallel
```
Output: `build/deq/deq_artefacts/Release/VST3/Kern-Q.vst3` and `.../CLAP/Kern-Q.clap`.

## Windows (Visual Studio 2022 with "Desktop development with C++")
```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --target deq_VST3 deq_CLAP
```

## Tests
```
cmake --build build --target deq_tests --parallel
ctest --test-dir build -C Release --output-on-failure
```
`deq_tests` compares the sound with the "golden" renders in `deq/tests/golden`, checks every shape and slope for
stability, and checks that the audio thread never allocates memory.
