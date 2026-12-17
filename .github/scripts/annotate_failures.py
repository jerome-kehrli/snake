"""Turns the failed tests of the JUnit reports into GitHub annotations.

Usage: python annotate_failures.py DIR...
Every failed or errored test case found in DIR/**/junit-*.xml becomes an
::error line, which GitHub shows on the run's summary page.
"""
import glob
import os
import sys
import xml.etree.ElementTree as ET


def clean(text, limit=3000):
    text = (text or "").strip()
    if len(text) > limit:
        text = text[:limit] + " [...]"
    # GitHub annotation escaping
    return text.replace("%", "%25").replace("\r", "").replace("\n", "%0A")


count = 0
for root in sys.argv[1:]:
    for path in sorted(glob.glob(os.path.join(root, "**", "junit-*.xml"), recursive=True)):
        try:
            tree = ET.parse(path)
        except ET.ParseError as e:
            print(f"::warning title=Unreadable report::{path}: {e}")
            continue
        for case in tree.iter("testcase"):
            for tag in ("failure", "error"):
                node = case.find(tag)
                if node is None:
                    continue
                name = case.get("name", "?")
                message = (node.get("message") or "") + "\n" + (node.text or "")
                out = case.findtext("system-out") or ""
                print(f"::error title={clean(os.path.basename(path), 80)} {clean(name, 120)}::"
                      f"{clean(message + chr(10) + out[-2500:])}")
                count += 1
print(f"{count} failed test(s) found")
