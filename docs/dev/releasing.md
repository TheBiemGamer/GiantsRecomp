# Releasing

This page helps you publish a release of the launcher and its build kits.

## Launcher release

The **release** workflow builds the launcher and a build kit for Linux and Windows, writes `release.json` and `SHA256SUMS`, and publishes them. A release never holds game data or generated code. Inputs, jobs and the by-hand steps are in [launcher.md](launcher.md#make-a-release).

1. Merge the branch to release into `main`.
2. Optional: run `channel=main` first. It publishes the prerelease `main-latest`; test it with the launcher's Main channel.
3. Run the workflow with `channel=stable` and `version=<x.y.z>`:

   ```sh
   gh workflow run release.yml -f channel=stable -f version=0.2.0
   ```

4. Check the draft release `v<x.y.z>`: two kits, `GiantsRecomp-Launcher-x86_64.AppImage`, `GiantsRecomp-Launcher.exe`, `release.json` and `SHA256SUMS`.
5. Publish the draft as a full release (not a prerelease). The launcher's Stable channel then finds it.

Nightly: `gh workflow run release.yml -f channel=nightly` builds `next` into the prerelease `nightly`.

> [!WARNING]
> Never mark `nightly` or `main-latest` as a full release. The Stable channel takes the newest full release that has a `release.json`.
