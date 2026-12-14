# Agent guide

Rules for AI agents working on GiantsRecomp, the ReXGlue static recompilation of Skylanders Giants (Xbox 360). The goal is the best way to play Giants on a modern PC: any frame rate, a clean codebase, UI inside the game's own menus, better graphics and quality-of-life fixes. The game itself is not reimplemented.

## Roles

| Role | Model | Does |
|---|---|---|
| Coordinator | Claude Opus 5.5, main thread | Plans, writes task specs, merges into `next`, reports to Noah. Writes no feature code. |
| Prober | Claude Opus 5.5 | Finds facts in game code or in the running recomp. Reports evidence, writes no feature code. |
| Builder | Claude Opus 5.5 | Builds what a spec describes, inside its file scope. |
| Escalation | Claude Opus 5.5 | Renderer and SDK core work, and tasks a prober or builder stopped on. |

- **Work from your spec.** The coordinator writes one per task from [docs/dev/task-spec.md](docs/dev/task-spec.md). Touch only the files in its scope. If the work needs more, stop and report.
- **"Done" is the spec's checks.** A feature is done when it is measured: a harness run, a frame comparison or a timing measurement against the unchanged recomp. "It builds" is not done.
- **Stopping is the escalation trigger.** After two failed tries at the same approach, stop. Your handoff must give the next agent what you tried, the evidence, and where it failed.

## Shared resources

All paths are under `/home/agent/Documents/GitHub/`.

| Path | What |
|---|---|
| `GiantsRecomp-coord/` | The coordinator's checkout. Read it, never edit it. |
| `GiantsRecomp-coord/out/agents/` | `claims.md`, `findings.md`, `handoff/<track>.md`. Append only. |
| `GiantsRecomp-coord/out/reports/<track>.md` | Your full report. |
| `giants-shared/game-facts.md` | Known game layouts, script VM ops, hash rules, function addresses. Grep it before you reverse engineer. |
| `giants-shared/giants64.elf` | ELF64 wrapper of the game image, for REA and Ghidra (`PowerPC:BE:64:A2ALT`). |
| `giants-shared/decomp/functions/` | Whole-game pseudocode, one file per function. Grep it before you decompile. |
| `giants-shared/grtool` | Reads the game's archives and scripts offline (`script`, `vm`, `sets`, `strings`, `font`, `refs`, `tree`). |
| `giants-shared/*.md` | Background reports: tsapZ's changes, UI and graphics feasibility, front-end map. |

Do not touch `GiantsRecomp/` (a plain copy another harness uses), `GiantsRecomp-coord/` or any `giantsremake*` folder.

## Set up your clone

```sh
cd /home/agent/Documents/GitHub
git clone -b next --recurse-submodules https://github.com/TheBiemGamer/GiantsRecomp.git GiantsRecomp-<track>
cd GiantsRecomp-<track> && git switch -c <branch>
git config user.name TheBiemGamer && git config user.email 47662596+TheBiemGamer@users.noreply.github.com
cp -a --reflink=always ../GiantsRecomp-coord/rom/. rom/
python3 -m venv out/tools/venv && out/tools/venv/bin/pip -q install cmake ninja
cp ../GiantsRecomp-coord/out/build.sh out/ && systemd-run --user --scope -q -p MemoryMax=8G ./out/build.sh > out/build.log 2>&1
```

- `out/build.sh` builds with 4 jobs at low priority, so eight agents and two games fit on 10 cores. Do not raise `-j` or run ninja directly without `-j 4`.
- `out/build.sh` builds through ccache (`~/.local/bin/ccache`, shared cache in `~/.cache/ccache`, 30 GB). Precompiled headers are off: a precompiled header holds absolute paths, and ccache served one clone's header to another, which broke the build. If your build dir has `cmake_pch.hxx.pch` files, copy the new `out/build.sh` and delete `out/build/rel/` once.
- `out/build.sh` runs codegen the first time (about 100 MB in `generated/`), then a release build into `out/build/rel/`.
- After a change to `config/default.toml` or the SDK's codegen, delete `generated/default/` and build again.
- `rom/` is a copy-on-write copy of the player's own disc. Never write into it.

