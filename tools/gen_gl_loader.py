#!/usr/bin/env python3
"""Generate the committed OpenGL 4.1 core loader.

Reads the Khronos registry files named in tools/gl_loader.lock. Does not
download them. Configure and build do not run this script.

    python3 tools/gen_gl_loader.py
    python3 tools/gen_gl_loader.py --out /tmp/gl-loader
"""

from __future__ import annotations

import argparse
import hashlib
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LOCK_PATH = ROOT / "tools" / "gl_loader.lock"
DEFAULT_OUT = ROOT / "src" / "gl" / "generated"
STYLE_PATH = ROOT / ".clang-format"

CORE_VERSION = (4, 1)

# Base types used by 4.1 core commands, excluding void. GLsync is emitted
# separately because it is an opaque pointer, not an integer alias.
TYPE_ALIASES = (
    ("GLbitfield", "std::uint32_t"),
    ("GLboolean", "std::uint8_t"),
    ("GLbyte", "std::int8_t"),
    ("GLchar", "char"),
    ("GLdouble", "double"),
    ("GLenum", "std::uint32_t"),
    ("GLfloat", "float"),
    ("GLint", "std::int32_t"),
    ("GLint64", "std::int64_t"),
    ("GLintptr", "std::intptr_t"),
    ("GLshort", "std::int16_t"),
    ("GLsizei", "std::int32_t"),
    ("GLsizeiptr", "std::intptr_t"),
    ("GLubyte", "std::uint8_t"),
    ("GLuint", "std::uint32_t"),
    ("GLuint64", "std::uint64_t"),
    ("GLushort", "std::uint16_t"),
)

CORE_BASE_TYPES = {name for name, _alias in TYPE_ALIASES} | {"void", "GLsync"}

REQUIRED_COMMANDS = (
    "glCreateShader",
    "glDrawElementsInstanced",
    "glFenceSync",
    "glGetString",
    "glMapBufferRange",
    "glReadPixels",
    "glShaderSource",
    "glVertexAttribLPointer",
)

# Higher than 4.1, or removed from the core profile. The generator refuses
# to emit if the registry walk pulls one of these in.
FORBIDDEN_COMMANDS = (
    "glBegin",
    "glBindImageTexture",
    "glBufferStorage",
    "glClearTexImage",
    "glDebugMessageCallback",
    "glDispatchCompute",
    "glMultiDrawArraysIndirect",
    "glTexStorage2D",
    "glVertex3f",
    "glVertexAttribBinding",
)

GLX_COMMAND = "glXCreateContextAttribsARB"
WGL_COMMAND = "wglCreateContextAttribsARB"

GLX_SIGNATURE = (
    "GLXContext",
    (
        ("Display*", "dpy"),
        ("GLXFBConfig", "config"),
        ("GLXContext", "share_context"),
        ("Bool", "direct"),
        ("const int*", "attrib_list"),
    ),
)

WGL_SIGNATURE = (
    "HGLRC",
    (
        ("HDC", "hDC"),
        ("HGLRC", "hShareContext"),
        ("const int*", "attribList"),
    ),
)


def fail(message: str) -> None:
    print(f"gen_gl_loader.py: {message}", file=sys.stderr)
    raise SystemExit(1)


def normalize_type(raw: str) -> str:
    collapsed = " ".join(raw.split())
    starred = collapsed.replace(" *", "*")
    while "* " in starred or starred.endswith("* "):
        starred = starred.replace("* ", "*")
    spaced = starred.replace("*const", "* const")
    return " ".join(spaced.split())


def _self_check() -> None:
    expected = {
        "const GLchar *const*": "const GLchar* const*",
        "const void *": "const void*",
        "void *": "void*",
        "GLenum": "GLenum",
        "const GLint *": "const GLint*",
        "GLsizei *": "GLsizei*",
        "const void *const*": "const void* const*",
        "Display *": "Display*",
        "const int *": "const int*",
    }
    for raw, want in expected.items():
        got = normalize_type(raw)
        if got != want:
            fail(f"type normalizer {raw!r} -> {got!r}, want {want!r}")


