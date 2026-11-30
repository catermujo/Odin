"""Check Objective-C block literals against the Apple Block ABI, with and without thin LTO."""

from pathlib import Path
import subprocess
import sys
import tempfile


root = Path(__file__).resolve().parents[1]
compiler = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "odin"
source = root / "tests" / "objc_block_layout.odin"

if sys.platform != "darwin":
    print("Objective-C block layout skipped: blocks need the Darwin runtime")
    sys.exit(0)

# The bitcode reader checks constant initializers that an ordinary build never reads back,
# so the LTO builds catch an ill-typed global block literal.
modes = (
    ["-o:minimal"],
    ["-o:speed"],
    ["-o:speed", "-lto:thin"],
    ["-o:speed", "-lto:thin-files"],
)
with tempfile.TemporaryDirectory(prefix="odin-objc-block-") as temporary:
    for index, mode in enumerate(modes):
        executable = Path(temporary) / f"blocks-{index}"
        subprocess.run(
            [str(compiler), "build", str(source), "-file", *mode, "-out:" + str(executable)],
            check=True,
        )
        subprocess.run([str(executable)], check=True)
print("Objective-C block layout passed")
