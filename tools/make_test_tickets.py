"""Fills an empty Jira space, "Slantcut Test" (SLT), with made-up tickets for the rich text tests.

    python3 tools/make_test_tickets.py          list the spaces, change nothing
    python3 tools/make_test_tickets.py create   create the space if needed, then any missing tickets

It is safe to run again. It never edits or deletes a ticket it did not make, and mentions and
assigns only the account it signs in with.

SLANTCUT_SITE is the site address and SLANTCUT_EMAIL is the account email. The API token is
read from the macOS Keychain item "jira-dev-token" and is never printed or saved.
"""
import base64
import datetime
import json
import os
import re
import struct
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid
import zlib
from concurrent.futures import ThreadPoolExecutor

KEY = "SLT"
LABEL = "slantcut-sample"
TODAY = datetime.date.today()


class KeepRedirects(urllib.request.HTTPRedirectHandler):
    """Following a redirect would send the token to another server."""

    def redirect_request(self, *args):
        return None


class JiraError(Exception):
    def __init__(self, status, body):
        super().__init__(f"Jira answered {status}: {body[:600]}")
        self.status = status


class Site:
    def __init__(self):
        address = os.environ.get("SLANTCUT_SITE", "").rstrip("/")
        email = os.environ.get("SLANTCUT_EMAIL", "")
        host = urllib.parse.urlsplit(address)
        if host.scheme != "https" or not (host.hostname or "").endswith(".atlassian.net") or not email:
            sys.exit("Set SLANTCUT_SITE to https://<name>.atlassian.net and SLANTCUT_EMAIL to your email.")
        token = subprocess.run(
            ["security", "find-generic-password", "-s", "jira-dev-token", "-w"],
            capture_output=True, text=True)
        if token.returncode != 0:
            sys.exit("Could not read jira-dev-token from the Keychain. Unlock it and try again.")
        self.address = address
        self._login = "Basic " + base64.b64encode(f"{email}:{token.stdout.strip()}".encode()).decode()
        self._opener = urllib.request.build_opener(KeepRedirects)

    def send(self, method, path, body=None, headers=None):
        """Returns the status, headers and raw body. Waits and retries when Jira says to slow down."""
        headers = {"Accept": "application/json", "Authorization": self._login, **(headers or {})}
        if body is not None and not isinstance(body, bytes):
            body = json.dumps(body).encode()
            headers["Content-Type"] = "application/json"
        for _ in range(5):
            request = urllib.request.Request(self.address + path, body, headers, method=method)
            try:
                with self._opener.open(request, timeout=30) as reply:
                    return reply.status, reply.headers, reply.read()
            except (TimeoutError, urllib.error.URLError) as error:
                if not isinstance(error, urllib.error.HTTPError):
                    if method == "GET":
                        time.sleep(2)
                        continue
                    # The change may have gone through, so sending it again could do it twice.
                    raise JiraError(0, "No reply in time. Run the script again to continue.") from None
                if error.code == 429:
                    time.sleep(min(int(error.headers.get("Retry-After", 5)), 60))
                    continue
                if 300 <= error.code < 400:
                    return error.code, error.headers, b""
                raise JiraError(error.code, error.read().decode(errors="replace")) from None
        raise JiraError(0, "Still busy or unreachable after five tries")

    def call(self, method, path, body=None, **query):
        if query:
            path += "?" + urllib.parse.urlencode(query)
        reply = self.send(method, path, body)[2]
        return json.loads(reply) if reply else None


def node(kind, *content, marks=None, **attrs):
    made = {"type": kind}
    if attrs:
        made["attrs"] = attrs
    if content:
        made["content"] = [text(c) if isinstance(c, str) else c for c in content]
    if marks:
        made["marks"] = marks
    return made


def text(words, *marks):
    made = {"type": "text", "text": words}
    if marks:
        made["marks"] = [{"type": m} if isinstance(m, str) else m for m in marks]
    return made


def link(words, address, *marks):
    return text(words, {"type": "link", "attrs": {"href": address}}, *marks)


