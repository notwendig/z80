# Changelog

All notable project changes should be documented in this file.

The format follows the principles of [Keep a Changelog](https://keepachangelog.com/)
and the project uses semantic version numbers.

## [Unreleased]

### Added

- GitHub community health files.
- CI and CodeQL workflows.
- CMake presets.
- Installable CMake package template.

## [1.3.0]

### Changed

- Performance-focused CPU execution optimizations.
- Reduced hot-path timing overhead.
- Optimized opcode timing lookup and bus fast paths.
- Added optional IPO/LTO support.

### Validation

- 3,328 opcode encodings.
- 6,656 timing checks.
- Zero timing failures in the companion Z80test validation reported by the project.

See `PERFORMANCE.md` for benchmark details.
