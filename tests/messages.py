# Compares the names of the messages in the sources with those that the guide explains, so that none is missing. Also
# checks 'levain guide <name>' for each.
# usage: messages.py <levain> <directory of the project>
import re
import subprocess
import sys
from pathlib import Path

levain, project = sys.argv[1], Path(sys.argv[2])
used = set()
for path in [*(project / "src").glob("*.cpp"), *(project / "src").glob("*.hpp")]:
    used |= set(re.findall(r'"([a-z]+(?:-[a-z]+)+)"', path.read_text()))
used = {name for name in used if not name.startswith("levain-")}  # temporary files
guide = (project / "skills/levain/guide/messages.md").read_text()
explained = re.findall(r"(?m)^- \*\*([a-z-]+)\*\*: ", guide)
problems = [f"the guide does not explain '{name}'" for name in sorted(used - set(explained))]
problems += [f"no message has the name '{name}'" for name in sorted(set(explained) - used)]
problems += [f"'{name}' is there twice" for name in sorted(set(explained)) if explained.count(name) > 1]
for name in explained:
    result = subprocess.run([levain, "guide", name], text=True, stdin=subprocess.DEVNULL, capture_output=True)
    text = result.stdout
    is_one = text.startswith(f"- **{name}**: ") and text.count("**: ") == 1 and "#" not in text and text in guide
    if result.returncode != 0 or not is_one:
        problems.append(f"'levain guide {name}' writes '{text}'")
print("\n".join(problems))
sys.exit(1 if problems else 0)
