# Automatic pinned Git dependencies

Approved option A: initialize missing dependencies and correct clean outdated checkouts during root CMake configuration, before ESP-IDF component discovery. This applies to MeshCore, Monocypher and BHI2xy_SensorAPI. The pins are the stage-0 Git index entries (mode 160000) of the current application checkout, not a floating upstream branch. The current three dependencies have no nested submodules. Existing BHI260AP verification additionally requires the fixed Bosch commit and exact firmware size/hash; it is unchanged.

## Build

Use an actual Git checkout with the existing `.gitmodules` and recorded gitlinks (not a GitHub source archive). Extract the source overlay over the existing project. From the ESP-IDF terminal:

```powershell
idf.py reconfigure
idf.py build
idf.py flash monitor
```

Subsequent ordinary `idf.py build` runs configuration automatically when CMake needs to regenerate the build. Index/HEAD paths and `.gitmodules` are tracked for CMake regeneration. The guard runs at configuration, not every compiler invocation; explicitly run `idf.py reconfigure` if you need to recheck local worktree changes. Other managed IDF packages may separately need network access.

A missing or clean mismatched submodule is initialized or moved via `git submodule update --init --checkout -- <path>`; fetching is needed only if Git lacks the requested object/checkout. Existing correct clean revisions require no network for these Git dependencies. Git may use your normal remote configuration and credentials. No force, reset, clean, remote-version selection, Git index registration, commit or push is performed. A clean checkout at another revision can move to detached HEAD at the pin; preserve any local detached commits with a branch first if needed.

All three paths are preflighted before any updates. Dirty tracked/staged files and untracked files abort configuration. Ignored files are also refused when a revision needs changing, to avoid checkout overwriting them; ignored files at the correct revision are permitted. A nonempty directory lacking its own valid Git checkout is never removed or adopted. A missing/conflicted gitlink is an error, not a request to change the parent index. If a download fails, resolve the reported Git error and rerun configuration; already completed clean updates are retained. The procedure does not provide a transactional rollback across independent repositories. Do not edit or switch the dependency checkouts concurrently with configuration or compilation.

## Troubleshooting

```powershell
git submodule status
git ls-files --stage third_party/BHI2xy_SensorAPI
git -C third_party/BHI2xy_SensorAPI status --short
```

If a gitlink is missing, obtain a current Git checkout or follow the legacy registration instructions in [BHI260AP](BHI260AP.md) if appropriate. Preserve any local work before changing a dirty dependency. Do not use forced checkout or destructive cleanup as part of the build. If the correct checkout is incomplete (e.g. a manually deleted tracked LICENSE), the guard rejects the modification rather than silently overwriting it; inspect and repair it explicitly. `idf.py reconfigure` reruns the checks. No change to firmware runtime, SDK configuration, generated UI, or third-party source files.

## Verification

Fourteen local integration cases passed using three synthetic Git repositories and real CMake/Ninja configuration: fresh clone with missing checkouts and spaces in the project path; offline ready checkouts; clean mismatched revisions; tracked/staged/untracked changes; preflight refusal before changing other dependencies; ignored-file protection; deleted tracked LICENSE; missing directory with cached objects; nonempty uninitialized directory including hidden files; missing gitlink; CMake regeneration on pin change; non-Git archive; unavailable download. The harness is not distributed in the production overlay. Native ESP-IDF 6.1.1 and Windows configuration are still to be verified on the user's actual checkout. The Stage 7 runtime sources are unchanged.
