# Contributing

Contributions are welcome.

## Development workflow

1. Fork or branch from the current `master`.
2. Keep changes focused and small enough to review.
3. Build with CMake in a separate build directory.
4. Run all relevant tests before opening a pull request.
5. Update documentation when behavior, public interfaces, build options, or timing
   expectations change.
6. Use descriptive commit messages.

## C++ style

- C++20 is the project language level.
- Prefer clear, maintainable code over clever code.
- Avoid unrelated formatting changes in functional patches.
- Preserve externally visible behavior unless the change is intentional and documented.
- New warnings should not be introduced.

The repository includes `.editorconfig` and `.clang-format` as formatting references.

## Pull requests

A pull request should explain:

- what changed;
- why it changed;
- how it was validated;
- whether it affects API, timing, compatibility, performance, or packaging.

For performance changes, include before/after measurements and enough information to
reproduce them.

## Licensing

By contributing, you agree that your contribution is distributed under the same license
as the project.


## Z80-specific validation

Changes affecting instruction decode, execution, flags, bus behavior, or T-states should
also be validated with the companion Z80test project.

For timing-related changes, the expected result is zero timing failures.
