"""Tests of review-gate.py (pure functions only, no git or gh call).

Run from the repository root: python3 -I -m unittest discover -s .claude/hooks -v
"""
import contextlib
import importlib.util
import io
import json
import os
import subprocess
import tempfile
import unittest
from unittest import mock

_SPEC = importlib.util.spec_from_file_location(
    "review_gate", os.path.join(os.path.dirname(os.path.abspath(__file__)), "review-gate.py"))
gate = importlib.util.module_from_spec(_SPEC)
_SPEC.loader.exec_module(gate)


def creates(command, cwd=None):
    return bool(gate.pr_creations(command, cwd))


class CommandDetection(unittest.TestCase):
    def test_plain_and_prefixed_commands_are_detected(self):
        for command in (
            "gh pr create --base dev --fill",
            "cd repo && gh pr create",
            "GH_TOKEN=x gh pr create",
            "gh -R Zargith/Scratch2Arduino pr create",
            "gh pr new --fill",
            "/usr/bin/gh pr create",
            "command gh pr create",
            "sudo -u me gh pr create",
            "env A=1 gh pr create",
            "timeout 30 gh pr create",
            "echo dev | xargs -I{} gh pr create --base {}",
            "git push && gh pr create \\\n  --base dev",
            "url=$(gh pr create --fill)",
            'echo "$(gh pr create --fill)"',
            "echo `gh pr create`",
            "if true; then gh pr create; fi",
        ):
            with self.subTest(command=command):
                self.assertTrue(creates(command))

    def test_shell_wrappers_and_eval_are_detected(self):
        for command in (
            'bash -c "gh pr create --base dev"',
            "sh -c 'cd x; gh pr create'",
            "bash -lc 'gh pr create'",
            'eval "gh pr create"',
            "bash <<'EOF'\ngh pr create --base dev\nEOF",
            'bash <<< "gh pr create"',
        ):
            with self.subTest(command=command):
                self.assertTrue(creates(command))

    def test_api_calls_that_create_a_pull_request_are_detected(self):
        for command in (
            "gh api repos/o/r/pulls -X POST -f title=t -f head=b -f base=dev",
            "gh api --method POST /repos/o/r/pulls",
            "gh api repos/o/r/pulls -f title=t",
            "gh api graphql -f query='mutation { createPullRequest(input: {}) { pullRequest { url } } }'",
        ):
            with self.subTest(command=command):
                self.assertTrue(creates(command))

    def test_text_that_only_mentions_the_command_is_ignored(self):
        for command in (
            'git commit -m "gh pr create is guarded"',
            "echo 'gh pr create'",
            "cat > notes.md <<'EOF'\ngh pr create --base dev\nEOF",
            "cat <<EOF | tee x\ngh pr create\nEOF\necho done",
            "# gh pr create\nls",
            "gh pr list",
            "gh pr view 12 --json body",
            "gh api repos/o/r/pulls",
            "gh api repos/o/r/pulls/3/comments -f body=x",
            "command -v gh",
            "grep -n 'gh pr create' file",
            "git log >out 2>&1",
        ):
            with self.subTest(command=command):
                self.assertFalse(creates(command))

    def test_wrapper_script_is_read(self):
        with tempfile.TemporaryDirectory() as folder:
            with open(os.path.join(folder, "open-pr.sh"), "w") as f:
                f.write("#!/bin/sh\ngh pr create --base dev\n")
            self.assertTrue(creates("bash open-pr.sh", folder))
            self.assertTrue(creates("./open-pr.sh", folder))
            self.assertFalse(creates("bash missing.sh", folder))

    def test_target_branches_are_read_from_the_arguments(self):
        self.assertEqual(gate.pr_target(["pr", "create", "--base", "dev"]), ("dev", None))
        self.assertEqual(gate.pr_target(["pr", "create", "-B", "main", "-H", "dev"]), ("main", "dev"))
        self.assertEqual(gate.pr_target(["pr", "create", "--base=dev"]), ("dev", None))
        self.assertEqual(gate.pr_target(["api", "repos/o/r/pulls", "-f", "base=dev", "-f", "head=x"]), ("dev", "x"))
        self.assertEqual(gate.pr_target(["pr", "create", "--fill"]), (None, None))

    def test_flags_after_a_heredoc_body_are_kept(self):
        for body in ("don't break", "fix :( sad", "a ) b", "quote \" here", "# not a comment"):
            command = "gh pr create --title t --body \"$(cat <<'EOF'\n" + body + "\nEOF\n)\" --base dev"
            with self.subTest(body=body):
                found = gate.pr_creations(command)
                self.assertEqual(len(found), 1)
                self.assertEqual(gate.pr_target(found[0]), ("dev", None))

    def test_api_header_is_not_the_head(self):
        args = gate.pr_creations('gh api repos/o/r/pulls -f base=dev -f head=fix/1 '
                                 '-H "Accept: application/vnd.github+json"')[0]
        self.assertEqual(gate.pr_target(args), ("dev", "fix/1"))
        args = gate.pr_creations("gh api repos/o/r/pulls -X POST -H 'X: y'")[0]
        self.assertEqual(gate.pr_target(args), (None, None))

    def test_short_flag_clusters(self):
        self.assertEqual(gate.pr_target(["pr", "create", "-fB", "dev"]), ("dev", None))
        self.assertEqual(gate.pr_target(["pr", "create", "-Bdev", "-dH", "fix/1"]), ("dev", "fix/1"))
        self.assertEqual(gate.pr_target(["pr", "create", "-t", "-B x"]), (None, None))

    def test_branch_names_given_to_git_are_checked(self):
        for name in ("dev", "fix/318-review-gate", "release/1.3.4"):
            self.assertTrue(gate.valid_ref(name), name)
        for name in ("--output=/tmp/x", "-x", "a..b", "", None, "a b", "main;rm"):
            self.assertFalse(gate.valid_ref(name), name)

    def test_cd_targets(self):
        self.assertEqual(gate.cd_targets('cd "/a b" && gh pr create'), ["/a b"])


