"""Verify that Windows CodeView type anchors can be split and linked with cached objects."""

import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


@unittest.skipUnless(sys.platform == "win32", "Windows CodeView regression")
class DebugTypeAnchorTests(unittest.TestCase):
    def test_large_type_anchor_is_split_in_cached_builds(self):
        compiler = Path(__file__).resolve().parents[1] / "odin.exe"
        names = [f"Record_{i:04}_" + "long_debug_member_name_" * 24 for i in range(1200)]
        records = "\n".join(f"{name} :: struct {{ value: int }}" for name in names)
        fields = "\n".join(f"    v{i:04}: ^{name}," for i, name in enumerate(names))
        enumerators = "\n".join(
            f"        entry_{i:04}_representative_vulkan_extension_value_ = {1_000_000_000 + i},"
            for i in range(1499)
        )
        named_enumerators = enumerators.replace("entry_", "tag_")
        source = (
            f"package main\n\n{records}\n\nTag :: enum i32 {{\n{named_enumerators}\n}}\n"
            f"Payload :: struct {{\n{fields}\n    tag: Tag,\n"
            f"    selection: enum i32 {{\n{enumerators}\n    }},\n}}\n\n"
            "inspect :: #force_no_inline proc(value: ^Payload) { assert(value != nil) }\n"
            "main :: proc() { value: Payload; inspect(&value) }\n"
        )

        with tempfile.TemporaryDirectory(prefix="odin-debug-type-anchors-") as temporary:
            directory = Path(temporary)
            input_path = directory / "main.odin"
            executable = directory / "anchors.exe"
            input_path.write_text(source, encoding="utf-8")
            env = {**os.environ, "ODIN_OBJECT_CACHE": "1"}
            command = [
                str(compiler), "build", str(input_path), "-file", "-debug",
                "-use-separate-modules", "-thread-count:2", f"-out:{executable}",
            ]
            anchor = re.compile(rb"__\$debug_types\$\d+\$\d+\x00")
            shortened_type = re.compile(rb"__\$type\$[0-9a-f]{32}\x00")
            for cache_state in ("cold", "warm"):
                with self.subTest(cache_state=cache_state):
                    result = subprocess.run(command, env=env, capture_output=True, check=False, timeout=120)
                    self.assertEqual(result.returncode, 0, result.stderr.decode(errors="replace"))
                    self.assertTrue(executable.with_suffix(".pdb").is_file())
                    paths = (directory / ".odin-objects" / executable.stem).glob("*.obj")
                    objects = [path.read_bytes() for path in paths]
                    self.assertTrue(any(anchor.search(obj) for obj in objects))
                    self.assertTrue(any(shortened_type.search(obj) for obj in objects))
                    self.assertTrue(any(b"entry_1498_representative_vulkan_extension_value_\x00" in obj for obj in objects))
            subprocess.run([str(executable)], check=True, timeout=10)


if __name__ == "__main__":
    unittest.main()