### Build-only tasks on the dev box

Some tasks run on the dev box (Debian, user `dev`, 8 cores, no GPU). It builds and runs ctest but cannot run the game, and it cannot reach biem-worker.

- Clone into `/home/dev/code/GiantsRecomp-<track>` over SSH (`git@github.com:TheBiemGamer/GiantsRecomp.git`).
- It holds only `default.xex`: `mkdir -p rom && cp /home/dev/code/giants-rom/default.xex rom/`. That is enough for codegen.
- Copy `/home/dev/code/GiantsRecomp/out/build.sh` (clang 20, ccache, `-j 6`) and make the venv as above. A cold build takes about 4.5 minutes.
- Disk is small (15 GB free). Delete your `out/build/` and `generated/` when your task ends.
- No sudo. If a system package is missing, stop and name it.

## Ground rules

- **Facts come from the game.** Take behaviour from game code (the decomp, REA on `giants64.elf`) or measure it in the running recomp. Do not guess. When you assume, say so in the commit message and the report.
- **No game data in git.** No extracted files, dumps, screenshots, recordings or `rom/` content. They go in `out/`, which git ignores.
- **UI lives in the game's own menus.** Hook the game's menu scripts: clone its items and pages, catch their actions in native code. Never add an external ImGui overlay or window.
- **Never take tsapZ's UI.** Not the F4 menu, HUD, portal menu, arrival bars or the asset readers behind them. tsapZ's non-UI fixes may be taken; keep the MIT and BSD-3-Clause notices.
- **Benched:** the native Vulkan renderer (`gpu/native`). No cheats unless Noah asks.
- **Any display.** UI anchors to a 16:9 safe area and works at any aspect ratio. Button prompts name actions; glyph sets are data.
- **Settings have plain names.** A cvar a player sees gets a name and help text a player understands, and `docs/settings.md` lists it.
- **Comments say why.** One line, two at most: a constraint, a trap or a non-obvious reason. Never restate the code.
- **No new dependency** without the coordinator's OK; the coordinator asks Noah.

## Running the game

- **Take a game slot for every run.** Up to the machine's slot count of game instances run at once (2 unless `~/.config/giantsrecomp/game-slots` says otherwise, see `tools/harness/README.md`; one instance uses up to 4 cores); a timing run (frame times, load times, performance) runs alone. Wrap the whole run: `tools/harness/gamelock.sh <command>` for a functional run (screenshots, menus, crash checks) and `tools/harness/gamelock.sh --timing <command>` only when you need wall-clock milliseconds (frame times, load times). A timing run first waits up to 10 minutes for an idle machine, then stops every other new run until it ran; frame counts, screenshots and menu checks are functional runs. A plain `flock "$XDG_RUNTIME_DIR/giants-recomp.lock"` counts as a timing run. Hold a slot at most 10 minutes per run, then release it and queue again. Plan what a run must read or capture before you take a slot. Scripts with a `GAME_SLOT_HELD=1` switch skip their own lock: set it only when the whole command already runs under `gamelock.sh`. The coordinator checks `/proc/locks` and stops games that hold no slot.
- **Headless and muted.** Run under `gamescope --backend headless -W 1280 -H 720 --` with `SDL_VIDEODRIVER=x11`, `LD_LIBRARY_PATH` set to the binary's folder (the SDK libraries sit next to it) and the game options `--audio_mute --physical_input=false`. Without the second option the game reads every controller plugged into the machine, including one a player is using. Never open a visible window.
- **Own save folder per run.** Pass `--user_data_root <your clone>/out/userdata/<run name>` on every run. The default, `~/.local/share/giantsrecomp`, holds saves that every instance would share and change; copy it into your folder first if a run needs an existing save.
- **Quit when done.** Use `--harness_exit <seconds>` or stop the game yourself. Never leave it running.
- **Kill by PID.** Stop only processes you started, after checking `/proc/<pid>/cwd` is your clone. Never `pkill -f` or `killall`: other agents run the same binary.
- **Heavy jobs run under a memory cap:** `systemd-run --user --scope -q -p MemoryMax=8G <command>`.