class BaseDetection(unittest.TestCase):
    def test_explicit_base_wins(self):
        self.assertEqual(gate.choose_base("dev", "x", [("origin/HEAD", lambda: "origin/main")]), ("dev", "--base"))

    def test_sources_are_asked_in_order(self):
        asked = []

        def source(name, value):
            return name, lambda: asked.append(name) or value

        base = gate.choose_base(None, "fix/1", [source("origin/HEAD", None), source("gh repo view", "main"),
                                                source("upstream", "origin/dev")])
        self.assertEqual(base, ("main", "gh repo view"))
        self.assertEqual(asked, ["origin/HEAD", "gh repo view"])

    def test_upstream_of_the_branch_itself_is_not_a_base(self):
        sources = [("upstream", lambda: "origin/fix/1")]
        self.assertEqual(gate.choose_base(None, "fix/1", sources), (None, None))
        self.assertEqual(gate.choose_base(None, "fix/1", [("upstream", lambda: "origin/dev")]), ("dev", "upstream"))

    def test_unknown_base_is_never_main(self):
        self.assertEqual(gate.choose_base(None, "fix/1", [("origin/HEAD", lambda: None)]), (None, None))
        empty = [("origin/HEAD", lambda: None), ("gh repo view", lambda: ""), ("upstream", lambda: None)]
        self.assertEqual(gate.choose_base(None, "fix/1", empty), (None, None))

    def test_origin_prefix_is_removed(self):
        self.assertEqual(gate.choose_base(None, "x", [("origin/HEAD", lambda: "origin/main")]), ("main", "origin/HEAD"))


