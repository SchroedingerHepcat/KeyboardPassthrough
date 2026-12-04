# KeyPass development

Use `master` as the integration and release branch. Work on descriptive
`feature/`, `fix/`, `refactor/`, or `release/` branches. Submit changes for
review. Never commit directly to master, force-push it, or merge automatically.

Use C++20 for host and portable code, the official Pico SDK and TinyUSB for
firmware, pybind11 for the Python extension, and Bash for scripts. Get approval
before adding another implementation or scripting language. Follow the checked-in
formatting configuration and run current tests before publishing changes.

Update the mdBook docs with changes to commands, configuration, APIs, and wire
behavior. Mark hardware, deployment, and benchmark results according to what
actually ran.

Discover input and serial endpoints using explicit stable identities. Refuse
ambiguous matches and probe only the enrolled serial adapter. Never restore
remote mode on restart or recovery. Never log key data or grab real keyboards
in ordinary CI.
