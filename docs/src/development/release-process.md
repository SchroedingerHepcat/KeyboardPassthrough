# Release process

Update the application, firmware and Arch package versions on a release
branch. Recreate `.SRCINFO`, update `CHANGELOG.md` and confirm the protocol
revision if the wire format changed. Merge through review into `master`.
Tag the exact merged commit with an annotated semantic version tag.

```bash
git tag -a v0.1.0 -m 'KeyPass 0.1.0' MERGED_MASTER_COMMIT
git push origin refs/tags/v0.1.0
```

The release workflow validates ancestry and version, rebuilds and runs
tests, and assembles the Arch package, firmware UF2, source and SHA-256
checksums. Review the published artifacts and release notes. GitHub Pages
builds independently when `master` changes.

Before tagging a release, set the GitHub Actions repository variables
`KEYPASS_USB_VID` and `KEYPASS_USB_PID` to the USB identity assigned to KeyPass.
The firmware job rejects missing values and the TinyUSB example vendor ID.
Branch and pull request firmware artifacts are labeled development builds.