class Classification(unittest.TestCase):
    def agents(self, files, release=False, text_files=()):
        return set(gate.required_agents(files, release, text_files))

    def test_release_needs_only_the_security_review(self):
        self.assertEqual(self.agents(["core/src/a.cpp", "README.md"], release=True), {"ecc:security-reviewer"})

    def test_cpp_everywhere_and_cmake(self):
        for f in ("core/src/a.cpp", "apps/webview/bridge/bridge.hpp", "firmware/live/live.ino",
                  "tools/s2a-cli/main.cpp", "CMakeLists.txt", "cmake/S2AFrontend.cmake",
                  "cmake/S2AUninstall.cmake.in", "cmake/S2AEmbeddedResources.cpp.in",
                  "installer/windows/board-packages.cmake", "CMakePresets.json"):
            with self.subTest(file=f):
                self.assertIn("ecc:cpp-reviewer", self.agents([f, "docs/x.md"]))

    def test_other_groups(self):
        self.assertEqual(self.agents(["frontend/src/app.tsx", "docs/x.md"]), {"ecc:typescript-reviewer"})
        self.assertEqual(self.agents(["tools/wiring/wiring.py", "docs/x.md"]), {"ecc:python-reviewer"})
        self.assertEqual(self.agents([".claude/hooks/review-gate.py", "docs/x.md"]), {"ecc:python-reviewer"})
        for f in ("Makefile", "Scratch2Arduino_installer.sh", "installer/windows/scratch2arduino.iss",
                  "installer/windows/build-and-install.ps1", "tools/ci/version.sh"):
            with self.subTest(file=f):
                self.assertEqual(self.agents([f, "docs/x.md"]), {"ecc:code-reviewer"})
        self.assertEqual(self.agents([".github/workflows/ci.yml", "docs/x.md"]), {"ecc:security-reviewer"})

    def test_visible_texts(self):
        self.assertIn("ecc:i18n-sync", self.agents(["resources/i18n/fr.json"]))
        self.assertIn("ecc:i18n-sync", self.agents(["blocks/catalog/io.json"]))
        self.assertIn("ecc:i18n-sync", self.agents(["frontend/src/i18n.ts"]))
        iss = "installer/windows/scratch2arduino.iss"
        self.assertIn("ecc:i18n-sync", self.agents([iss], text_files=[iss]))
        self.assertNotIn("ecc:i18n-sync", self.agents([iss]))

    def test_only_real_docs_satisfy_the_doc_rule(self):
        self.assertIn("ecc:doc-updater", self.agents(["core/a.cpp", "graphify-out/GRAPH_REPORT.md"]))
        self.assertIn("ecc:doc-updater", self.agents(["core/a.cpp", ".claude/rules/cpp/patterns.md"]))
        for doc in ("docs/roadmap.md", "README.md", "apps/webview/README.md", "CONTRIBUTING.md"):
            with self.subTest(doc=doc):
                self.assertNotIn("ecc:doc-updater", self.agents(["core/a.cpp", doc]))

    def test_claude_md_alone_is_not_a_doc(self):
        self.assertIn("ecc:doc-updater", self.agents(["core/a.cpp", "CLAUDE.md"]))

    def test_unclassified_files_need_nothing(self):
        self.assertEqual(self.agents(["examples/blink.s2a", "graphify-out/graph.json"]), set())

    def test_visible_text_files_from_a_diff(self):
        diff = "\n".join([
            "diff --git a/installer/windows/scratch2arduino.iss b/installer/windows/scratch2arduino.iss",
            "+++ b/installer/windows/scratch2arduino.iss",
            "+french.NewText=Bonjour",
            "+++ b/apps/webview/bridge/bridge.cpp",
            '+    throw UserError{tr("error.new", language)};',
            "+++ b/apps/webview/src/main.cpp",
            "+    int x = 0;",
            "+++ /dev/null",
            "+french.Gone=x",
        ])
        self.assertEqual(gate.visible_text_files(diff),
                         ["installer/windows/scratch2arduino.iss", "apps/webview/bridge/bridge.cpp"])


def entry(kind, content, **extra):
    return json.dumps({"type": kind, "message": {"content": content}, **extra})


def use(tool_id, name, **args):
    return entry("assistant", [{"type": "tool_use", "id": tool_id, "name": name, "input": args}])


def result(tool_id, error=False):
    return entry("user", [{"type": "tool_result", "tool_use_id": tool_id, "is_error": error, "content": "x"}])


