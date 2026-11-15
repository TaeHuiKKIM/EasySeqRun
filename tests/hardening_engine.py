#!/usr/bin/env python3
"""Bounded engine/CLI regressions for F01/F02/F08/F09/F10; fixtures stay temporary."""
import os
from pathlib import Path
import re
import resource
import signal
import subprocess
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
ESR = ROOT / "esr"
resource.setrlimit(resource.RLIMIT_CORE, (0, 0))


class EngineHardening(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix="esr-hardening-engine-")
        cls.work = Path(cls.tmp.name)
        cls.env = dict(os.environ, LC_ALL="C.UTF-8",
                       PATH=str(cls.work) + os.pathsep + os.environ["PATH"])
        source = cls.work / "helper.c"
        source.write_text(r'''#include <unistd.h>
#include <string.h>
int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "close")) {
        close(1); close(2); sleep(10); return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "exit127")) return 127;
    if (argc > 1 && !strcmp(argv[1], "both")) {
        char b[4096]; memset(b, 'x', sizeof b);
        for (int i = 0; i < 80; i++) {
            if (write(1, b, sizeof b) != sizeof b) return 1;
            if (write(2, b, sizeof b) != sizeof b) return 1;
        }
    }
    return 0;
}
''')
        subprocess.run(["gcc", "-Wall", "-Wextra", str(source), "-o",
                        str(cls.work / "esr_hardening_helper")],
                       check=True, capture_output=True, timeout=10)
        cls.allow = cls.work / "allow.txt"
        cls.allow.write_text((ROOT / "data/allow.txt").read_text()
                             + "\nesr_hardening_helper safe\nesr_missing_hardening safe\n")
        (cls.work / "input.txt").write_text("PRESERVE_INPUT\n")
        os.mkfifo(cls.work / "fifo")

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_esr(self, *args, limit=3):
        started = time.monotonic()
        proc = subprocess.Popen([str(ESR), "-a", str(self.allow), *args],
                                cwd=self.work, env=self.env,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                text=True, start_new_session=True)
        expired = False
        try:
            out, err = proc.communicate(timeout=limit)
        except subprocess.TimeoutExpired:
            expired = True
            os.killpg(proc.pid, signal.SIGKILL)
            out, err = proc.communicate(timeout=2)
        finally:
            # Only the process group created for this invocation is ever killed.
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
        return proc.returncode, out + err, time.monotonic() - started, expired

    def assert_clean(self, output):
        match = re.search(r"실행 전 (\d+)개, 실행 후 (\d+)개", output)
        self.assertIsNotNone(match, output[-3000:])
        self.assertEqual(match.group(1), match.group(2), output[-3000:])
        self.assertIn("회수하지 않은 자식: 없음", output)

    def test_direct_runner_rejects_malformed_plans_before_side_effects(self):
        source = self.work / "runner_guard.c"
        source.write_text(r'''#include "runner.h"
#include "util.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
int main(void) {
    for (int which = 0; which < 9; which++) {
        ExecPlan plan;
        RunResult result;
        memset(&plan, 0, sizeof plan);
        plan.ncmds = 1;
        plan.nwords[0] = 1;
        strcpy(plan.words[0][0], "echo");
        strcpy(plan.out_file, "runner-guard-target.txt");
        const ExecPlan *input = &plan;
        int timeout = 1;
        switch (which) {
        case 0: input = NULL; break;
        case 1: plan.ncmds = 0; break;
        case 2: plan.ncmds = MAX_PIPELINE_CMDS + 1; break;
        case 3: plan.nwords[0] = 0; break;
        case 4: plan.nwords[0] = MAX_WORDS_PER_CMD + 1; break;
        case 5: plan.words[0][0][0] = '\0'; break;
        case 6: timeout = 0; break;
        case 7: plan.ncmds = -1; break;
        case 8: plan.ncmds = 2; break; /* second command has zero words */
        }
        int before = count_open_fds();
        int rc = runner_run(input, timeout, &result);
        int after = count_open_fds();
        if (rc != -1 || !result.setup_failed || !result.setup_error[0] ||
            before < 0 || before != after) {
            fprintf(stderr, "guard case %d: rc=%d setup_failed=%d fd=%d/%d\n",
                    which, rc, result.setup_failed, before, after);
            return 1;
        }
        for (int i = 0; i < MAX_PIPELINE_CMDS; i++) {
            if (result.proc[i].pid > 0) {
                fprintf(stderr, "guard case %d created a child\n", which);
                return 1;
            }
        }
        int status;
        errno = 0;
        if (waitpid(-1, &status, WNOHANG) != -1 || errno != ECHILD) {
            fprintf(stderr, "guard case %d left a child\n", which);
            return 1;
        }
        char contents[64] = {0};
        FILE *target = fopen(plan.out_file, "r");
        if (!target || !fgets(contents, sizeof contents, target)) return 1;
        fclose(target);
        if (strcmp(contents, "PRESERVE_RUNNER_TARGET\n")) {
            fprintf(stderr, "guard case %d changed output file\n", which);
            return 1;
        }
        runner_free(&result);
    }
    puts("PASS direct runner guard: 9 malformed plans, no side effects");
    return 0;
}
''')
        target = self.work / "runner-guard-target.txt"
        target.write_text("PRESERVE_RUNNER_TARGET\n")
        binary = self.work / "runner_guard"
        compiled = subprocess.run(
            ["gcc", "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Wformat=2",
             "-Wpedantic", "-D_DEFAULT_SOURCE", "-D_XOPEN_SOURCE=600", "-I", str(ROOT / "src"),
             str(source), str(ROOT / "src/runner.c"), str(ROOT / "src/util.c"),
             "-o", str(binary)], capture_output=True, text=True, timeout=15)
        self.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
        self.assertEqual(compiled.stderr, "", compiled.stderr)
        proc = subprocess.Popen([str(binary)], cwd=self.work, env=self.env,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                text=True, start_new_session=True)
        try:
            out, err = proc.communicate(timeout=3)
        finally:
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            proc.communicate(timeout=2)
        self.assertEqual(proc.returncode, 0, out + err)
        self.assertIn("9 malformed plans, no side effects", out)
        self.assertEqual(target.read_text(), "PRESERVE_RUNNER_TARGET\n")

    def test_redirect_without_command_never_changes_files(self):
        for cmd in ("< input.txt", "> target.txt", ">> target.txt",
                    "< input.txt > target.txt", "< input.txt | wc -l",
                    "echo value | > target.txt", "echo value | >> target.txt"):
            with self.subTest(cmd=cmd):
                target = self.work / "target.txt"
                target.write_text("PRESERVE_TARGET\n")
                rc, output, _, expired = self.run_esr("--yes", "--run", cmd)
                self.assertFalse(expired)
                self.assertEqual(rc, 2, output[-2500:])
                self.assertEqual(target.read_text(), "PRESERVE_TARGET\n")
                self.assertEqual((self.work / "input.txt").read_text(), "PRESERVE_INPUT\n")
        new_target = self.work / "must-not-exist.txt"
        rc, output, _, _ = self.run_esr("--yes", "--run", "> must-not-exist.txt")
        self.assertEqual(rc, 2, output)
        self.assertFalse(new_target.exists())

    def test_fifo_preexec_obeys_deadline(self):
        for cmd in ("cat < fifo", "cat < fifo | wc -l"):
            with self.subTest(cmd=cmd):
                rc, output, elapsed, expired = self.run_esr("-t", "1", "--run", cmd)
                self.assertFalse(expired, "pre-exec open bypassed ESR deadline")
                self.assertEqual(rc, 0, output)
                self.assertLess(elapsed, 2.5)
                self.assertIn("시간 제한", output)
                self.assertIn("SIGKILL", output)
                self.assert_clean(output)

    def test_eof_does_not_disable_child_deadline(self):
        for cmd in ("esr_hardening_helper close",
                    "esr_hardening_helper close | wc -l",
                    "echo value | esr_hardening_helper close"):
            with self.subTest(cmd=cmd):
                rc, output, elapsed, expired = self.run_esr("-t", "1", "--run", cmd)
                self.assertFalse(expired, "capture EOF bypassed ESR deadline")
                self.assertEqual(rc, 0, output)
                self.assertLess(elapsed, 2.5)
                self.assertIn("시간 제한", output)
                self.assertIn("SIGKILL", output)
                self.assert_clean(output)

    def test_empty_command_database_is_rejected(self):
        data = self.work / "empty-data"
        data.mkdir(exist_ok=True)
        for contents in ("", "# no commands\n", "[keyword 빈목록]\nnote = no commands\n"):
            with self.subTest(contents=contents):
                (data / "commands.txt").write_text(contents)
                rc, output, _, expired = self.run_esr("-d", str(data), "--check")
                self.assertFalse(expired)
                self.assertEqual(rc, 1, output)
                self.assertIn("명령어 데이터 오류", output)
                self.assertIn("명령", output)

    def test_cli_numbers_require_whole_decimal_in_range(self):
        for flag, maximum in (("-t", 600), ("--repeat", 10000)):
            for value in ("1junk", "1.9", "2junk", "0", "-1", str(maximum + 1),
                          "999999999999999999999999999999", "", " 1", "+1", "1 "):
                with self.subTest(flag=flag, value=value):
                    rc, output, _, _ = self.run_esr(flag, value, "--check")
                    self.assertEqual(rc, 1, output)
            for value in ("1", str(maximum)):
                with self.subTest(flag=flag, accepted=value):
                    rc, output, _, _ = self.run_esr(flag, value, "--check")
                    self.assertEqual(rc, 0, output)

    def test_exec_errors_exit127_fair_capture_and_cleanup_stay_distinct(self):
        rc, output, _, expired = self.run_esr("--repeat", "5", "--run",
                                            "esr_hardening_helper exit127")
        self.assertFalse(expired)
        self.assertEqual(rc, 0, output)
        self.assertIn("종료 코드 127", output)
        self.assertIn("성공했다고 판단", output)
        self.assert_clean(output)
        rc, output, _, _ = self.run_esr("--repeat", "5", "--run", "esr_missing_hardening")
        self.assertEqual(rc, 0, output)
        self.assertIn("execvp", output)
        self.assertIn("실패", output)
        self.assert_clean(output)
        rc, output, _, expired = self.run_esr("--repeat", "3", "--run",
                                            "esr_hardening_helper both | wc -c")
        self.assertFalse(expired, "stdout/stderr capture starved")
        self.assertEqual(rc, 0, output[-3000:])
        self.assertIn("327680", output)
        self.assert_clean(output)
        rc, output, _, _ = self.run_esr("--run", "cat < missing-input.txt")
        self.assertEqual(rc, 0, output)
        self.assertIn("입력 파일 열기", output)
        self.assertIn("종료 코드 1", output)
        self.assert_clean(output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
