# What 'levain check --json' and 'levain test --json' write.
# usage: json_output.py <levain>
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

levain = str(Path(sys.argv[1]).resolve())
failed = False


def run(directory, *words, compiler=None):
    variables = dict(os.environ, **({"CXX": compiler} if compiler else {}))
    return subprocess.run([levain, *words], cwd=directory, env=variables, text=True, stdin=subprocess.DEVNULL, capture_output=True,
                          timeout=150)


def expect(what, actual, expected):
    global failed
    if actual != expected:
        failed = True
        print(f"{what}:\n  {actual}\nand not\n  {expected}")


def ask(directory, code, *words):
    """The object that a command writes. Nothing else may be in its output."""
    result = run(directory, *words, "--json")
    expect(f"{words}, exit code and error output", (result.returncode, result.stderr), (code, ""))
    return json.loads(result.stdout)


SUM = '''class Main
{
    static const int64 add (const int64 a, const int64 b)
    {
        return a + b
    }

    static const int32 main (const String[] arguments)
    {
        const int64[] values = [1, 2]
        print (Main.add (a: values[0], b: values[1]))
        return 0
    }
}
'''

MISTAKES = '''class Main
{
    static const int32 main (const String[] arguments)
    {
        int64 a = 1
        const String text = "a\\"b"
        print (a, text, missing)
        return 0
    }
}
'''

PROMISE = '''class Main
{
    static const int64 getOne ()
        never errors
    {
        return 1
    }

    static const int32 main (const String[] arguments)
    {
        print (Main.getOne ())
        return 0
    }
}
'''

BROKEN = '''class Main
{
    static const int64 next (const int64 value)
        never errors
    {
        return value + 1
    }

    static const int32 main (const String[] arguments)
    {
        print (Main.next (1))
        return 0
    }
}
'''

TESTS = '''class Main
{
    @test
    static void testRight ()
    {
        check (1 + 1 == 2)
    }

    @test
    static void testWrong ()
    {
        const String[] texts = ["a \\"text\\"", "b"]
        print (texts[0])
        check (texts.length == 3)
    }

    @test (skip: "later")
    static void testLater ()
    {
        check (false)
    }
}
'''

ORDER = '''import system:Task

class Main
{
    static const int64 getOne ()
    {
        return 1
    }

    @test
    static void testOrder ()
    {
        tasks
        {
            const Task<int64> one = start Main.getOne ()
            const int64 value = one.get ()
            check (value == 2)
        }
    }
}
'''