def element_type(element: ET.Element) -> str:
    parts: list[str] = []
    if element.text:
        parts.append(element.text)
    for child in element:
        if child.tag == "name":
            if child.tail:
                parts.append(child.tail)
            continue
        if child.text:
            parts.append(child.text)
        if child.tail:
            parts.append(child.tail)
    return normalize_type("".join(parts))


def base_type(type_name: str) -> str:
    stripped = type_name.replace("*", " ").replace("const", " ")
    parts = stripped.split()
    if len(parts) != 1:
        fail(f"cannot read base type from {type_name!r}")
    return parts[0]


def version_tuple(text: str) -> tuple[int, int]:
    major, minor = text.split(".")
    return int(major), int(minor)


def profile_applies(element: ET.Element) -> bool:
    profile = element.get("profile")
    return profile is None or profile == "core"


def command_index(root: ET.Element) -> dict[str, ET.Element]:
    found: dict[str, ET.Element] = {}
    for command in root.findall("commands/command"):
        proto = command.find("proto")
        if proto is None:
            continue
        name = proto.find("name")
        if name is None or not name.text:
            continue
        found[name.text] = command
    return found


def core_commands(gl_root: ET.Element) -> list[str]:
    selected: dict[str, bool] = {}
    for feature in gl_root.findall("feature"):
        if feature.get("api") != "gl":
            continue
        number = feature.get("number")
        if number is None or version_tuple(number) > CORE_VERSION:
            continue
        for require in feature.findall("require"):
            if not profile_applies(require):
                continue
            for command in require.findall("command"):
                name = command.get("name")
                if name:
                    selected[name] = True
        for remove in feature.findall("remove"):
            if not profile_applies(remove):
                continue
            for command in remove.findall("command"):
                name = command.get("name")
                if name:
                    selected.pop(name, None)
    names = sorted(selected)
    if not names:
        fail("OpenGL 4.1 core command set is empty")
    return names


def signature(command: ET.Element) -> tuple[str, tuple[tuple[str, str], ...]]:
    proto = command.find("proto")
    if proto is None:
        fail("command has no proto")
    params: list[tuple[str, str]] = []
    for param in command.findall("param"):
        name = param.find("name")
        if name is None or not name.text:
            fail("parameter has no name")
        params.append((element_type(param), name.text))
    return element_type(proto), tuple(params)


def proc_type(command_name: str) -> str:
    return "PFN" + command_name.upper() + "PROC"


def parse_lock(path: Path) -> dict[str, dict[str, str]]:
    if not path.is_file():
        fail(f"missing lock file {path}")
    records: dict[str, dict[str, str]] = {}
    for line_number, raw_line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw_line.strip()
        if line == "" or line.startswith("#"):
            continue
        parts = line.split(maxsplit=2)
        if len(parts) != 3:
            fail(f"{path}:{line_number}: expected '<file> <field> <value>'")
        filename, field, value = parts
        if field not in ("url", "sha256", "local"):
            fail(f"{path}:{line_number}: unknown field {field}")
        records.setdefault(filename, {})[field] = value
    for filename in ("gl.xml", "glx.xml", "wgl.xml"):
        record = records.get(filename)
        if record is None or set(record) != {"url", "sha256", "local"}:
            fail(f"lock file is missing url, sha256, or local for {filename}")
    return records


def load_registry(record: dict[str, str]) -> ET.Element:
    local = ROOT / record["local"]
    if not local.is_file():
        fail(f"missing registry file {local}")
    data = local.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if digest != record["sha256"]:
        fail(f"{local} sha256 is {digest}, lock has {record['sha256']}")
    return ET.fromstring(data)


def validate_core(commands: list[tuple[str, str, tuple[tuple[str, str], ...]]]) -> None:
    names = {name for name, _return_type, _params in commands}
    for required in REQUIRED_COMMANDS:
        if required not in names:
            fail(f"4.1 core set is missing {required}")
    for forbidden in FORBIDDEN_COMMANDS:
        if forbidden in names:
            fail(f"4.1 core set unexpectedly contains {forbidden}")
    for name, return_type, params in commands:
        for type_name in (return_type, *(param_type for param_type, _param_name in params)):
            base = base_type(type_name)
            if base not in CORE_BASE_TYPES:
                fail(f"{name} uses unexpected type {type_name}")


