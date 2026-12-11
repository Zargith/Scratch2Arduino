"""Splits a Bash command into simple commands, for review-gate.py.

Quotes, $(...) and backticks, heredocs, comments and redirections are handled
well enough for a guard; this is not a full shell parser.
"""
from __future__ import annotations

SEPARATORS = ";&|()"
WORD_END = " \t\n;&|()<>"


class Command:
    """One simple command: its words, and the scripts nested in it."""

    def __init__(self) -> None:
        self.words: list[str] = []
        self.subs: list[str] = []  # $(...) and `...`, always run
        self.heredocs: list[str] = []  # bodies, run only when fed to a shell
        self.herestrings: list[str] = []
        self.skip_next = False
        self.herestring_next = False


def find_end(text: str, char: str, start: int) -> int:
    """Index of char from start, or len(text) when missing."""
    end = text.find(char, start)
    return len(text) if end < 0 else end


def read_delimiter(text: str, i: int) -> tuple[str, int]:
    """Heredoc delimiter starting at i (after "<<" or "<<-"), and the index after it."""
    while i < len(text) and text[i] in " \t":
        i += 1
    if i < len(text) and text[i] in "'\"":
        end = find_end(text, text[i], i + 1)
        return text[i + 1:end], end + 1
    start = i
    while i < len(text) and text[i] not in WORD_END:
        i += 1
    return text[start:i].replace("\\", ""), i


def read_heredoc(text: str, i: int, delimiter: str, strip_tabs: bool) -> tuple[str, int]:
    """Heredoc body starting at line i, and the index after its delimiter line."""
    lines = []
    while i < len(text):
        end = find_end(text, "\n", i)
        line = text[i:end]
        i = end + 1
        if (line.lstrip("\t") if strip_tabs else line) == delimiter:
            break
        lines.append(line)
    return "\n".join(lines), i


def _double_quote_end(text: str, i: int) -> int:
    """Index after the closing quote of a "..." whose content starts at i."""
    while i < len(text) and text[i] != '"':
        if text[i] == "\\":
            i += 2
        elif text.startswith("$(", i):
            i = substitution_end(text, i + 2)[1]
        else:
            i += 1
    return i + 1


def substitution_end(text: str, i: int) -> tuple[str, int]:
    """Content of a $( ... ) whose content starts at i, and the index after ")".

    Heredoc bodies are skipped up to their delimiter line, and an apostrophe
    inside a word (don't) does not open a quote, so that a PR body written
    with "$(cat <<'EOF' ... EOF)" keeps the options that follow it."""
    depth, start, heredocs = 1, i, []
    while i < len(text):
        ch = text[i]
        if ch == "\\":
            i += 2
        elif ch == "'" and not (i > start and text[i - 1].isalnum()):
            i = find_end(text, "'", i + 1) + 1
        elif ch == '"':
            i = _double_quote_end(text, i + 1)
        elif text.startswith("<<<", i):
            i += 3
        elif text.startswith("<<", i):
            strip_tabs = text.startswith("-", i + 2)
            delimiter, i = read_delimiter(text, i + 2 + strip_tabs)
            heredocs.append((delimiter, strip_tabs))
        elif ch == "\n" and heredocs:
            i += 1
            for delimiter, strip_tabs in heredocs:
                i = read_heredoc(text, i, delimiter, strip_tabs)[1]
            heredocs = []
        elif ch == "#" and (i == start or text[i - 1] in " \t\n;&|("):
            i = find_end(text, "\n", i)
        elif ch in "()":
            depth += 1 if ch == "(" else -1
            if depth == 0:
                return text[start:i], i + 1
            i += 1
        else:
            i += 1
    return text[start:], len(text)


class _Splitter:
    def __init__(self, text: str) -> None:
        self.text, self.i = text, 0
        self.commands: list[Command] = []
        self.cur = Command()
        self.word: str | None = None
        self.heredocs: list[tuple[str, bool, Command]] = []  # waiting for a newline

    def add(self, chars: str) -> None:
        self.word = (self.word or "") + chars

    def end_word(self) -> None:
        if self.word is None:
            return
        word, cur, self.word = self.word, self.cur, None
        if cur.skip_next:
            cur.skip_next = False
        elif cur.herestring_next:
            cur.herestring_next = False
            cur.herestrings.append(word)
        else:
            cur.words.append(word)

    def end_command(self) -> None:
        self.end_word()
        cur = self.cur
        if cur.words or cur.subs or cur.heredocs or cur.herestrings:
            self.commands.append(cur)
        self.cur = Command()

    def substitution(self, i: int) -> int:
        inner, end = substitution_end(self.text, i + 2)
        self.cur.subs.append(inner)
        self.add("$(" + inner + ")")
        return end

    def backtick(self, i: int) -> int:
        end = find_end(self.text, "`", i + 1)
        self.cur.subs.append(self.text[i + 1:end])
        return end + 1

    def double_quoted(self) -> None:
        text, i = self.text, self.i + 1
        self.add("")
        while i < len(text) and text[i] != '"':
            if text[i] == "\\" and i + 1 < len(text):
                self.add(text[i + 1] if text[i + 1] in '"\\$`' else text[i:i + 2])
                i += 2
            elif text.startswith("$(", i):
                i = self.substitution(i)
            elif text[i] == "`":
                i = self.backtick(i)
            else:
                self.add(text[i])
                i += 1
        self.i = i + 1

    def redirection(self) -> None:
        if self.word is not None and self.word.isdigit():
            self.word = None  # file descriptor of 2>&1
        self.end_word()
        if self.text.startswith("<<<", self.i):
            self.i += 3
            self.cur.herestring_next = True
        elif self.text.startswith("<<", self.i):
            strip_tabs = self.text.startswith("-", self.i + 2)
            delimiter, self.i = read_delimiter(self.text, self.i + 2 + strip_tabs)
            self.heredocs.append((delimiter, strip_tabs, self.cur))
        else:
            self.i += 1
            while self.i < len(self.text) and self.text[self.i] in ">&|":
                self.i += 1
            self.cur.skip_next = True

    def newline(self) -> None:
        self.end_command()
        self.i += 1
        for delimiter, strip_tabs, command in self.heredocs:
            body, self.i = read_heredoc(self.text, self.i, delimiter, strip_tabs)
            command.heredocs.append(body)
        self.heredocs = []

    def step(self) -> None:
        text, i = self.text, self.i
        ch = text[i]
        if ch == "\\" and i + 1 < len(text):
            if text[i + 1] != "\n":
                self.add(text[i + 1])
            self.i += 2
        elif ch == "'":
            end = find_end(text, "'", i + 1)
            self.add(text[i + 1:end])
            self.i = end + 1
        elif ch == '"':
            self.double_quoted()
        elif text.startswith("$(", i):
            self.i = self.substitution(i)
        elif ch == "`":
            self.i = self.backtick(i)
        elif ch == "#" and self.word is None:
            self.i = find_end(text, "\n", i)
        elif ch in "<>":
            self.redirection()
        elif ch in " \t\r":
            self.end_word()
            self.i += 1
        elif ch == "\n":
            self.newline()
        elif ch in SEPARATORS:
            self.end_command()
            self.i += 1
        else:
            self.add(ch)
            self.i += 1

    def run(self) -> list[Command]:
        while self.i < len(self.text):
            self.step()
        self.end_command()
        return self.commands


def split_commands(text: str) -> list[Command]:
    return _Splitter(text).run()
