# Z80

[Deutsch](README.de.md)


[![CI](https://github.com/notwendig/z80/actions/workflows/ci.yml/badge.svg)](https://github.com/notwendig/z80/actions/workflows/ci.yml)
[![CodeQL](https://github.com/notwendig/z80/actions/workflows/codeql.yml/badge.svg)](https://github.com/notwendig/z80/actions/workflows/codeql.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](gpl-3.0.txt)

A C++20 Zilog Z80 CPU emulator/library with cycle-aware execution, static and shared
library targets, installable CMake package metadata, and an optimized execution path.

Current project version: **1.3.1**.

## Features

- Z80 CPU emulation in C++20.
- Static and shared CMake library targets.
- CMake aliases:
  - `Z80::Static`
  - `Z80::Shared`
  - `Z80::Z80` when used as a subproject.
- Installable headers and CMake package configuration.
- Optional IPO/LTO for Release builds.
- Timing and performance validation through the companion
  [Z80test](https://github.com/notwendig/Z80test) project.
- Documentation and opcode reference material under `doc/`.

See [PERFORMANCE.md](PERFORMANCE.md) for measured optimization results and validation.

## Requirements

- CMake 3.21 or newer.
- A C++20 compiler.
- Ninja is recommended but not required.

## Build

### Release

```bash
cmake -S . -B build/Release \
  -DCMAKE_BUILD_TYPE=Release

cmake --build build/Release -j
```

### Debug

```bash
cmake -S . -B build/Debug \
  -DCMAKE_BUILD_TYPE=Debug

cmake --build build/Debug -j
```

Or, with the included presets:

```bash
cmake --preset debug
cmake --build --preset debug

cmake --preset release
cmake --build --preset release
```

## CMake options

| Option | Default | Description |
| --- | ---: | --- |
| `Z80_BUILD_SHARED` | `ON` | Build the shared library |
| `Z80_BUILD_STATIC` | `ON` | Build the static library |
| `Z80_ENABLE_IPO` | `OFF` | Enable IPO/LTO for supported Release configurations |

At least one of `Z80_BUILD_SHARED` or `Z80_BUILD_STATIC` must be enabled.

## Use as a subproject

```cmake
add_subdirectory(path/to/z80)

target_link_libraries(my_program
    PRIVATE
        Z80::Z80
)
```

If you require a specific linkage type:

```cmake
target_link_libraries(my_program PRIVATE Z80::Static)
```

or:

```cmake
target_link_libraries(my_program PRIVATE Z80::Shared)
```

## Install and use with `find_package`

Install into a chosen prefix:

```bash
cmake -S . -B build/Release \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$HOME/.local"

cmake --build build/Release -j
cmake --install build/Release
```

A consuming project can then use:

```cmake
find_package(Z80 1.3 CONFIG REQUIRED)

target_link_libraries(my_program PRIVATE Z80::Static)
```

Depending on the installation prefix, set `CMAKE_PREFIX_PATH` if CMake cannot find the
package automatically.

## Validation

The companion `Z80test` repository performs independent timing validation across the
documented and undocumented opcode spaces, including normal and alternate conditional
paths.

Trace/disassembler lines end with the instruction's actual timing path and the
cumulative timing, for example `T=4 Total=128`. Conditional jumps, calls, returns and
repeating block instructions are evaluated from the current CPU state, so only the
path that will actually execute is shown.

```bash
git clone --recurse-submodules https://github.com/notwendig/Z80test.git
cd Z80test
cmake -S . -B build/Release -DCMAKE_BUILD_TYPE=Release
cmake --build build/Release -j
ctest --test-dir build/Release --output-on-failure
```

## Repository layout

```text
.
├── cmake/          CMake package template
├── doc/            Z80 reference material
├── src/            emulator sources and public headers
├── CMakeLists.txt
├── PERFORMANCE.md
└── Z80.doxyfile
```

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md).

## Security

See [SECURITY.md](SECURITY.md).

## License

This project is distributed under the GNU General Public License version 3. See
`LICENSE` / `gpl-3.0.txt`.
