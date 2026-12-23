"""Shows what takes up space in the download and fails when it breaks the limit of PLAN.md.

    python check_size.py --download <file> --app <installed folder> --goal <MB> --limit <MB>
"""
import argparse
import lzma
import os
import pathlib
import sys
import zlib

MB = 1_000_000


def compressed(data):
    """The size inside a zip, and with the stronger compression that installers use."""
    return len(zlib.compress(data, 9)), len(lzma.compress(data, preset=9))


def main():
    parser = argparse.ArgumentParser()
    for name in ("--download", "--app"):
        parser.add_argument(name, required=True, type=pathlib.Path)
    for name in ("--goal", "--limit"):
        parser.add_argument(name, required=True, type=float)
    options = parser.parse_args()
    files = [file for file in options.app.rglob("*") if file.is_file() and not file.is_symlink()]
    if not files:
        sys.exit(f"{options.app} is empty")
    size = options.download.stat().st_size / MB
    lines = [f"### {options.download.name}: {size:.1f} MB "
             f"(goal {options.goal:g} MB, limit {options.limit:g} MB)", "",
             "| Largest files | On the disk | In a zip | In an installer |", "|---|---|---|---|"]
    rows = [(file.stat().st_size, *compressed(file.read_bytes()), file) for file in files]
    rows.sort(key=lambda row: -row[1])
    for full, zipped, packed, file in rows[:20]:
        lines.append(f"| {file.relative_to(options.app).as_posix()} | {full / MB:.2f} MB | "
                     f"{zipped / MB:.2f} MB | {packed / MB:.2f} MB |")
    total = [sum(row[column] for row in rows) / MB for column in range(3)]
    lines.append(f"| All {len(rows)} files | {total[0]:.1f} MB | {total[1]:.1f} MB | "
                 f"{total[2]:.1f} MB |")
    report = "\n".join(lines)
    print(report)
    if "GITHUB_STEP_SUMMARY" in os.environ:
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as summary:
            summary.write(report + "\n\n")
    if size > options.limit:
        sys.exit(f"The download is {size:.1f} MB. The limit is {options.limit:g} MB.")


main()
