# Runs each program in the guide, and compares what it writes with the text below it. For a program that is a file, that
# is in examples/<name>.expected, which LEVAIN_UPDATE_GOLDEN=1 writes.
# usage: guide.py <levain> <guide.md or example.lev>...
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

BLOCK = re.compile(r"```levain\n(.*?)```\n(?:\n```output\n(.*?)```\n)?", re.DOTALL)


def run(levain, program):
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / "example.lev"
        path.write_text(program)
        # tests in an example are for reading too
        command = ["run"] if "static const int32 main (const String[] arguments)" in program else ["test"]
        result = subprocess.run([levain, *command, "--proof", path.name], cwd=directory, text=True,
                                stdin=subprocess.DEVNULL, capture_output=True, timeout=100)
        output = re.sub(r"(?m)^example\.lev: proved .*\n", "", result.stdout)
        notes = re.sub(r"(?m)^.*: proved .*\n|^.*: note: .*\n|^    .*\n", "", result.stderr)
        return result.returncode, output, notes


def check_example(levain, path):
    golden = Path(__file__).parent / "examples" / (path.stem + ".expected")
    code, output, errors = run(levain, path.read_text())
    if code == 0 and not errors and os.environ.get("LEVAIN_UPDATE_GOLDEN") == "1":
        golden.write_text(output)
    if code == 0 and not errors and output == golden.read_text():
        return True
    print(f"{path}: exit code {code}\n{errors}{output}")
    return False


def main():
    levain = sys.argv[1]
    failed = False
    for name in sys.argv[2:]:
        text = Path(name).read_text()
        if name.endswith(".lev"):
            failed = not check_example(levain, Path(name)) or failed
            continue
        for number, (program, expected) in enumerate(BLOCK.findall(text), 1):
            code, output, errors = run(levain, program)
            if code != 0 or errors or output != expected:
                failed = True
                print(f"{name}, example {number}: exit code {code}\n{errors}{output}")
    sys.exit(failed)


main()
