# Independent hardening review

- Reviewed baseline: 53f175d, current unstaged production diff and new hardening tests (2026-11-15).
- Scope: F01-F13 source changes, integration with existing simplified UI, parser/builder contracts, and runner cleanup/deadline paths. F14 README and final screenshots/docs remain parent-owned follow-up work.
- Method: independent source/test inspection; no build, ESR process, terminal test, or tmux session started because the full regression suite was running. Runtime outcomes supplied by the parent are not presented as independent execution evidence.

## Actionable finding

### P2: Explicit search command loses priority when opening options

Location: `src/ui.c:1296-1298` (before review fix).

`picker_open()` first chooses `app.detail_cmdline`, but the next condition replaces it with any unchanged, analyzed single command whose name matches the detail page. An old `echo old` analysis therefore overrides a subsequently selected search result such as `echo 추가한줄 >> memo.txt` from `이어 쓰기`. The option picker edits the old command, and applying it silently loses the newly selected append operation. This is a remaining F05 context defect, not a request to support redirections in the option builder.

Suggested correction: only use the analyzed-current-command fallback when there is no explicit `detail_cmdline`. Keep exact-name searches importing current custom arguments, while explicit keyword examples take priority. If that explicit example contains a pipe or redirection, retain the existing visible refusal and leave it available through `이 명령 사용`.

Required regression: seed an analyzed `echo old`, select `이어 쓰기` through search/detail, try options, verify refusal preserves selected append context, and verify `이 명령 사용` still loads the full append command. Also cover a supported same-name keyword example with different arguments, plus the existing exact-name `head -12 input.txt` import case.

Parent acknowledged the issue and is preparing a RED/GREEN test and correction. Final verification of that correction is pending.

## Other reviewed areas

No additional blocking defect found in inspected code:

- `doc_copy_line()` copies text before any destination reallocation, preserves style/continuation indent/selection metadata, and bypasses the 2048-byte printf buffer in the simplified result path. Output remains sanitized upstream. The inspected run/result code does not feed copied output through `space_paragraphs()` afterward.
- Numeric shorthand import is gated by `numeric_opt` and all-digit suffix, moves `-n` to the latest option position, and preserves operands and the existing echo suffix rule. Failed import exits the picker with an explanation and does not rewrite the run editor.
- Stale flow suppression runs on entering the flow screen and toggling its detail mode; new analysis rebuilds it. Both keyboard and mouse tab/navigation paths use the same transition helper.
- Confirmation scroll dispatch follows the small-screen guard and mouse path and precedes approval keys. It only consumes function scroll keys; y/n/Esc/Ctrl+C behavior remains reachable. Existing hidden-confirmation suppression remains intact.
- Empty query clears search state, selection, document, and tutorial search step. F3 activation now matches the visible option button condition.
- The runner validates command count/word count/first command word before pipe/fork/open side effects. Exec-report pipes are polled alongside capture pipes, inherited prior read ends are closed in children, and the monotonic deadline remains active after output EOF. Early setup errors close descriptors and kill/reap created children. Exit 127 remains distinguishable from exec failure.
- CLI integer parsing requires full decimal consumption with overflow and range checks; empty command databases are rejected in the shared loader.

## Boundaries

Already documented limitations were not reclassified as new regressions: arbitrary shell syntax/quoted filenames, pipeline/redirection editing in the single-command option builder, command-specific option-combination semantics, execution-time keyboard cancellation, and deferred signal handling. This review does not establish native Ubuntu IME behavior, screenshot correctness, or final remote/deployment state.

## Closure review (2026-11-15)

The P2 finding above is closed by independent inspection of the final source and extended test: `src/ui.c:1297` now permits the analyzed-input fallback only when `!app.detail_cmdline[0]`. Explicit search examples consequently win, unsupported append syntax reaches the visible import-refusal path, and exact-name searches retain the existing custom-input fallback. The new F05 scenario covers stale `echo old` versus selected append intent, preserving the full primary command, catalog reset, and a supported `wc -w input.txt` keyword example overriding prior `wc -l old.txt`. F04 still covers exact-name numeric head import and failed-import editor preservation.

The parent reports the targeted context test changed from RED (1 FAIL, `/tmp/hardening-context-red.log`) to GREEN (1 PASS, `/tmp/hardening-context-green.log`) and F04 remains passing. These are parent-run results; this closure independently verifies the changed source and test assertions without starting competing test processes.

Conclusion: no remaining blocker found in the reviewed production hardening diff. Final whole-suite outcome, README/docs/screenshots, and publication checks remain separate parent-owned verification.
