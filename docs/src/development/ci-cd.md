# CI and GitHub Pages

Push feature branches and open reviewable pull requests against `master` or
the documented parent feature when work is stacked. CI validates format,
compilers, sanitizers, Pico firmware and Arch packages. Docs validate on pull
requests, and deploy to Pages only from `master`. The optional physical
workflow uses a runner labeled `keypass-hardware`.

To enable Pages, open the repository's **Settings → Pages**. In **Build and
deployment**, set **Source** to **GitHub Actions**. Under **Settings →
Environments → github-pages**, restrict deployment branches to `master`.
After merging the workflow, run **Actions → Documentation → Run workflow**
from `master`, or push a reviewed change to `master`. The deployment job and
**Settings → Pages** give the verified live URL. Update the README with that
URL when the first deployment succeeds.

In **Settings → Rules → Rulesets**, create a branch ruleset for `master`.
Enable required pull requests, code review conversation resolution, required
status checks, and require the branch to be up to date. Choose stable checks
after they have run. Prevent force pushes and deletions, and use zero required
approvals if sole-maintainer access needs it. In **Settings → General → Pull
Requests**, enable merge commits and leave auto-merge disabled.