def colour(words, value, kind="textColor"):
    return text(words, {"type": kind, "attrs": {"color": value}})


def p(*content):
    return node("paragraph", *content)


def h(level, *content):
    return node("heading", *content, level=level)


def item(*content):
    return node("listItem", *[p(c) if isinstance(c, str) else c for c in content])


def bullets(*items):
    return node("bulletList", *[item(i) if isinstance(i, str) else i for i in items])


def numbers(*items, order=1):
    return node("orderedList", *[item(i) if isinstance(i, str) else i for i in items], order=order)


def cell(*content, kind="tableCell", **attrs):
    made = node(kind, *[p(c) if isinstance(c, str) else c for c in content])
    made["attrs"] = attrs
    return made


def row(*cells, kind="tableCell"):
    return node("tableRow", *[cell(c, kind=kind) if isinstance(c, str) else c for c in cells])


def head(*cells):
    return row(*cells, kind="tableHeader")


def table(*rows, **attrs):
    return node("table", *rows, **{"isNumberColumnEnabled": False, "layout": "default", **attrs})


def code(words, language=None):
    return node("codeBlock", words, **({"language": language} if language else {}))


def panel(kind, *content, **attrs):
    return node("panel", *content, panelType=kind, **attrs)


def tasks(*items):
    made = [node("taskItem", words, localId=str(uuid.uuid4()), state=state) for words, state in items]
    return node("taskList", *made, localId=str(uuid.uuid4()))


def status(words, color):
    return node("status", text=words, color=color, localId=str(uuid.uuid4()))


def date(day):
    moment = datetime.datetime.combine(day, datetime.time(), datetime.timezone.utc)
    return node("date", timestamp=str(int(moment.timestamp() * 1000)))


def emoji(short_name, character, number):
    return node("emoji", shortName=f":{short_name}:", id=number, text=character)


SMILE = emoji("slight_smile", "🙂", "1f642")
TICK = emoji("white_check_mark", "✅", "2705")
BREAK = node("hardBreak")
RULE = node("rule")
SITE = "https://example.com/"


