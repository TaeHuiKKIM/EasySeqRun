# Independent engine review — 2026-11-15

Scope: current unstaged changes over verified HEAD `53f175d494bf92522576d6047850c8724d06e6f1` in `src/runner.c`, `src/parser.c`, `src/cmddb.c`, `src/main.c`, and `tests/hardening_engine.py`. Read source, diff, related runner/CLI/view contracts, plan, and implementer report. No builds, relinks, program runs, full suites, or tmux activity were performed by this reviewer.

## Verdict

No blocking or actionable correctness defect found in the reviewed diff. This is independent static review, not an independent green test run. The implementer report supplies red/green evidence; integration suites remain root-owned.

## Checks

- Parser rejects each zero-word segment; `can_run` stays false and the plan is cleared before CLI execution. Runner separately validates plan/count/argv[0] before creating descriptors, children, or opening files. Output confirmation and command/allow data are untouched by these changes.
- Report pipes are no longer synchronously read before the deadline loop. The parent closes every report writer immediately; the later child closes inherited older report readers. Each report is an atomic small pipe write. Poll and one read per ready stream retain capture fairness; all capture/report descriptor owners are closed on completion/error.
- Pipeline construction failures (pipe/fcntl/fork) kill already-created children, close parent resources, and reap exact created PIDs. Early pipe failure has no children. Recorded descriptor numbers remain historical fields and are not mistaken for live ownership.
- WNOHANG reaping runs even when all output/report descriptors have closed. Deadline expiry kills only unreaped created children; final blocking waits follow kill/completion. Normal uninterruptible-kernel-I/O limitations remain, as acknowledged by the implementer.
- Exec failure stage/errno remains separate from a successfully executed command returning 127. Timeout-pending reports remain unconfirmed. CLI return contract is preserved: valid execution 0 irrespective of child result, rejected analysis 2, bad arguments/data 1, parent setup failure 4.
- Zero-command DB uses existing fail/free path. Numeric parsing checks all ASCII digits, ERANGE, and bounds before narrowing; rejection of signs/whitespace is explicit in implementation and tests.
- Tests exercise observable file preservation, bounded FIFO and EOF/live-child hangs, data and CLI rejection, status classification, repeated descriptor/child cleanup, and concurrent stdout/stderr pressure. Temporary fixture policies do not modify shipped command data. Outer timeout and isolated process-group cleanup prevent hanging regression runs.

## Nonblocking coverage notes

- `tests/hardening_engine.py:90` reaches malformed plans only through the parser. It would still pass if the defensive direct-runner validation at `src/runner.c:300-315` regressed while parser validation stayed correct. A small direct runner API test for NULL plan, invalid ncmds/nwords, and empty argv[0] would improve defense-in-depth coverage if that public guard is considered a maintained contract.
- Partial pipe/fork/fcntl failure cleanup is source-reviewed, not failure-injection tested by the new suite. Do not describe those exceptional OS paths as dynamically verified.
- Existing `read_exec_report` EOF convention cannot prove exec happened if an external signal kills a child before exec; this ambiguity predates this change. The new ESR timeout path avoids claiming success for pending reports. This is not a new blocker.

The known report-fd lifetime wording change in `view.c` is already assigned to root per implementer report; ensure final explanatory text matches concurrent report lifetimes.
