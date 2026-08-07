# Release process

1. Ensure `master` is clean and CI is green.
2. Update the version in `project(Z80 VERSION ...)`.
3. Update `CHANGELOG.md`.
4. Build Debug and Release configurations.
5. Validate with the companion Z80test repository.
6. Verify installation and `find_package(Z80 CONFIG REQUIRED)`.
7. Commit the release preparation.
8. Create an annotated tag:

```bash
git tag -a vX.Y.Z -m "Z80 vX.Y.Z"
git push origin master
git push origin vX.Y.Z
```

9. Create the GitHub Release from the tag and copy the relevant changelog section into
   the release notes.