def samples(me):
    """Summary, description blocks and extra settings for each ticket."""
    return [
        ("Refund fails when an order has two shipping addresses", [
            p("When an order ships to two addresses, refunding one shipment refunds the whole order."),
            h(3, "Steps"),
            numbers("Create an order with two addresses.", "Refund the second shipment only.",
                    "Open the payment record."),
            table(head("Shipment", "Expected", "Actual"), row("Leeds", "€0.00", "€42.00"),
                  row("Cork", "€18.50", "€18.50"))],
         {"type": "Bug", "priority": "High", "comment": [
             p(me, " confirmed on staging. The refund call sends the order total."),
             table(head("Order", "Refund"), row("1001", "€42.00"), row("1002", "€18.50"))]}),
        ("Export to CSV drops the last row", [p("The last row is missing when the file has no final newline.")],
         {"type": "Bug", "comment": [p("Seen with 100 rows and with 1,000 rows.")]}),
        ("Plain paragraphs with spaces at the edges", [
            p("First paragraph."), p("Second  has  double  spaces."), p(" Starts and ends with a space "),
            p("Tab\there")], {}),
        ("Empty paragraphs between text", [p("Above"), node("paragraph"), node("paragraph"), p("Below"),
                                           node("paragraph")], {}),
        ("Every heading level", [block for n in range(1, 7) for block in (h(n, f"Heading {n}"), p("Text below."))], {}),
        ("Headings with formatting and links", [
            h(2, "Fix the ", text("bold", "strong"), " and ", link("linked", SITE), " heading"),
            h(3, text("code", "code"), " in a heading")], {}),
        ("Bold, italic and other text styles", [
            p(text("Bold", "strong"), ", ", text("italic", "em"), ", ", text("both", "strong", "em"), ", ",
              text("underline", "underline"), ", ", text("strike", "strike"), " and ", text("code", "code"), "."),
            p("H", text("2", {"type": "subsup", "attrs": {"type": "sub"}}), "O and x",
              text("2", {"type": "subsup", "attrs": {"type": "sup"}}))], {}),
        ("Coloured and highlighted text", [
            p(colour("Red text", "#ff5630"), " and ", colour("highlighted", "#fedec8", "backgroundColor"), ".")], {}),
        ("Links in text, bold links and cards", [
            p("See ", link("the guide", SITE + "guide?a=1&b=2"), " or ", link("this bold link", SITE, "strong"), "."),
            p("Card: ", node("inlineCard", url=SITE + "page"), " after it.")], {}),
        ("Bullet list", [p("Before."), bullets("One", "Two", "Three"), p("After.")], {}),
        ("Numbered list that starts at five", [numbers("Five", "Six", order=5), numbers("One again")], {}),
        ("Nested bullet and numbered lists", [
            bullets(item("Fruit", bullets(item("Apple", bullets("Bramley", "Gala")), "Pear")),
                    item("Steps", numbers("First", item("Second", bullets("Detail")))), "End")], {}),
        ("List items with more than one paragraph", [
            bullets(item("First paragraph.", "Second paragraph."), "Short")], {}),
        ("Code inside a list", [numbers(item("Run this:", code("npm test", "bash")), "Read the output")], {}),
        ("Task list with done and open items", [
            p("Before release:"), tasks(("Write the notes", "TODO"), ("Check the numbers", "DONE"))], {}),
        ("Decision list", [node("decisionList", node("decisionItem", "Keep the old address", localId=str(uuid.uuid4()),
                                                   state="DECIDED"), localId=str(uuid.uuid4()))], {}),
        ("Table with text styles, links and a mention", [
            p("Results:"), table(head("Owner", "Result"), row(cell(p(me)), cell(p(text("Pass", "strong")))),
                                 row(cell(p(link("Report", SITE))), cell(p(text("x = 1", "code"))))), p("Done.")], {}),
        ("Table with an empty cell and two paragraphs in a cell", [
            table(head("A", "B"), row(cell(node("paragraph")), cell("One", "Two")), row("Last", "Row"))], {}),
        ("Table with merged cells", [
            table(head("Region", "Q1", "Q2"), node("tableRow", cell("North", rowspan=2), cell("Both", colspan=2)),
                  row("3", "4"))], {}),
        ("Table with column widths, colours and row numbers", [
            table(node("tableRow", cell("Name", kind="tableHeader", colwidth=[200]),
                       cell("Notes", kind="tableHeader", colwidth=[400])),
                  node("tableRow", cell("Blue", background="#deebff", colwidth=[200]), cell("Plain", colwidth=[400])),
                  isNumberColumnEnabled=True)], {}),
        ("Table with a list and code in cells", [
            table(head("Case", "Detail"), row(cell("List"), cell(bullets("One", "Two"))),
                  row(cell("Code"), cell(code("return 0;", "cpp"))))], {}),
        ("Mentions at the start, middle and end", [p(me, " please check."), p("Ask ", me, " first."), p("Owner: ", me)], {}),
        ("Code blocks with and without a language", [
            p("Python:"), code("def total(items):\n    return sum(items)\n\n\nprint(total([1, 2]))", "python"),
            p("No language:"), code("  two spaces\n\ttab <b>&amp;</b>")], {}),
        ("Quote with two paragraphs", [
            p("The customer wrote:"), node("blockquote", p("It worked yesterday."), p("Now it does not."))], {}),
        ("Quote with a list inside", [node("blockquote", p("They asked for:"), bullets("Speed", "Colour"))], {}),
        ("One panel of each kind", [panel(kind, p(f"This is the {kind} panel."))
                                    for kind in ("info", "note", "success", "warning", "error")], {}),
        ("Panel with a heading and a list", [
            p("Above."), panel("info", h(3, "Read this"), p("Two things:"), bullets("One", "Two")), p("Below.")], {}),
        ("Emoji, dates and status labels", [
            p("Ready ", SMILE, " by ", date(TODAY + datetime.timedelta(days=14)), " ", status("IN REVIEW", "yellow")),
            p(status("DONE", "green"), " ", TICK)], {}),
        ("Expand section", [p("Above."), node("expand", p("Hidden text."), bullets("One", "Two"), title="More detail"),
                            p("Below.")], {}),
        ("Expand section inside a table", [
            table(head("A", "B"), row(cell("Row"), cell(node("nestedExpand", p("Inside."), title="Open me"))))], {}),
        ("Lines and line breaks", [p("One", BREAK, "Two", BREAK, BREAK, "Four"), RULE, p("After the line.")], {}),
        ("Centred and indented text", [
            node("paragraph", "Centred", marks=[{"type": "alignment", "attrs": {"align": "center"}}]),
            node("paragraph", "Indented", marks=[{"type": "indentation", "attrs": {"level": 2}}])], {}),
        ("Two columns", [node("layoutSection", node("layoutColumn", p("Left"), width=50),
                              node("layoutColumn", p("Right"), width=50))], {}),
        ("Large link card", [p("Above."), node("blockCard", url=SITE + "report"), p("Below.")], {}),
        ("Accents, other scripts and symbols", [
            p("Crème brûlée, naïve, Zürich, Łódź"), p("日本語のテキスト, 한국어, עברית, العربية"),
            p("Family 👩‍👩‍👧‍👦, flag 🇮🇪, maths 𝑥² ≤ ∞, zero\u200bwidth, no\u00a0break")], {}),
        ("Image between two paragraphs", [p("Before the image."), "IMAGE", p("After the image.")], {"image": True}),
        ("Image inside a table cell and a file group", [
            table(head("Screen", "Note"), row(cell({"type": "IMAGE"}), cell("Wrong colour"))), "FILES"], {"image": True}),
        ("Long mixed description", [
            h(2, "Summary"), p("Search ignores accents, so ", text("Zurich", "code"), " does not find ",
                               text("Zürich", "strong"), "."),
            h(2, "Steps"), numbers("Open search", item("Type a name", bullets("With accents", "Without")), "Compare"),
            node("expand", p("Log lines"), code("match=0"), title="Log"),
            h(2, "Notes"), node("blockquote", p("Fix before launch.")), p("Owner: ", me), RULE,
            table(head("Name", "Found"), row("Zürich", "No"), row("Leeds", "Yes")), panel("note", p("Seen twice."))],
         {"priority": "Highest", "comment": [
             p("Reviewed."), bullets(item("Good", numbers("Fast", "Clear")), "Bad"), code("exit 0", "bash"),
             node("blockquote", p("Agreed."))]}),
    ]


