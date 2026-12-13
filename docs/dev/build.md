# Build and test notes

See also: `docs/dev/development.md` (building from source), `docs/dev/releasing.md` (cutting a release).

Codegen fixes needed to recompile `default.xex`, and how the project is tested.

## Codegen fixes (`config/default.toml`)

Recompiling `default.xex` needs a handful of manual corrections, recorded as `[functions]` and
`[switch_tables]` entries in `config/default.toml`:

- **`[functions]`**: tiny functions reached only through a virtual-table call (a `bctr` indirect
  branch) aren't split from the function before them by ReXGlue's codegen, since it only splits on
  `blr` and tail-call `b`. Each entry pins one such function's start address and size so it's
  registered on its own instead of folded into its neighbor.
- **`[switch_tables]`**: a few jump tables (in the game's bit-stream decoder) have no bounds check
  before the indirect branch, so the analyzer under-counts their entries from the branch pattern
  alone. Each entry gives the real entry count for one table's address.
- **`[functions]` without a size**: nine starts the analyzer put one instruction late. A call to
  one of them stopped the game with "invalid or unregistered function".
- **`setjmp_address` / `longjmp_address`**: the CRT's setjmp and longjmp. Codegen turns calls to
  them into host setjmp/longjmp, so a longjmp restores the guest registers.
- **`[[midasm_hook]]`**: native code that runs at a guest address. `NullWorldQueryHook`
  (`src/hooks/world_query_hook.cpp`) stops a crash while a Heroic Challenge loads.

All are keyed by guest address and are specific to this build of `default.xex`, which is why the
SHA-256 check at startup (`src/app/xex_verify.cpp`) exists.

## Testing

The portal emulation (`thirdparty/skylanders-portal`) has no dependency on ReXGlue or the game, so
it's covered by its own plain-`main` unit tests, built with this project (run with
`ctest --test-dir out/build/<preset>` or `just test-debug`/`test-release`): figure encode/decode
round-trips, the catalog scanner, the `SoftwarePortal` protocol state machine driven by scripted
report sequences, and Xbox frame conversion. `tests/` holds this project's own tests (XEX
verification). Anything needing a real game dump,
a real figure, or real USB hardware is exercised by hand and is not part of the automated suite.

`xex_check_cli_argv` tests non-ASCII paths on the Windows command line. It runs only on Windows; on
Linux it prints "skipped" and passes, so a Linux ctest pass does not cover it.
