#!/usr/bin/env python3
"""Style checks the formatter does not cover.

Rules: anonymous namespaces, blank lines around braces, and blank lines
around control statements. System GL and window headers are confined to src/gl.
"""

from __future__ import annotations

import sys
from pathlib import Path
from typing import List, Optional, Sequence, Tuple

ROOT = Path(__file__).resolve().parent.parent
SUFFIXES = {".hpp", ".h", ".hh", ".cpp", ".cc", ".cxx"}
SKIP_DIRS = {
    ".git",
    "build",
    "out",
    "third_party",
    "cmake-build-debug",
    "cmake-build-release",
}
CONTROL_WORDS = ("if", "for", "while", "switch", "do")
GL_INCLUDE_PREFIXES = ("GL/", "EGL/", "GLES/", "GLES2/", "GLES3/", "X11/", "xcb/")
WIN_INCLUDES = {
    "windows.h",
    "windef.h",
    "wingdi.h",
    "winuser.h",
    "winbase.h",
    "objbase.h",
}


class Line:
    def __init__(self, raw: str, code: str) -> None:
        self.raw = raw
        self.code = code

    @property
    def blank(self) -> bool:
        return self.raw.strip() == ""

    @property
    def comment_only(self) -> bool:
        return (not self.blank) and self.code.strip() == ""


def strip_source(text: str) -> List[Line]:
    raw_lines = text.split("\n")
    # Drop the empty line produced by a trailing newline so EOF is not a blank.
    if raw_lines and raw_lines[-1] == "":
        raw_lines.pop()

    codes: List[str] = [""] * len(raw_lines)
    in_block = False
    in_string = False
    in_char = False
    escape = False
    line_index = 0
    column_chars: List[str] = []

    def flush_line() -> None:
        nonlocal line_index, column_chars
        if line_index < len(codes):
            codes[line_index] = "".join(column_chars)
        column_chars = []
        line_index += 1

    i = 0
    length = len(text)
    while i < length:
        ch = text[i]
        nxt = text[i + 1] if i + 1 < length else ""

        if ch == "\n":
            flush_line()
            escape = False
            i += 1
            continue

        if in_block:
            if ch == "*" and nxt == "/":
                in_block = False
                column_chars.append(" ")
                column_chars.append(" ")
                i += 2
                continue
            column_chars.append(" ")
            i += 1
            continue

        if in_string:
            if escape:
                column_chars.append(" ")
                escape = False
                i += 1
                continue
            if ch == "\\":
                escape = True
                column_chars.append(" ")
                i += 1
                continue
            if ch == '"':
                in_string = False
            column_chars.append(" ")
            i += 1
            continue

        if in_char:
            if escape:
                column_chars.append(" ")
                escape = False
                i += 1
                continue
            if ch == "\\":
                escape = True
                column_chars.append(" ")
                i += 1
                continue
            if ch == "'":
                in_char = False
            column_chars.append(" ")
            i += 1
            continue

        if ch == "/" and nxt == "/":
            while i < length and text[i] != "\n":
                column_chars.append(" ")
                i += 1
            continue

        if ch == "/" and nxt == "*":
            in_block = True
            column_chars.append(" ")
            column_chars.append(" ")
            i += 2
            continue

        if ch == '"':
            in_string = True
            column_chars.append(" ")
            i += 1
            continue

        if ch == "'":
            in_char = True
            column_chars.append(" ")
            i += 1
            continue

        column_chars.append(ch)
        i += 1

    if column_chars and line_index < len(codes):
        codes[line_index] = "".join(column_chars)

    return [Line(raw, code) for raw, code in zip(raw_lines, codes)]


def ends_with_open_brace(line: Line) -> bool:
    return line.code.rstrip().endswith("{")


def starts_with_close_brace(line: Line) -> bool:
    return line.code.lstrip().startswith("}")


def is_word(code: str, word: str) -> bool:
    stripped = code.strip()
    if not stripped.startswith(word):
        return False
    if len(stripped) == len(word):
        return True
    return not (stripped[len(word)].isalnum() or stripped[len(word)] == "_")


def is_control_header(line: Line) -> bool:
    stripped = line.code.strip()
    if stripped.startswith("#"):
        return False
    return any(is_word(stripped, word) for word in CONTROL_WORDS)


def is_else_header(line: Line) -> bool:
    stripped = line.code.strip()
    return is_word(stripped, "else")


def prev_nonblank(lines: Sequence[Line], index: int) -> Optional[int]:
    j = index - 1
    while j >= 0:
        if not lines[j].blank:
            return j
        j -= 1
    return None


def next_nonblank(lines: Sequence[Line], index: int) -> Optional[int]:
    j = index + 1
    while j < len(lines):
        if not lines[j].blank:
            return j
        j += 1
    return None


