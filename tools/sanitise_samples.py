"""Saves the rich text of the SLT test tickets as test samples, with private details replaced.

    python3 tools/sanitise_samples.py tests/fixtures

Only document text and a short list of comment fields are saved. The script stops without
writing anything if a private value is still present. See make_test_tickets.py for its settings.
"""
import datetime
import json
import os
import pathlib
import re
import sys
import urllib.parse

from make_test_tickets import KEY, LABEL, Site

UUID = re.compile(r"[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}")


def in_utc(time):
    """Jira answers in the account's time zone, which is private."""
    moment = datetime.datetime.strptime(time, "%Y-%m-%dT%H:%M:%S.%f%z").astimezone(datetime.timezone.utc)
    return moment.strftime("%Y-%m-%dT%H:%M:%S.") + f"{moment.microsecond // 1000:03d}+0000"


class Sanitiser:
    def __init__(self, site, account):
        host = urllib.parse.urlsplit(site.address).hostname
        email = os.environ["SLANTCUT_EMAIL"]
        self.swaps = {host: "example.com", email: "person@example.com",
                      account["accountId"]: "sample-account-1", account["displayName"]: "Sample Person"}
        self.private = [host, host.split(".")[0], email, email.split("@")[0], account["accountId"],
                        *account["displayName"].split(), "atlassian.net", "atlassian.com", "avatar"]
        self.ids = {}

    def clean(self, value):
        if isinstance(value, dict):
            return {k: self.clean(v) for k, v in value.items()}
        if isinstance(value, list):
            return [self.clean(v) for v in value]
        if not isinstance(value, str):
            return value
        for old in sorted(self.swaps, key=len, reverse=True):
            value = value.replace(old, self.swaps[old])
        return UUID.sub(lambda m: self.ids.setdefault(
            m.group(), f"00000000-0000-4000-8000-{len(self.ids) + 1:012d}"), value)

    def leaks(self, words):
        return [p for p in self.private if p.lower() in words.lower()]


def main():
    out = pathlib.Path(sys.argv[1])
    site = Site()
    cleaner = Sanitiser(site, site.call("GET", "/rest/api/3/myself"))
    issues = site.call("GET", "/rest/api/3/search/jql", jql=f"project = {KEY} AND labels = {LABEL} ORDER BY key",
                       fields="summary,description,comment", maxResults=100)["issues"]
    files = {}
    for issue in issues:
        fields = issue["fields"]
        name = re.sub(r"[^a-z0-9]+", "-", fields["summary"].lower()).strip("-")
        if fields["description"]:
            files[f"adf/{name}.json"] = cleaner.clean(fields["description"])
        for number, comment in enumerate(fields["comment"]["comments"], 1):
            files[f"adf/{name}-comment-{number}.json"] = cleaner.clean(comment["body"])
            if "jira/comment.json" not in files:
                author = {k: comment["author"][k] for k in ("accountId", "displayName", "active")}
                files["jira/comment.json"] = {"body": cleaner.clean(comment["body"]),
                    "created": in_utc(comment["created"]), "updated": in_utc(comment["updated"]),
                    "id": "10001", "author": cleaner.clean(author)}
    ready = {name: json.dumps(value, indent=2, ensure_ascii=False) + "\n" for name, value in files.items()}
    for name, words in ready.items():
        found = cleaner.leaks(name + words)
        if found:
            sys.exit(f"{name} still contains {len(found)} private value(s). Nothing was written.")
    for name, words in ready.items():
        (out / name).parent.mkdir(parents=True, exist_ok=True)
        (out / name).write_text(words, encoding="utf-8")
    print(f"Saved {len(ready)} files with no private values")


if __name__ == "__main__":
    main()