with tempfile.TemporaryDirectory() as directory:
    for name, text in {"sum": SUM, "mistakes": MISTAKES, "promise": PROMISE, "tests": TESTS, "order": ORDER, "broken": BROKEN,
                       "empty": "class Main\n{\n    static const int32 main (const String[] arguments)\n    {\n        return 0\n    }\n}\n",
                       "syntax": "class Main\n{\n    void f( )\n    {\n    }\n}\n"}.items():
        (Path(directory) / f"{name}.lev").write_text(text)

    unproved = {"file": "sum.lev", "line": 5, "column": 18, "name": "not-proved",
                "text": "not proved: the result of '+' fits into int64"}
    answer = ask(directory, 0, "check", "sum.lev")
    example = answer["unproved"][0].pop("example")
    expect("an example", "a = " in example and "b = " in example, True)
    expect("check", answer, {"errors": [], "notes": [], "unproved": [unproved], "proved": answer["checks"] - 1,
                             "checks": answer["checks"]})
    answer = ask(directory, 1, "check", "sum.lev", "--strict")
    answer["errors"][0].pop("example")
    expect("check --strict", answer["errors"], [unproved])
    expect("check --no-proof", ask(directory, 0, "check", "sum.lev", "--no-proof"),
           {"errors": [], "notes": []})
    expect("nothing to prove", ask(directory, 0, "check", "empty.lev"),
           {"errors": [], "notes": [], "unproved": [], "proved": 0, "checks": 0})
    expect("a note", ask(directory, 0, "check", "promise.lev", "--no-proof")["notes"],
           [{"file": "promise.lev", "line": 4, "column": 15, "name": "not-proved",
             "text": "'never errors' is not checked without proofs"}])
    answer = ask(directory, 1, "check", "broken.lev")
    expect("a broken promise", [error["name"] for error in answer["errors"]], ["broken-promise"])
    expect("what the prover knows then", (answer["proved"], answer["checks"], len(answer["unproved"])), (0, 1, 1))
    expect("both with --strict", [error["name"] for error in ask(directory, 1, "check", "broken.lev", "--strict")["errors"]],
           ["broken-promise", "not-proved"])
    expect("a mistake", ask(directory, 1, "check", "mistakes.lev"),
           {"errors": [{"file": "mistakes.lev", "line": 7, "column": 25, "name": "unknown-name",
                        "text": "there is nothing named 'missing'"}], "notes": []})
    expect("a mistake in the style", ask(directory, 1, "test", "syntax.lev")["errors"][0]["name"], "wrong-style")
    # the same message for people
    result = run(directory, "check", "mistakes.lev")
    expect("without --json", result.stderr,
           "mistakes.lev:7:25: error: there is nothing named 'missing' [unknown-name]\n")

    tests = ask(directory, 1, "test", "tests.lev")["tests"]
    expect("seconds", all(isinstance(test.pop("seconds"), float) for test in tests), True)
    expect("tests", tests, [
        {"name": "Main.testRight", "file": "tests.lev", "line": 4, "result": "proved"},
        {"name": "Main.testWrong", "file": "tests.lev", "line": 10, "result": "failed",
         "text": tests[1]["text"], "output": tests[1]["output"]},
        {"name": "Main.testLater", "file": "tests.lev", "line": 18, "result": "skipped", "text": "later"}])
    expect("its output", tests[1]["output"].startswith('a "text"\n'), True)
    order = ask(directory, 1, "test", "order.lev", "--schedules", "3", "--no-proof")["tests"][0]
    expect("what repeats it", order["repeat"], "levain test order.lev --no-proof --schedule 1 --only Main.testOrder")
    expect("a test that is not there", ask(directory, 1, "test", "tests.lev", "--only", "nothing")["errors"],
           [{"name": "wrong-option", "text": "no test has the name 'nothing'"}])
    expect("no tests", ask(directory, 1, "test", "sum.lev")["errors"],
           [{"name": "no-tests", "text": "there is no function with '@test'"}])

    # a compiler that writes into its output, and one that fails
    script = Path(directory) / "compiler.sh"
    script.write_text(f'#!/bin/sh\necho compiling\nexec {os.environ.get("CXX") or "c++"} "$@"\n')
    script.chmod(0o755)
    result = run(directory, "test", "tests.lev", "--json", compiler=str(script))
    expect("with a loud compiler", (result.returncode, len(json.loads(result.stdout)["tests"])), (1, 3))
    expect("what it wrote", "compiling" in result.stderr, True)
    for code in (2, 1, 77):
        script.write_text(f"#!/bin/sh\necho compiling\nexit {code}\n")
        result = run(directory, "test", "tests.lev", "--json", compiler=str(script))
        expect(f"a compiler that ends with {code}", (result.returncode, json.loads(result.stdout)["errors"]),
               (1, [{"name": "compiler-failed", "text": "the C++ compiler failed"}]))

    for words in (["run", "sum.lev"], ["facts", "sum.lev"], ["test", "tests.lev", "--coverage"],
                  ["test", "tests.lev", "--covers", "Main.main"], ["guide", "tasks"]):
        result = run(directory, *words, "--json")
        expect(f"{words} --json", (result.returncode, result.stdout), (2, ""))

sys.exit(1 if failed else 0)