def construct_start(lines: Sequence[Line], header: int) -> int:
    start = header
    j = header - 1
    while j >= 0 and lines[j].comment_only:
        start = j
        j -= 1
    return start


def find_body_open(lines: Sequence[Line], header: int) -> Optional[Tuple[int, int]]:
    """Return (line, column) of the body '{', or None.

    Parentheses in the header are skipped so a brace inside a lambda argument
    is not treated as the body. Comments and strings are already gone.
    """
    paren = 0
    seen_paren = False
    keyword = lines[header].code.strip().split(None, 1)[0]
    for index in range(header, len(lines)):
        code = lines[index].code
        start_col = 0
        if index == header:
            # Start after the keyword so 'do' does not see earlier text.
            start_col = code.find(keyword)
            if start_col < 0:
                start_col = 0
            start_col += len(keyword)
        column = start_col
        while column < len(code):
            ch = code[column]
            if ch == "(":
                paren += 1
                seen_paren = True
            elif ch == ")":
                paren = max(0, paren - 1)
            elif ch == "{" and paren == 0:
                if keyword == "do" or keyword == "else" or seen_paren:
                    return index, column
            column += 1
    return None


def matching_close(lines: Sequence[Line], open_line: int, open_col: int) -> Optional[int]:
    depth = 0
    for index in range(open_line, len(lines)):
        code = lines[index].code
        column = open_col if index == open_line else 0
        while column < len(code):
            ch = code[column]
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth == 0:
                    return index
            column += 1
    return None


def skip_comments(lines: Sequence[Line], index: int) -> int:
    j = index
    while j < len(lines) and lines[j].comment_only:
        j += 1
    return j


class Report:
    def __init__(self, path: Path) -> None:
        self.path = path
        self.errors: List[str] = []

    def add(self, line: int, message: str) -> None:
        self.errors.append(f"{self.path}:{line}: {message}")


def check_blank_layout(lines: Sequence[Line], report: Report) -> None:
    for index, line in enumerate(lines):
        if line.blank and index + 1 < len(lines) and lines[index + 1].blank:
            report.add(index + 1, "two blank lines in a row")
            break

    for index, line in enumerate(lines):
        if ends_with_open_brace(line):
            if index + 1 < len(lines) and lines[index + 1].blank:
                report.add(index + 2, "blank line right after '{'")
        if starts_with_close_brace(line) and index > 0 and lines[index - 1].blank:
            report.add(index + 1, "blank line right before '}'")


def extension_end(
    lines: Sequence[Line], close_line: int, report: Report
) -> Tuple[int, List[int]]:
    """Extend an if body through an else / else-if chain."""
    headers = [close_line]
    end = close_line
    while True:
        probe = skip_comments(lines, end + 1)
        if probe < len(lines) and lines[probe].blank:
            after = next_nonblank(lines, probe)
            if after is not None and is_else_header(lines[after]):
                report.add(after + 1, "blank line inside an if/else chain")
            break
        if probe >= len(lines):
            break
        if is_else_header(lines[probe]):
            headers.append(probe)
            body = find_body_open(lines, probe)
            if body is None:
                report.add(probe + 1, "else requires a brace body")
                end = probe
                break
            close = matching_close(lines, body[0], body[1])
            if close is None:
                report.add(probe + 1, "unbalanced brace in else body")
                end = probe
                break
            headers.append(close)
            end = close
            continue
        break
    return end, headers


def finish_do_while(
    lines: Sequence[Line], end: int, report: Report
) -> Tuple[int, List[int]]:
    probe = skip_comments(lines, end + 1)
    if probe < len(lines) and lines[probe].blank:
        report.add(end + 1, "blank line between do and while")
        return end, []
    if probe >= len(lines) or not is_word(lines[probe].code.strip(), "while"):
        report.add(end + 1, "do requires a while")
        return end, []
    return probe, [probe]


def check_controls(lines: Sequence[Line], report: Report) -> None:
    consumed = set()
    for index, line in enumerate(lines):
        if index in consumed or not is_control_header(line):
            continue
        keyword = line.code.strip().split(None, 1)[0]
        # A while that belongs to do was marked consumed. Any other while is a loop.
        body = find_body_open(lines, index)
        if body is None:
            report.add(index + 1, f"{keyword} requires a brace body")
            continue
        close = matching_close(lines, body[0], body[1])
        if close is None:
            report.add(index + 1, f"unbalanced brace in {keyword} body")
            continue

        end = close
        consumed.add(index)
        if keyword == "do":
            end, extra = finish_do_while(lines, close, report)
            consumed.update(extra)
        if keyword == "if":
            end, extra = extension_end(lines, end, report)
            consumed.update(extra)

        start = construct_start(lines, index)
        previous = prev_nonblank(lines, start)
        at_scope_start = previous is None or ends_with_open_brace(lines[previous])
        if not at_scope_start and previous is not None and start == previous + 1:
            report.add(index + 1, f"missing blank line before {keyword}")

        nxt = next_nonblank(lines, end)
        if nxt is None:
            continue
        if starts_with_close_brace(lines[nxt]):
            continue
        if nxt == end + 1:
            report.add(index + 1, f"missing blank line after {keyword}")


