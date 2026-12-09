# Agents (the ACP, for Kode)

AI agents in [Kode](https://rask-project.github.io/kode/) over the Agent
Client Protocol: a conversation in Kode's panel, the agent's files and
commands answered by Kode — its edits reviewed in the diff view before they
land. The plan, stage by stage: Kode's `docs/AGENTS.md`.

Stage A0: the agent list — the ACP's official registry
(`registry.json`), fetched after the user's consent, cached, listed in
Settings > Plugins > Agents with their icons; `<Custom>` for an agent not
in it. Only the `npx`/`uvx` distributions are started here; a binary's is
listed as such.

## Building

Against Kode's plugin SDK: the `KodeSdk-<version>-macos-arm64.tar.xz` of a
Kode release (`tools/fetch-sdk.sh <folder>` downloads the newest that fits
the manifest's `sdk`, with `gh`), or a Kode build's `sdk/` folder.

```sh
cmake -B build -G Ninja -DCMAKE_PREFIX_PATH=/opt/Qt/6.12.0/macos -DCMAKE_BUILD_TYPE=Debug \
  -DKodeSdk_DIR=/path/to/kode/build/Qt_6_12_0_for_macOS_Debug/sdk
cmake --build build
ctest --test-dir build --output-on-failure
cmake --build build --target all_qmllint
cmake --build build --target package-plugin   # build/kode-plugin-agents-0.1.0-macos-arm64.zip
```

## Running

```sh
/Applications/Kode.app/Contents/MacOS/Kode --plugin-folder "$PWD/build/plugin"
```

Settings > Plugins > Agents shows the registry (after the consent).

## Releasing

Set `version` in `kode-plugin.json`, then tag it (`git tag v0.1.0 && git
push origin v0.1.0`): `.github/workflows/release.yml` builds, tests and
publishes the zip and its SHA-256 on a GitHub Release.

## Layout

- `kode-plugin.json`: the manifest; its settings page lists the agents.
- `src/Registry`: the registry's JSON as agents (pure, what the tests
  reach); `src/AgentRegistry`: the QML singleton — the model (`<Custom>`
  first), the fetch after the consent, the cache (the JSON and the icons,
  in the cache folder), the icons' `currentColor` replaced with the
  listing's.
- `qml/SettingsPage.qml`: the list, the consent, Refresh.
- `tests/tst_registry.cpp`: the parsing.
- `tools/fetch-sdk.sh`: Kode's SDK from its releases.
- `.github/workflows/`: `ci.yml` (build, tests, qmllint, the zip as an
  artifact) and `release.yml` (a `v*` tag: the zip on a GitHub Release).