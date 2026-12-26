# Code signing policy

Free code signing provided by [SignPath.io](https://about.signpath.io), certificate by [SignPath Foundation](https://signpath.org).

> Origin applied to the SignPath Foundation for free Windows code signing in December 2026. This page describes how
> Origin will sign its Windows files once it is accepted. Until the first signed release, the Windows files are not
> signed.

## What will be signed
Windows only. Each release will sign:

- `Origin.exe`, the app (the same file is in the portable zip)
- `Uninstall.exe`, which the setup installs
- `io.github.betterstremio.origin_<version>_windows_setup.exe`, the setup

The setup and the portable zip also carry libraries from other projects. Origin does not sign them. They ship as their
projects build them, keeping any signature they already have, or as built here from their published source:

- `libmpv-2.dll`: mpv and FFmpeg, as built by [shinchiro/mpv-winbuild-cmake](https://github.com/shinchiro/mpv-winbuild-cmake)
- `libEGL.dll`, `libGLESv2.dll`: ANGLE, as shipped in [Electron](https://github.com/electron/electron)
- `fallback/vulkan-1.dll`: the [Khronos Vulkan loader](https://github.com/KhronosGroup/Vulkan-Loader)
- `libsbengine.dll`: the [Nuvio Engine](https://github.com/NuvioMedia/nuvio-engine) torrent engine, built from its source
  with the patches in `tools/engine/`
- `libseekpreview.dll`: the pictures over the seek bar, a small [FFmpeg](https://ffmpeg.org/) built from its source with
  `tools/build-ffmpeg.sh`

Their licences and versions are in [third_party/licenses/README.txt](../third_party/licenses/README.txt); the Nuvio Engine
revision is pinned in [tools/build-engine.sh](../tools/build-engine.sh).

The other packages (LG webOS, Android, Samsung, Mac) are not signed through SignPath. The Android APKs are signed with
the project's own key. Its certificate's SHA-256 fingerprint is in
[packaging/android/release-cert.sha256](../packaging/android/release-cert.sha256).

## How a file gets signed
- Only files that GitHub Actions builds from this repository are signed. They come from the Release workflow
  ([.github/workflows/release.yml](../.github/workflows/release.yml)), run on `main`. Nothing built on a personal
  computer is sent for signing.
- An approver below approves every signing request by hand. Before approving, they check that the request comes from
  the release run of the version being published.

## Team roles
- Committers and reviewers: [betterstremio](https://github.com/betterstremio), the maintainer, who commits to `main`.
  Other contributors send pull requests, and the maintainer reviews each one before it is merged.
- Approvers: [betterstremio](https://github.com/betterstremio).

Everyone above uses two-factor authentication on GitHub and on SignPath before any release is signed.

## Privacy policy
See [Privacy](privacy.md): what Origin sends, to whom, and when.

## Reporting a problem
If you think a signed Origin file does something it should not, open an
[issue](https://github.com/betterstremio/origin/issues), or write to SignPath at support@signpath.io.
