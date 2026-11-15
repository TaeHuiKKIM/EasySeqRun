# Task 1 engine/data hardening report

- Date: 2026-11-15; baseline supplied by root: main `53f175d`.
- Implementer/verifier: Codex engine sub-agent. No human contribution or native Ubuntu IME verification claimed.
- Scope owned: `src/runner.c`, `src/parser.c`, `src/cmddb.c`, `src/main.c`, new `tests/hardening_engine.py`. No stage/commit/push, command data, allow policy, headers, or other source files changed by this agent.

## Root causes and implementation

- **F01:** segment token presence did not ensure an actual command word. Parser now rejects every zero-word segment, including either side of a pipe and redirection-only input. Runner independently rejects NULL/empty/out-of-bounds command/word-count plans before making any pipe, child, or file change.
- **F02:** parent synchronously read the exec report while a child could block opening a FIFO. Parent now forks the complete pipeline without waiting for reports, closes its output/link write ends, and polls report and capture pipes together. Report writer retains CLOEXEC; both fcntl failures now trigger setup cleanup. Later children close inherited prior report readers before setup.
- **F09:** output EOF previously led directly to blocking waitpid. The shared deadline now monitors pipe/report readiness and each exact child PID with WNOHANG. A 20ms maximum poll wait also detects children that close stdout/stderr before exiting. Deadline expiry sets timed_out, sends SIGKILL to unreaped created children, closes parent-owned descriptors, and waits/reaps every created child. No threads, dependencies, shell execution, or new process-group killing in the product.
- Exec failure reports retain stage/errno and remain distinct from successfully exec'd programs returning 127. Child report writes retry EINTR. Pending reports remain EXEC_UNCONFIRMED on timeout rather than incorrectly claiming exec success.
- Capture still reads one READ_CHUNK per ready stream per poll round, retains existing stdout/stderr caps, drains excess data, and records original byte/newline counts. Historical fd fields remain records, separate from live owned descriptors.
- **F08:** command DB with zero `[command]` blocks now fails in loader, before check/UI dispatch, using existing error/free path.
- **F10:** replace atoi with full-string ASCII-decimal plus strtol/ERANGE and range checks. Empty input, fractional/trailing junk, signs, surrounding whitespace, overflow, zero and out-of-range values fail; accepted bounds remain timeout 1..600 and repeat 1..10000. This explicitly narrows old acceptance of `+1`/spaces; root informed.

## Test-first evidence

1. Added bounded real CLI regressions using TemporaryDirectory fixtures, an isolated compiled helper, per-invocation new session/process group, outer communicate timeout, and cleanup restricted to that created group. No default data/allow modifications. Core dumps disabled for malformed baseline commands.
2. Executed baseline against existing `/src/esr` before production changes: `python3 tests/hardening_engine.py` in running Ubuntu Docker `esr-ui-qa` (bind `/src`). Saved `/tmp/hardening-engine-red.log`: **6 groups, 28 expected subcase failures, 16.227s**. Failures confirm malformed segments, FIFO and EOF-live child deadlines, empty DB and malformed numbers. Existing behavior compatibility group passed.
3. Changed production sources.
4. Coordinated with root to ensure root UI baseline process finished before building. Ran **normal** `make esr`, not clean or -B; saved `/tmp/hardening-engine-build.log`, exit 0, no compiler warnings.
5. Re-ran same regression: saved `/tmp/hardening-engine-green.log`: **6/6 groups pass, 6.446s**.

Groups cover redirection-only input/output/append and pipe sides without file creation/truncation; FIFO preparation timeout single/pipe; output EOF before long-lived child single/either pipeline position; empty/comment-only/keyword-only DB; malformed decimal/range/overflow and both valid endpoints; repeated real exit127 vs exec-not-found; 320KiB stdout+stderr pressure through pipeline; missing input report; fd equality and no remaining children.

Product CLI contract preserved: valid runner execution returns 0 even for child exec error, nonzero exit, signal or timeout; malformed analysis returns 2; bad CLI/data returns 1; parent setup failure remains -1 to caller/CLI4. No change to confirmation or raw output policy.

## Review / integration notes

- Root was asked to update `view.c`'s historical statement that exec report pipes close immediately and therefore reuse numbers. Concurrent report readers now remain open until the poll loop consumes each report. Root owns view/docs/README.
- Full existing `make test` and other UI suites are deferred to root integration to avoid overlapping build/signal/UI tests. This agent has not claimed those suites passed.
- Review focused on report writer/read inheritance, partial pipe/fork/fcntl setup failures, timeout report state, exact child waits, capture fairness and descriptor ownership. Hostile kernel uninterruptible I/O cannot guarantee an absolute return-time after SIGKILL; this is a usual OS limitation, not a new claim.
- Timeout behavior was exercised with isolated helper programs, not claimed for all user commands/devices/filesystems. Direct malicious C API structures beyond count/empty-command validation are outside the regression suite.

## Follow-up direct API guard coverage

- Independent review found no blocker but requested coverage that bypasses parser validation. Added `test_direct_runner_rejects_malformed_plans_before_side_effects` to the existing regression file; production sources unchanged.
- The new method compiles a temporary helper directly against `src/runner.c` and `src/util.c`, without make/relink of `esr`. Nine cases: NULL plan, zero/excess/negative command count, zero/excess first-command words, empty argv0, timeout 0, and second command with zero words. Every case asserts runner return -1, setup_failed plus message, unchanged output file, stable fd count, no created/remaining child.
- Ran only the new method while root integration suites remained active, using its own temporary directory/process group: **1/1 group PASS, nine cases, 1.635s**, no compile warnings. Evidence `/tmp/hardening-engine-guard.log`. Earlier six-group RED/GREEN logs remain unchanged; the full engine script now contains seven groups for the next integrated run.
