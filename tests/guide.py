# Runs each program in the guide, and compares what it writes with the text below it.
# usage: guide.py <levain> <guide.md>...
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
        command = ["run"] if "static void main ()" in program else ["test"]
        result = subprocess.run([levain, *command, "--proof", path.name], cwd=directory, text=True,
                                stdin=subprocess.DEVNULL, capture_output=True, timeout=100)
        output = re.sub(r"(?m)^example\.lev: proved .*\n", "", result.stdout)
        notes = re.sub(r"(?m)^.*: proved .*\n|^.*: note: .*\n|^    .*\n", "", result.stderr)
        return result.returncode, output, notes


def main():
    levain = sys.argv[1]
    failed = False
    for name in sys.argv[2:]:
        text = Path(name).read_text()
        for number, (program, expected) in enumerate(BLOCK.findall(text), 1):
            code, output, errors = run(levain, program)
            if code != 0 or errors or output != expected:
                failed = True
                print(f"{name}, example {number}: exit code {code}\n{errors}{output}")
    sys.exit(failed)


main()