SUBTASKS = ("Write a failing test", "Fix the refund total", "Update the help page")


def small_png():
    width, height = 320, 180
    pixels = b"".join(b"\0" + bytes(v for x in range(width) for v in ((15, 107, 92) if (x // 40 + y // 40) % 2
                                                                      else (241, 243, 244))) for y in range(height))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(pixels)) + chunk(b"IEND", b""))


def attach_image(site, key, uploaded):
    """Uploads an image unless one is there, and returns its media ID.

    Jira documents no way to get that ID. It is read from the address that the documented
    attachment download redirects to, which could change, so only this script relies on it.
    """
    if not uploaded:
        boundary = uuid.uuid4().hex
        body = (f'--{boundary}\r\nContent-Disposition: form-data; name="file"; filename="squares.png"\r\n'
                f"Content-Type: image/png\r\n\r\n").encode() + small_png() + f"\r\n--{boundary}--\r\n".encode()
        site.send("POST", f"/rest/api/3/issue/{key}/attachments", body,
                  {"X-Atlassian-Token": "no-check", "Content-Type": f"multipart/form-data; boundary={boundary}"})
    attachment = site.call("GET", f"/rest/api/3/issue/{key}", fields="attachment")["fields"]["attachment"][0]
    _, headers, _ = site.send("GET", f"/rest/api/3/attachment/content/{attachment['id']}")
    found = re.search(r"/file/([0-9a-f-]{36})/", headers.get("Location", ""))
    if not found:
        raise JiraError(0, "The download address has no media ID")
    return found.group(1)