class TranscriptOrdering(unittest.TestCase):
    repo = "/repo"

    def missing(self, lines, files):
        edits, agents = gate.read_transcript(lines)
        return gate.missing_reviews(gate.required_agents(files, False), edits, agents, self.repo)

    def test_review_after_the_last_edit_counts(self):
        lines = [use("1", "Edit", file_path="/repo/core/a.cpp"), result("1"),
                 use("2", "Agent", subagent_type="ecc:cpp-reviewer"), result("2")]
        self.assertEqual(self.missing(lines, ["core/a.cpp", "docs/x.md"]), {})

    def test_review_before_an_edit_of_its_files_does_not_count(self):
        lines = [use("2", "Agent", subagent_type="ecc:cpp-reviewer"), result("2"),
                 use("1", "Edit", file_path="/repo/core/a.cpp"), result("1")]
        self.assertIn("relancer", self.missing(lines, ["core/a.cpp", "docs/x.md"])["ecc:cpp-reviewer"])

    def test_edit_of_other_files_keeps_the_review(self):
        lines = [use("2", "Agent", subagent_type="ecc:cpp-reviewer"), result("2"),
                 use("1", "Edit", file_path="/repo/docs/x.md"), result("1"),
                 use("3", "Write", file_path="/tmp/notes.txt"), result("3")]
        self.assertEqual(self.missing(lines, ["core/a.cpp", "docs/x.md"]), {})

    def test_refused_edit_is_not_an_edit(self):
        lines = [use("2", "Agent", subagent_type="ecc:cpp-reviewer"), result("2"),
                 use("1", "Edit", file_path="/repo/core/a.cpp"), result("1", error=True)]
        self.assertEqual(self.missing(lines, ["core/a.cpp", "docs/x.md"]), {})

    def test_failed_agent_does_not_count(self):
        lines = [use("2", "Agent", subagent_type="ecc:cpp-reviewer"), result("2", error=True)]
        self.assertIn("ecc:cpp-reviewer", self.missing(lines, ["core/a.cpp", "docs/x.md"]))

    def test_background_agent_that_failed_does_not_count(self):
        note = "<task-notification>\n<tool-use-id>2</tool-use-id>\n<status>failed</status>\n</task-notification>"
        lines = [use("2", "Agent", subagent_type="ecc:cpp-reviewer"), result("2"), entry("user", note)]
        self.assertIn("ecc:cpp-reviewer", self.missing(lines, ["core/a.cpp", "docs/x.md"]))
        done = note.replace("failed", "completed")
        lines[-1] = entry("user", done)
        self.assertEqual(self.missing(lines, ["core/a.cpp", "docs/x.md"]), {})

    def test_background_agent_counts_once_completed(self):
        launched = json.dumps({"type": "user", "toolUseResult": {"status": "async_launched", "isAsync": True},
                               "message": {"content": [{"type": "tool_result", "tool_use_id": "2", "content": "x"}]}})
        lines = [use("2", "Agent", subagent_type="ecc:cpp-reviewer"), launched]
        self.assertIn("pas encore", self.missing(lines, ["core/a.cpp", "docs/x.md"])["ecc:cpp-reviewer"])
        note = "<task-notification>\n<tool-use-id>2</tool-use-id>\n<status>completed</status>\n</task-notification>"
        self.assertEqual(self.missing([*lines, entry("user", note)], ["core/a.cpp", "docs/x.md"]), {})

    def test_background_agent_completed_in_a_queued_command_attachment(self):
        # The form Claude Code writes the notification in: an "attachment" entry, text in "prompt".
        launched = json.dumps({"type": "user", "toolUseResult": {"status": "async_launched", "isAsync": True},
                               "message": {"content": [{"type": "tool_result", "tool_use_id": "2", "content": "x"}]}})
        note = "<task-notification>\n<tool-use-id>2</tool-use-id>\n<status>completed</status>\n</task-notification>"
        attachment = json.dumps({"type": "attachment", "isSidechain": False,
                                 "attachment": {"type": "queued_command", "prompt": note}})
        lines = [use("2", "Agent", subagent_type="ecc:cpp-reviewer"), launched, attachment]
        self.assertEqual(self.missing(lines, ["core/a.cpp", "docs/x.md"]), {})
        failed = attachment.replace("completed", "failed")
        self.assertIn("ecc:cpp-reviewer", self.missing([*lines[:2], failed], ["core/a.cpp", "docs/x.md"]))

    def test_skill_and_short_agent_names(self):
        lines = [use("1", "Skill", skill="ecc:i18n-sync"), use("2", "Agent", subagent_type="doc-updater")]
        self.assertEqual(self.missing(lines, ["blocks/catalog/io.json"]), {})

    def test_copies_and_side_chains_are_ignored(self):
        copy = json.dumps({"type": "api-request-blob", "message": {"content": [
            {"type": "tool_use", "id": "9", "name": "Agent", "input": {"subagent_type": "ecc:cpp-reviewer"}}]}})
        side = json.dumps({"type": "assistant", "isSidechain": True, "message": {"content": [
            {"type": "tool_use", "id": "8", "name": "Agent", "input": {"subagent_type": "ecc:cpp-reviewer"}}]}})
        self.assertIn("ecc:cpp-reviewer", self.missing([copy, side, "not json"], ["core/a.cpp", "docs/x.md"]))


GIT_ENV = {**os.environ, "GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@t", "GIT_COMMITTER_NAME": "t",
           "GIT_COMMITTER_EMAIL": "t@t", "GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_NOSYSTEM": "1"}