def c_params(params: tuple[tuple[str, str], ...]) -> str:
    if not params:
        return ""
    return ", ".join(f"{param_type} {param_name}" for param_type, param_name in params)


def header_text(commands: list[tuple[str, str, tuple[tuple[str, str], ...]]]) -> str:
    count = len(commands) + 1
    lines: list[str] = [
        "// Generated by tools/gen_gl_loader.py from the pins in tools/gl_loader.lock.",
        "// The build does not run the script and does not download the registry.",
        "",
        "#pragma once",
        "",
        "#include <cstdint>",
        "#include <rf/core/EStatus.hpp>",
        "",
        "#if defined(_WIN32)",
        "#define RF_GL_APIENTRY __stdcall",
        "#else",
        "#define RF_GL_APIENTRY",
        "#endif",
        "",
        "namespace rf::gl",
        "{",
        f"    constexpr std::uint32_t k_gl_function_count = {count};",
        "",
    ]
    for name, alias in TYPE_ALIASES:
        lines.append(f"    using {name} = {alias};")
        if name == "GLsizeiptr":
            lines.append("    struct GlSyncOpaque;")
            lines.append("    using GLsync = GlSyncOpaque*;")
    lines.extend(
        [
            "",
            "    using ProcAddress = void* (*)(const char* name);",
            "",
            "    rf::core::EStatus load_functions();",
            "    rf::core::EStatus load_functions(ProcAddress get_proc);",
            "",
            '    extern "C"',
            "    {",
        ]
    )
    for name, return_type, params in commands:
        lines.append(
            f"    using {proc_type(name)} = {return_type}(RF_GL_APIENTRY*)({c_params(params)});"
        )
    lines.extend(
        [
            "#if defined(_WIN32)",
            "    using PFNWGLCREATECONTEXTATTRIBSARBPROC =",
            "        void*(RF_GL_APIENTRY*)(void* hdc, void* share_context, const int* attrib_list);",
            "#elif defined(__unix__)",
            "    using PFNGLXCREATECONTEXTATTRIBSARBPROC = void*(RF_GL_APIENTRY*)(",
            "        void* display, void* config, void* share_context, int direct, const int* attrib_list);",
            "#else",
            '#error "Rendering.Backend.OpenGL has no GL loader for this platform"',
            "#endif",
            "    }",
            "",
        ]
    )
    for name, _return_type, _params in commands:
        lines.append(f"    extern {proc_type(name)} {name};")
    lines.extend(
        [
            "#if defined(_WIN32)",
            "    extern PFNWGLCREATECONTEXTATTRIBSARBPROC wglCreateContextAttribsARB;",
            "#elif defined(__unix__)",
            "    extern PFNGLXCREATECONTEXTATTRIBSARBPROC glXCreateContextAttribsARB;",
            "#else",
            '#error "Rendering.Backend.OpenGL has no GL loader for this platform"',
            "#endif",
            "} // namespace rf::gl",
            "",
            "#undef RF_GL_APIENTRY",
            "",
        ]
    )
    return "\n".join(lines)