def with_images(blocks, media):
    def swap(block):
        if block in ("IMAGE", {"type": "IMAGE"}):
            return node("mediaSingle", dict(media), layout="center")
        if block == "FILES":
            return node("mediaGroup", {**media, "attrs": {k: media["attrs"][k] for k in ("id", "type", "collection")}})
        if "content" in block:
            return {**block, "content": [swap(c) for c in block["content"]]}
        return block
    return [swap(b) for b in blocks]


def doc(blocks):
    return {"version": 1, "type": "doc", "content": blocks}


def has_image(block):
    return block in ("IMAGE", "FILES", {"type": "IMAGE"}) or isinstance(block, dict) and any(map(has_image, block.get("content", [])))


def existing(site):
    """The sample tickets already in the space, by summary, with what each one still needs."""
    found = site.call("GET", "/rest/api/3/search/jql", jql=f"project = {KEY} AND labels = {LABEL} ORDER BY key",
                      fields="summary,status,issuelinks,attachment,comment,description", maxResults=100)
    return {i["fields"]["summary"]: i for i in found["issues"]}


def fields_for(number, summary, extra, account_id):
    fields = {"project": {"key": KEY}, "summary": summary,
              "issuetype": {"name": extra.get("type", ("Story", "Task", "Bug")[number % 3])},
              "priority": {"name": extra.get("priority", ("Low", "Medium", "High", "Lowest", "Highest")[number % 5])},
              "labels": [LABEL, ("refunds", "search", "reports", "mobile")[number % 4]]}
    if number % 3 == 0:
        fields["assignee"] = {"accountId": account_id}
    if number % 4 == 1:
        fields["duedate"] = str(TODAY + datetime.timedelta(days=number - 6))
    return fields


def create_tickets(site):
    """Creates missing tickets, then adds missing images and comments. Returns what Jira refused."""
    account = site.call("GET", "/rest/api/3/myself")
    me = node("mention", id=account["accountId"], text="@" + account["displayName"], accessLevel="")
    wanted = samples(me)
    already = existing(site)

    def create(job):
        number, (summary, blocks, extra) = job
        if summary in already:
            return None
        fields = fields_for(number, summary, extra, account["accountId"])
        try:
            site.call("POST", "/rest/api/3/issue",
                      {"fields": {**fields, "description": doc([b for b in blocks if not has_image(b)])}})
        except JiraError as error:
            if error.status != 400:
                raise
            site.call("POST", "/rest/api/3/issue", {"fields": {
                **fields, "description": doc([p("Jira refused this content through its API.")])}})
            return f"{summary}: {error}"
        return None

    def finish(sample):
        summary, blocks, extra = sample
        ticket = already[summary]
        key, fields = ticket["key"], ticket["fields"]
        if "comment" in extra and not fields["comment"]["comments"]:
            site.call("POST", f"/rest/api/3/issue/{key}/comment", {"body": doc(extra["comment"])})
        if not extra.get("image") or '"media' in json.dumps(fields["description"]):
            return None
        try:
            media_id = attach_image(site, key, bool(fields["attachment"]))
            media = node("media", type="file", id=media_id, collection="", alt="squares.png", width=320, height=180)
            site.call("PUT", f"/rest/api/3/issue/{key}", {"fields": {"description": doc(with_images(blocks, media))}})
        except JiraError as error:
            return f"{key} {summary}: {error}"
        return None

    with ThreadPoolExecutor(4) as pool:
        problems = list(pool.map(create, enumerate(wanted)))
        already = wait_for(site, [s[0] for s in wanted])
        problems += pool.map(finish, wanted)
    parent = already["Refund fails when an order has two shipping addresses"]["key"]
    for summary in SUBTASKS:
        if summary not in already:
            site.call("POST", "/rest/api/3/issue", {"fields": {
                "project": {"key": KEY}, "summary": summary, "issuetype": {"name": "Sub-task"},
                "parent": {"key": parent}, "labels": [LABEL], "description": doc([p("Part of the refund fix.")])}})
    return [problem for problem in problems if problem]


