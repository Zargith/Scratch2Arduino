"""Tests of review-gate.py (pure functions only, no git or gh call).

Run from the repository root: python3 -I -m unittest discover -s .claude/hooks -v
"""
import importlib.util
import json
import os
import tempfile
import unittest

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

    def test_skill_and_short_agent_names(self):
        lines = [use("1", "Skill", skill="ecc:i18n-sync"), use("2", "Agent", subagent_type="doc-updater")]
        self.assertEqual(self.missing(lines, ["blocks/catalog/io.json"]), {})

    def test_copies_and_side_chains_are_ignored(self):
        copy = json.dumps({"type": "api-request-blob", "message": {"content": [
            {"type": "tool_use", "id": "9", "name": "Agent", "input": {"subagent_type": "ecc:cpp-reviewer"}}]}})
        side = json.dumps({"type": "assistant", "isSidechain": True, "message": {"content": [
            {"type": "tool_use", "id": "8", "name": "Agent", "input": {"subagent_type": "ecc:cpp-reviewer"}}]}})
        self.assertIn("ecc:cpp-reviewer", self.missing([copy, side, "not json"], ["core/a.cpp", "docs/x.md"]))


if __name__ == "__main__":
    unittest.main()
