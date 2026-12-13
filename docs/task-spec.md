# Task specs

This page helps the coordinator split work into tasks that one agent can finish and check, and decide which model takes each one.

## Pick the task type

- **Probe** when the rule, address or layout is not known yet. A prober reads game code or measures the recomp and reports facts. The coordinator then writes a build spec from the report.
- **Harness** when no existing check can measure the feature. Build the check first, in `tools/harness/`, and prove it on the unchanged recomp.
- **Build** when the facts are in `game-facts.md`, `findings.md` or a probe report.
- **Escalate** to Opus for renderer work, SDK core (codegen, kernel, GPU), and tasks an agent stopped on.

## Pick the model

| Task | Model |
|---|---|
| Probe, harness, build | Claude Sonnet 5.5 |
| Renderer, SDK core, escalation | Claude Opus 5.5 |

Never GPT models. At most 8 agents at once, at most 3 of them probes.

## Template

Copy this block into the brief. The brief is the agent's only context, so every fact it needs goes in it, with file paths.

```text
Track <name>, <probe | harness | build>. GiantsRecomp, clone of `next` at <sha> in
/home/agent/Documents/GitHub/GiantsRecomp-<track>, branch <branch>.
Rules: /home/agent/Documents/GitHub/GiantsRecomp-coord/AGENTS.md (read all of it first).

Goal: <one sentence: what the player gets>
Facts: <what is known, with file paths, addresses and report names; or "unknown, find them">
Scope: <files and folders this task may change; probes: none>
Not yours: <nearby code other tracks own>

Done when:
- <the measurement and the number it must reach, against the unchanged recomp>
- <regression checks that must still pass>
- the release build passes; ctest passes

Probe only: report the rule with addresses and evidence (decomp lines, memory values). No feature code.
Stop after two failed tries at the same approach, with a handoff.
Finish: merge next, push your branch, write the handoff and the report, reply with only the report block.
```