### Harness options (`src/harness/`)

| Option | Does |
|---|---|
| `--harness_script <file>` | Plays a scripted controller input. |
| `--harness_shots <s:path.ppm,...>` | Saves a frame at each game time in seconds, to the given path. |
| `--harness_memdump <spec>` | Dumps guest memory. |
| `--harness_exit <s>` | Quits after this many seconds. |
| `--harness_fps <n>` | Guest frame rate the harness assumes. |
| `--harness_socket <path>` | Control socket: pause, step, shot, peek, poke, input, watchpoints. |
| `--harness_start_paused` | Starts paused, for the socket. |

Reusable harness scripts (input scripts, memory probes, frame and timing comparisons, performance captures) go in `tools/harness/`, with a line in `tools/harness/README.md`. A check that only lives in your scratchpad is lost when your task ends.

## Parallel agents

Coordination files live in `/home/agent/Documents/GitHub/GiantsRecomp-coord/out/agents/` (`$AGENTS_DIR` below).

- **Claim before you build.** Search `$AGENTS_DIR/claims.md` for your system or file. If free, add one line: `<track> <branch> <system or files>`. If taken, build on that branch or ask the coordinator.
- **Share findings.** A game fact other tracks need (an address, a field offset, a rule) goes in `$AGENTS_DIR/findings.md` as one line with its evidence, the moment you confirm it.
- **Hand off.** When a task ends, write `$AGENTS_DIR/handoff/<track>.md`: branch, head, what is done, what is open, what the next task needs to know.
- **Stay on your track.** Do not fix another track's code on your branch; name it in your report.

## Saving tokens

Agents share a spend limit. Every token one agent wastes stops another.

- **Read narrowly.** Grep game-facts, findings, the decomp and source for your topic. Read the matching lines, not whole files. `generated/` is huge: grep it, never read it whole.
- **Cap command output.** Pipe builds through `grep -E 'error|warning: ' | head`. Never print whole logs or dumps.
- **Decompile on your path only.** Batch the functions you need. Do not walk callers or callees "for context".
- **Work silently.** No progress messages between steps. Write only the final report.

## Git

- Branch from `next`. Commit on your own branch, merge `next` into it before you report, and push your branch to origin. Never push `next`, `main` or `harness`.
- **SDK changes** go in the SDK fork (`thirdparty/rexglue-sdk`, github.com/TheBiemGamer/rexglue-sdk) on a branch with the same name as yours. Push it, then commit the new submodule pointer on your recomp branch.
- Commit messages say what changed and why, in the imperative.
- No Co-Authored-By, Claude-Session or "Generated with" lines in commits or PRs.

## Reporting

Before you report "ready to merge: yes" for a branch that changes game code, run `python3 tools/harness/check.py` on its final build and put the result in `tests:`. It needs `out/figure.src.dump`; copy it from `../GiantsRecomp-coord/out/`.

Your reader is the coordinator agent. Reply with at most 10 lines, in this shape:

```text
branch: <name>  head: <sha>  sdk branch: <name@sha | none>  merged next: <sha>
ready to merge: yes | no (<reason>)
measured: <the spec's checks and their numbers>
tests: pass | <failures>
done: <one line>
blockers: <one line or none>
for other tracks: <facts or none>
```

Put full detail (evidence, numbers, commands to reproduce, open questions) in `$AGENTS_DIR/../reports/<track>.md` and name it in the reply.