def cpp_text(commands: list[tuple[str, str, tuple[tuple[str, str], ...]]]) -> str:
    lines: list[str] = [
        "// Generated by tools/gen_gl_loader.py from the pins in tools/gl_loader.lock.",
        "// The build does not run the script and does not download the registry.",
        "",
        '#include "gl_functions.hpp"',
        "",
        "#if defined(_WIN32)",
        '#include "platform/win32_lean.hpp"',
        "#elif defined(__unix__)",
        "#include <GL/glx.h>",
        "#else",
        '#error "Rendering.Backend.OpenGL has no GL loader for this platform"',
        "#endif",
        "",
        "#include <cstdint>",
        "#include <cstring>",
        "",
        "namespace",
        "{",
        "    template <typename Fn>",
        "    Fn bind_proc(void* address)",
        "    {",
        "        Fn function = nullptr;",
        "        static_assert(sizeof(function) == sizeof(address));",
        "        std::memcpy(&function, &address, sizeof(function));",
        "        return function;",
        "    }",
        "",
        "    // wglGetProcAddress misses OpenGL 1.0 and 1.1, and returns 1, 2, 3, or -1",
        "    // on failure. Those entry points are exported by opengl32.dll. Linux",
        "    // glXGetProcAddress resolves every core name, including 1.0 and 1.1.",
        "    void* platform_proc(const char* name)",
        "    {",
        "#if defined(_WIN32)",
        "        PROC loaded = wglGetProcAddress(name);",
        "        void* address = nullptr;",
        "",
        "        if (loaded != nullptr)",
        "        {",
        "            static_assert(sizeof(loaded) == sizeof(address));",
        "            std::memcpy(&address, &loaded, sizeof(address));",
        "        }",
        "",
        "        const auto bits = reinterpret_cast<std::uintptr_t>(address);",
        "        const bool missing = address == nullptr || bits == 1u || bits == 2u || bits == 3u ||",
        "                             bits == static_cast<std::uintptr_t>(-1);",
        "",
        "        if (!missing)",
        "        {",
        "            return address;",
        "        }",
        "",
        '        HMODULE module = GetModuleHandleW(L"opengl32.dll");',
        "",
        "        if (module == nullptr)",
        "        {",
        '            module = LoadLibraryW(L"opengl32.dll");',
        "        }",
        "",
        "        if (module == nullptr)",
        "        {",
        "            return nullptr;",
        "        }",
        "",
        "        FARPROC exported = GetProcAddress(module, name);",
        "        address = nullptr;",
        "",
        "        if (exported != nullptr)",
        "        {",
        "            static_assert(sizeof(exported) == sizeof(address));",
        "            std::memcpy(&address, &exported, sizeof(address));",
        "        }",
        "",
        "        return address;",
        "#elif defined(__unix__)",
        "        const auto* bytes = reinterpret_cast<const GLubyte*>(name);",
        "        void (*loaded)() = glXGetProcAddress(bytes);",
        "        void* address = nullptr;",
        "",
        "        if (loaded != nullptr)",
        "        {",
        "            static_assert(sizeof(loaded) == sizeof(address));",
        "            std::memcpy(&address, &loaded, sizeof(address));",
        "        }",
        "",
        "        return address;",
        "#else",
        '#error "Rendering.Backend.OpenGL has no GL loader for this platform"',
        "#endif",
        "    }",
        "",
        "    bool context_is_current()",
        "    {",
        "#if defined(_WIN32)",
        "        return wglGetCurrentContext() != nullptr;",
        "#elif defined(__unix__)",
        "        return glXGetCurrentContext() != nullptr;",
        "#else",
        '#error "Rendering.Backend.OpenGL has no GL loader for this platform"',
        "#endif",
        "    }",
        "",
        "    const char* const k_names[] = {",
    ]
    for name, _return_type, _params in commands:
        lines.append(f'        "{name}",')
    lines.extend(
        [
            "#if defined(_WIN32)",
            f'        "{WGL_COMMAND}",',
            "#elif defined(__unix__)",
            f'        "{GLX_COMMAND}",',
            "#else",
            '#error "Rendering.Backend.OpenGL has no GL loader for this platform"',
            "#endif",
            "    };",
            "",
            "    constexpr std::uint32_t k_name_count = sizeof(k_names) / sizeof(k_names[0]);",
            "    static_assert(k_name_count == rf::gl::k_gl_function_count);",
            "} // namespace",
            "",
            "namespace rf::gl",
            "{",
        ]
    )
    for name, _return_type, _params in commands:
        lines.append(f"    {proc_type(name)} {name} = nullptr;")
    lines.extend(
        [
            "#if defined(_WIN32)",
            "    PFNWGLCREATECONTEXTATTRIBSARBPROC wglCreateContextAttribsARB = nullptr;",
            "#elif defined(__unix__)",
            "    PFNGLXCREATECONTEXTATTRIBSARBPROC glXCreateContextAttribsARB = nullptr;",
            "#else",
            '#error "Rendering.Backend.OpenGL has no GL loader for this platform"',
            "#endif",
            "",
            "    rf::core::EStatus load_functions(ProcAddress get_proc)",
            "    {",
            "        if (get_proc == nullptr)",
            "        {",
            "            return rf::core::EStatus::InvalidArgument;",
            "        }",
            "",
            "        void* raw[k_gl_function_count] = {};",
            "",
            "        for (std::uint32_t index = 0; index < k_gl_function_count; ++index)",
            "        {",
            "            raw[index] = get_proc(k_names[index]);",
            "",
            "            if (raw[index] == nullptr)",
            "            {",
            "                return rf::core::EStatus::Unsupported;",
            "            }",
            "        }",
            "",
        ]
    )
    for index, (name, _return_type, _params) in enumerate(commands):
        lines.append(f"        {name} = bind_proc<{proc_type(name)}>(raw[{index}]);")
    last = len(commands)
    lines.extend(
        [
            "#if defined(_WIN32)",
            f"        wglCreateContextAttribsARB = bind_proc<PFNWGLCREATECONTEXTATTRIBSARBPROC>(raw[{last}]);",
            "#elif defined(__unix__)",
            f"        glXCreateContextAttribsARB = bind_proc<PFNGLXCREATECONTEXTATTRIBSARBPROC>(raw[{last}]);",
            "#else",
            '#error "Rendering.Backend.OpenGL has no GL loader for this platform"',
            "#endif",
            "        return rf::core::EStatus::Ok;",
            "    }",
            "",
            "    rf::core::EStatus load_functions()",
            "    {",
            "        if (!context_is_current())",
            "        {",
            "            return rf::core::EStatus::Unsupported;",
            "        }",
            "",
            "        return load_functions(&platform_proc);",
            "    }",
            "} // namespace rf::gl",
            "",
        ]
    )
    return "\n".join(lines)


