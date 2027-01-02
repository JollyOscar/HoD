#!/usr/bin/env python3
"""The mod's settings files are named in three places (both copies of the updater, installs.py): the lists must be the same.

A file that is missing in one of them is left out of the backup made before an update or a restore.
"""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
PLACES = {
    "update_mod.ps1": r"\$ModSettingsFiles = @\((.*?)\)",
    "mod_workspace/updater/update_mod.ps1": r"\$ModSettingsFiles = @\((.*?)\)",
    "mod_workspace/installs.py": r"SETTINGS_FILES = \((.*?)\)",
}

lists = {}
for name, pattern in PLACES.items():
    found = re.search(pattern, (ROOT / name).read_text(encoding="utf-8-sig"), re.S)
    assert found, f"{name}: list not found"
    lists[name] = set(re.findall(r'"([^"]+)"', found.group(1)))

everything = set().union(*lists.values())
missing = {name: sorted(everything - files) for name, files in lists.items() if everything - files}
assert not missing, f"settings files missing from a list: {missing}"
assert (ROOT / "update_mod.ps1").read_bytes().replace(b"\r", b"") == (ROOT / "mod_workspace/updater/update_mod.ps1").read_bytes().replace(b"\r", b""), \
    "update_mod.ps1 and mod_workspace/updater/update_mod.ps1 differ"
print(f"OK: {len(everything)} settings files in all {len(lists)} lists, both updaters the same")