def check_anonymous_namespaces(lines: Sequence[Line], is_cpp: bool, report: Report) -> None:
    depth = 0
    pending = False
    pending_line = 0
    name_parts: List[str] = []

    def consider(line_no: int, name: str, depth_before: int) -> None:
        if name != "":
            return
        if not is_cpp:
            report.add(line_no, "anonymous namespace is only allowed in a .cpp file")
            return
        if depth_before != 0:
            report.add(line_no, "anonymous namespace is nested")

    for index, line in enumerate(lines):
        code = line.code
        column = 0
        while column < len(code):
            if pending:
                while column < len(code) and code[column] in " \t":
                    column += 1
                if column >= len(code):
                    break
                if code[column] == "{":
                    consider(pending_line, "".join(name_parts).strip(), depth)
                    pending = False
                    name_parts = []
                    depth += 1
                    column += 1
                    continue
                if code[column] == ";":
                    pending = False
                    name_parts = []
                    column += 1
                    continue
                name_parts.append(code[column])
                column += 1
                continue

            if code.startswith("namespace", column) and _ident_at(code, column, "namespace"):
                pending = True
                pending_line = index + 1
                name_parts = []
                column += len("namespace")
                continue

            ch = code[column]
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth = max(0, depth - 1)
            column += 1

        if pending and name_parts and "".join(name_parts).strip() != "":
            # The name may be complete and the brace is on a later line.
            pass


def _ident_at(code: str, column: int, word: str) -> bool:
    if column > 0:
        prev = code[column - 1]
        if prev.isalnum() or prev == "_":
            return False
    end = column + len(word)
    if end < len(code):
        nxt = code[end]
        if nxt.isalnum() or nxt == "_":
            return False
    return True


def check_system_includes(path: Path, lines: Sequence[Line], report: Report) -> None:
    try:
        relative = path.relative_to(ROOT)
    except ValueError:
        relative = path
    allowed = len(relative.parts) >= 2 and relative.parts[0] == "src" and relative.parts[1] == "gl"
    if allowed:
        return
    for index, line in enumerate(lines):
        stripped = line.raw.strip()
        if not stripped.startswith("#include"):
            continue
        header = _include_name(stripped)
        if header is None:
            continue
        lower = header.lower()
        if lower in WIN_INCLUDES or header.startswith(GL_INCLUDE_PREFIXES):
            report.add(
                index + 1,
                "Win32, WGL, X11, GLX, and OpenGL headers are allowed only in src/gl",
            )


def _include_name(line: str) -> Optional[str]:
    quote = None
    for mark in ("<", '"'):
        if mark in line:
            quote = mark
            break
    if quote is None:
        return None
    start = line.find(quote) + 1
    end_mark = ">" if quote == "<" else '"'
    end = line.find(end_mark, start)
    if end < 0:
        return None
    return line[start:end]


def check_file(path: Path) -> List[str]:
    text = path.read_text(encoding="utf-8")
    lines = strip_source(text)
    report = Report(path.relative_to(ROOT) if path.is_relative_to(ROOT) else path)
    is_cpp = path.suffix in {".cpp", ".cc", ".cxx"}
    check_blank_layout(lines, report)
    check_controls(lines, report)
    check_anonymous_namespaces(lines, is_cpp, report)
    check_system_includes(path, lines, report)
    return report.errors


def iter_sources(roots: Sequence[Path]) -> List[Path]:
    found: List[Path] = []
    for root in roots:
        if root.is_file():
            found.append(root)
            continue
        if not root.exists():
            continue
        for path in root.rglob("*"):
            if not path.is_file() or path.suffix not in SUFFIXES:
                continue
            if any(part in SKIP_DIRS for part in path.parts):
                continue
            found.append(path)
    return sorted(found)


def main(argv: Sequence[str]) -> int:
    if argv:
        paths = iter_sources([Path(arg) for arg in argv])
    else:
        paths = iter_sources([ROOT / "include", ROOT / "src", ROOT / "tests"])
    errors: List[str] = []
    for path in paths:
        errors.extend(check_file(path))
    if errors:
        for error in errors:
            print(error)
        print(f"check_style.py: {len(errors)} error(s)", file=sys.stderr)
        return 1
    print(f"check_style.py: clean ({len(paths)} files)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