def format_cpp(path: Path) -> None:
    try:
        completed = subprocess.run(
            ["clang-format", "-i", f"--style=file:{STYLE_PATH}", str(path)],
            check=False,
            capture_output=True,
            text=True,
        )
    except FileNotFoundError:
        fail("clang-format was not found on PATH")
        return
    if completed.returncode != 0:
        detail = (completed.stderr or completed.stdout).strip()
        fail(f"clang-format failed for {path}: {detail}")
    style = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "check_style.py"), str(path)],
        check=False,
        capture_output=True,
        text=True,
    )
    if style.returncode != 0:
        detail = (style.stdout or style.stderr).strip()
        fail(f"check_style.py failed for {path}:\n{detail}")


def generate(out_dir: Path) -> None:
    _self_check()
    lock = parse_lock(LOCK_PATH)
    gl_root = load_registry(lock["gl.xml"])
    glx_root = load_registry(lock["glx.xml"])
    wgl_root = load_registry(lock["wgl.xml"])
    names = core_commands(gl_root)
    by_name = command_index(gl_root)
    commands: list[tuple[str, str, tuple[tuple[str, str], ...]]] = []
    for name in names:
        command = by_name.get(name)
        if command is None:
            fail(f"gl.xml feature list names {name}, but commands has no proto")
        commands.append((name, *signature(command)))
    validate_core(commands)

    glx_commands = command_index(glx_root)
    wgl_commands = command_index(wgl_root)
    if GLX_COMMAND not in glx_commands:
        fail(f"glx.xml has no {GLX_COMMAND}")
    if WGL_COMMAND not in wgl_commands:
        fail(f"wgl.xml has no {WGL_COMMAND}")
    if signature(glx_commands[GLX_COMMAND]) != GLX_SIGNATURE:
        fail(f"{GLX_COMMAND} signature does not match the opaque-pointer contract")
    if signature(wgl_commands[WGL_COMMAND]) != WGL_SIGNATURE:
        fail(f"{WGL_COMMAND} signature does not match the opaque-pointer contract")

    out_dir.mkdir(parents=True, exist_ok=True)
    header_path = out_dir / "gl_functions.hpp"
    source_path = out_dir / "gl_functions.cpp"
    header_path.write_text(header_text(commands), encoding="utf-8", newline="\n")
    source_path.write_text(cpp_text(commands), encoding="utf-8", newline="\n")
    format_cpp(header_path)
    format_cpp(source_path)


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate the OpenGL 4.1 core loader sources.")
    parser.add_argument(
        "--out",
        type=Path,
        default=DEFAULT_OUT,
        help="directory for gl_functions.hpp and gl_functions.cpp",
    )
    args = parser.parse_args()
    generate(args.out.resolve())


if __name__ == "__main__":
    main()