def wait_for(site, summaries):
    """Jira's search can be a few seconds behind."""
    for _ in range(15):
        found = existing(site)
        if all(s in found for s in summaries):
            return found
        time.sleep(2)
    raise JiraError(0, "New tickets have not appeared in search. Run the script again to continue.")


def arrange(site):
    """Spreads the tickets over statuses, links some and fills a sprint, unless already done."""
    tickets = wait_for(site, SUBTASKS)
    keys = [t["key"] for t in tickets.values()]
    if len({t["fields"]["status"]["name"] for t in tickets.values()}) < 3:
        def move(job):
            number, key = job
            wanted = ("To Do", "In Progress", "Done")[number % 3]
            for option in site.call("GET", f"/rest/api/3/issue/{key}/transitions")["transitions"]:
                if option["to"]["name"] == wanted:
                    site.call("POST", f"/rest/api/3/issue/{key}/transitions", {"transition": {"id": option["id"]}})
        with ThreadPoolExecutor(4) as pool:
            list(pool.map(move, enumerate(keys)))
    if not any(t["fields"]["issuelinks"] for t in tickets.values()):
        for kind, first in zip(("Blocks", "Duplicate", "Relates", "Cloners"), range(0, 8, 2)):
            site.call("POST", "/rest/api/3/issueLink", {
                "type": {"name": kind}, "inwardIssue": {"key": keys[first]}, "outwardIssue": {"key": keys[first + 1]}})
    board = site.call("GET", "/rest/agile/1.0/board", projectKeyOrId=KEY)["values"][0]["id"]
    # The Scrum template makes an empty first sprint.
    sprints = site.call("GET", f"/rest/agile/1.0/board/{board}/sprint")["values"]
    if any(s["state"] == "active" for s in sprints):
        return len(keys)
    sprint = sprints[0]["id"] if sprints else site.call(
        "POST", "/rest/agile/1.0/sprint", {"name": "SLT Sprint 1", "originBoardId": board})["id"]
    parents = [t["key"] for summary, t in tickets.items() if summary not in SUBTASKS]
    site.call("POST", f"/rest/agile/1.0/sprint/{sprint}/issue", {"issues": parents[:15]})
    start = datetime.datetime.now(datetime.timezone.utc)
    site.call("POST", f"/rest/agile/1.0/sprint/{sprint}", {
        "state": "active", "startDate": start.strftime("%Y-%m-%dT%H:%M:%S.000Z"),
        "endDate": (start + datetime.timedelta(days=14)).strftime("%Y-%m-%dT%H:%M:%S.000Z")})
    return len(keys)


def main():
    site = Site()
    spaces = site.call("GET", "/rest/api/3/project/search", maxResults=50)["values"]
    for space in spaces:
        print(space["key"], space["name"])
    if sys.argv[1:] != ["create"]:
        return
    ours = next((s for s in spaces if s["key"] == KEY), None)
    if ours and ours["name"] != "Slantcut Test":
        sys.exit(f"{KEY} already belongs to another space. Nothing was changed.")
    if not ours:
        site.call("POST", "/rest/api/3/project", {
            "key": KEY, "name": "Slantcut Test", "projectTypeKey": "software",
            "projectTemplateKey": "com.pyxis.greenhopper.jira:gh-simplified-scrum-classic",
            "leadAccountId": site.call("GET", "/rest/api/3/myself")["accountId"], "assigneeType": "UNASSIGNED"})
        print("Created", KEY)
    problems = create_tickets(site)
    print(arrange(site), "sample tickets are ready")
    for problem in problems:
        print("Add by hand:", problem)


if __name__ == "__main__":
    main()
