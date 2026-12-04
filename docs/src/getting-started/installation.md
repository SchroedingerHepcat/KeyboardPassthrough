# Installation on Arch and Manjaro

Install a package from [GitHub Releases](https://github.com/SchroedingerHepcat/KeyboardPassthrough/releases)
when a published package is available. Verify the downloaded package against
the release's `SHA256SUMS`. Pass its exact path to the checkout's install
script.

```bash
bash scripts/install.sh --help
bash scripts/install.sh /absolute/path/to/downloaded-package.pkg.tar.zst
```

To build the package from a local committed checkout, follow
[Packaging and AUR](../development/packaging.md). For Manjaro, build locally if
the prebuilt package expects a newer Python, glibc, or systemd ABI.

The installer leaves an existing `/etc/keypass/keypass.toml` untouched. Complete
[device setup](first-run.md), then enable the service. The default config
doesn't enroll any hardware.

Upgrade using the same installation command with the new package. An active service is restarted after package installation. Check
`keypass status` after restarting. Run `bash scripts/uninstall.sh` to stop and
remove the package on Arch or Manjaro. It retains local TOML and udev rules.
Remove those manually after backing them up if a full purge is intended.