class CheckWithRepository(unittest.TestCase):
    """check() on a temporary repository: origin/main and origin/dev at the
    first commit, branch fix/1 changes C++, branch dev changes a doc."""

    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.repo = os.path.realpath(self.folder.name)
        self.git("init", "-q", "-b", "main")
        self.commit("README.md", "hello")
        self.git("update-ref", "refs/remotes/origin/main", "HEAD")
        self.git("update-ref", "refs/remotes/origin/dev", "HEAD")
        self.git("symbolic-ref", "refs/remotes/origin/HEAD", "refs/remotes/origin/main")
        self.git("checkout", "-q", "-b", "dev")
        self.commit("docs/x.md", "doc")
        self.git("checkout", "-q", "-b", "fix/1", "main")
        self.commit("core/a.cpp", "int a;")
        self.transcript = os.path.join(self.repo, ".t.jsonl")
        open(self.transcript, "w").close()

    def tearDown(self):
        self.folder.cleanup()

    def git(self, *args):
        subprocess.run(["git", "-C", self.repo, *args], check=True, env=GIT_ENV, capture_output=True)

    def commit(self, path, text):
        os.makedirs(os.path.dirname(os.path.join(self.repo, path)), exist_ok=True)
        with open(os.path.join(self.repo, path), "w") as f:
            f.write(text)
        self.git("add", path)
        self.git("commit", "-q", "-m", path)

    def output(self, args, sources=None):
        out = io.StringIO()
        with contextlib.redirect_stdout(out), mock.patch.object(gate, "base_sources", wraps=gate.base_sources) as bs:
            if sources is not None:
                bs.side_effect = lambda repo: sources
            gate.check(args, self.repo, self.transcript)
        return json.loads(out.getvalue()) if out.getvalue() else None

    @staticmethod
    def reason(result):
        return result["hookSpecificOutput"]["permissionDecisionReason"]

    def test_feature_pr_to_main_is_refused(self):
        self.assertIn("--base dev", self.reason(self.output(["pr", "create", "--fill"])))

    def test_feature_pr_to_dev_needs_the_reviews(self):
        reason = self.reason(self.output(["pr", "create", "--base", "dev"]))
        self.assertIn("ecc:cpp-reviewer", reason)
        self.assertIn("ecc:doc-updater", reason)

    def test_release_pr_needs_only_the_security_review(self):
        reason = self.reason(self.output(["pr", "create", "--base", "main", "--head", "dev"]))
        self.assertIn("ecc:security-reviewer", reason)
        self.assertNotIn("cpp-reviewer", reason)

    def test_unknown_base_applies_the_dev_rules(self):
        reason = self.reason(self.output(["pr", "create"], sources=[("origin/HEAD", lambda: None)]))
        self.assertIn("branche de base inconnue", reason)
        self.assertIn("ecc:cpp-reviewer", reason)

    def test_missing_base_branch_gives_a_warning(self):
        self.assertIn("systemMessage", self.output(["pr", "create", "--base", "nope"]))

    def test_option_injection_is_not_given_to_git(self):
        target = os.path.join(self.repo, "written")
        result = self.output(["pr", "create", "--base", "--output=" + target])
        self.assertIn("systemMessage", result)
        self.assertFalse(os.path.exists(target))


class Main(unittest.TestCase):
    def run_main(self, stdin, env=None):
        out = io.StringIO()
        with mock.patch.object(gate.sys, "stdin", io.StringIO(stdin)), contextlib.redirect_stdout(out), \
                mock.patch.dict(os.environ, env or {}):
            gate.main()
        return out.getvalue()

    def test_invalid_input_lets_the_command_run(self):
        for stdin in ("garbage", "", "[]", '{"tool_input": 3}', '{"tool_input": {"command": 3}}'):
            with self.subTest(stdin=stdin):
                self.assertEqual(self.run_main(stdin), "")

    def test_gate_off(self):
        with mock.patch.object(gate, "gate") as called:
            self.run_main('{"tool_input": {"command": "gh pr create"}}', {"S2A_REVIEW_GATE": "off"})
        called.assert_not_called()

    def test_wrapper_script_without_gh_in_the_command_is_checked(self):
        with tempfile.TemporaryDirectory() as folder:
            with open(os.path.join(folder, "release.sh"), "w") as f:
                f.write("gh pr create --base dev\n")
            data = json.dumps({"tool_input": {"command": "./release.sh"}, "cwd": folder})
            with mock.patch.object(gate, "check") as called, mock.patch.object(gate, "find_repo", return_value=folder):
                self.run_main(data)
            called.assert_called_once()

    def test_script_outside_the_allowed_folders_is_not_read(self):
        with tempfile.TemporaryDirectory() as outside, tempfile.TemporaryDirectory() as cwd:
            with open(os.path.join(outside, "pr.sh"), "w") as f:
                f.write("gh pr create\n")
            with mock.patch.dict(os.environ, {"CLAUDE_PROJECT_DIR": cwd}):
                self.assertIsNone(gate.read_script(os.path.join(outside, "pr.sh"), cwd))


if __name__ == "__main__":
    unittest.main()
