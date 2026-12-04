# Packaging and AUR

Use an updated Arch build environment with `base-devel` and package build
dependencies. Run the build from a committed checkout.

```bash
KEYPASS_SOURCE_URL="$PWD" KEYPASS_SOURCE_REF="commit=$(git rev-parse HEAD)" bash scripts/build-package.sh --syncdeps
namcap packaging/arch/PKGBUILD build/packages/*.pkg.tar.zst
```

For release validation, install and remove the package in a fresh Arch
container or VM. Validate library dependencies and the Python import.
Test systemd behavior in a VM with a real systemd PID 1 and configured input
permissions. Arch and Manjaro package versions can diverge.

Before a manual AUR upload, verify the release tag, build in a current clean
Arch chroot using Arch devtools, run namcap, and recreate `.SRCINFO` with
`makepkg --printsrcinfo` from `packaging/arch`. Consider pinning the source
to the release commit or a checksummed stable source archive. Copy only
`PKGBUILD` and `.SRCINFO` into the AUR Git checkout, inspect the diff, commit,
and push to AUR only after approval. GitHub Actions never pushes to AUR.

After the package checks, CI boots an Arch guest with systemd and exercises
the packaged service. It installs and starts the unit, reinstalls the same
artifact while the unit is running to exercise the upgrade path, checks for a
new service invocation and preserved configuration, then removes the package.
