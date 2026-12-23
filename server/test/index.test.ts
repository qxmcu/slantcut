import { env } from "cloudflare:workers";
import { afterEach, beforeEach, expect, it, vi } from "vitest";
import worker, { addressKey } from "../src/index";

const tokens = {
  access_token: "fake-access-token",
  refresh_token: "fake-refresh-token",
  expires_in: 3600,
  scope: "read:jira-work",
};
const atlassian = vi.fn<typeof fetch>();
const logs = (["log", "info", "warn", "error", "debug"] as const).map((name) =>
  vi.spyOn(console, name),
);

beforeEach(() => {
  atlassian.mockReset().mockImplementation(async () => Response.json(tokens));
  vi.stubGlobal("fetch", atlassian);
});

// Every test, also one with an error, must leave the logs empty.
afterEach(() => {
  for (const log of logs) expect(log).not.toHaveBeenCalled();
  vi.unstubAllGlobals();
});

let visitor = 0;
function send(path: string, body?: unknown, options: RequestInit = {}, address = `10.0.0.${++visitor}`) {
  const request = new Request(`https://server.example${path}`, {
    method: "POST",
    headers: { "CF-Connecting-IP": address },
    body: typeof body === "string" ? body : JSON.stringify(body),
    ...options,
  });
  return worker.fetch(request as Parameters<typeof worker.fetch>[0], env);
}

const signIn = { code: "fake-code", verifier: "fake-verifier" };
const refresh = { refresh_token: "fake-old-token" };

it("swaps a code for tokens", async () => {
  const reply = await send("/token", signIn);
  expect(reply.status).toBe(200);
  expect(reply.headers.get("Cache-Control")).toBe("no-store");
  expect(await reply.json()).toEqual(tokens);
  const [address, request] = atlassian.mock.calls[0]!;
  expect(address).toBe("https://auth.atlassian.com/oauth/token");
  expect(JSON.parse(request!.body as string)).toEqual({
    grant_type: "authorization_code",
    code: "fake-code",
    code_verifier: "fake-verifier",
    redirect_uri: "http://localhost:51837/callback",
    client_id: "lcdqgvl7SBraS7FeTFdCITOIUwTXOPx6",
    client_secret: "fake-client-secret",
  });
});

it("refreshes tokens", async () => {
  const reply = await send("/refresh", refresh);
  expect(await reply.json()).toEqual(tokens);
  expect(JSON.parse(atlassian.mock.calls[0]![1]!.body as string)).toEqual({
    grant_type: "refresh_token",
    refresh_token: "fake-old-token",
    client_id: "lcdqgvl7SBraS7FeTFdCITOIUwTXOPx6",
    client_secret: "fake-client-secret",
  });
});

it("passes on nothing else that Atlassian sends", async () => {
  atlassian.mockImplementation(async () => Response.json({ ...tokens, id_token: "extra" }));
  expect(await (await send("/token", signIn)).json()).toEqual(tokens);
});

it.each([
  ["a revoked token", 403, { error: "invalid_grant" }, 401, "sign_in_again"],
  ["an invalid grant with status 400", 400, { error: "invalid_grant" }, 401, "sign_in_again"],
  ["a wrong client secret", 401, { error: "access_denied" }, 503, "server_not_ready"],
  ["an unknown client", 401, { error: "invalid_client" }, 503, "server_not_ready"],
  ["a limit at Atlassian", 429, { error: "invalid_grant" }, 502, "atlassian_unavailable"],
  ["an outage", 503, { error: "invalid_grant" }, 502, "atlassian_unavailable"],
  ["tokens that are missing", 200, {}, 502, "atlassian_unavailable"],
])("explains %s", async (_, status, body, expected, error) => {
  atlassian.mockImplementation(async () => Response.json(body, { status }));
  const reply = await send("/refresh", refresh);
  expect(reply.status).toBe(expected);
  expect(await reply.json()).toEqual({ error });
});

it("explains a reply that is not JSON and a lost connection", async () => {
  atlassian.mockImplementationOnce(async () => new Response("<html>"));
  expect((await send("/refresh", refresh)).status).toBe(502);
  atlassian.mockImplementationOnce(async () => {
    throw new Error("fake-old-token could not be sent");
  });
  const reply = await send("/refresh", refresh);
  expect(await reply.json()).toEqual({ error: "atlassian_unavailable" });
});

it.each([
  ["/token", { code: "fake-code" }],
  ["/token", { code: "", verifier: "fake-verifier" }],
  ["/token", { code: 5, verifier: "fake-verifier" }],
  ["/refresh", {}],
  ["/refresh", "not json"],
  ["/refresh", "null"],
  ["/refresh", { refresh_token: "x".repeat(20_000) }],
])("refuses a bad request to %s", async (path, body) => {
  expect((await send(path, body)).status).toBe(400);
  expect(atlassian).not.toHaveBeenCalled();
});

it("has nothing at other addresses", async () => {
  expect((await send("/", signIn)).status).toBe(404);
  expect((await send("/token", undefined, { method: "GET" })).status).toBe(404);
  expect(atlassian).not.toHaveBeenCalled();
});

it("says so when it has no client secret", async () => {
  const request = new Request("https://server.example/refresh", { method: "POST", body: "{}" });
  const bare = { ...env, ATLASSIAN_CLIENT_SECRET: "" };
  const reply = await worker.fetch(request as Parameters<typeof worker.fetch>[0], bare);
  expect(reply.status).toBe(503);
});

it("limits sign-ins and refreshes separately", async () => {
  const office = "192.0.2.7";
  for (let i = 0; i < 30; ++i)
    expect((await send("/token", signIn, {}, office)).status).toBe(200);
  const reply = await send("/token", signIn, {}, office);
  expect(reply.status).toBe(429);
  expect(await reply.json()).toEqual({ error: "too_many_requests" });
  // Everyone else in the same office stays signed in, and other addresses are not affected.
  for (let i = 0; i < 300; ++i)
    expect((await send("/refresh", refresh, {}, office)).status).toBe(200);
  expect((await send("/refresh", refresh, {}, office)).status).toBe(429);
  expect((await send("/token", signIn)).status).toBe(200);
});

it("counts one IPv6 network as one address", () => {
  expect(addressKey("192.0.2.7")).toBe("192.0.2.7");
  expect(addressKey("2001:db8:1:2:aaaa::1")).toBe("2001:db8:1:2");
  expect(addressKey("2001:0db8:0001:0002::9")).toBe("2001:db8:1:2");
  expect(addressKey("2001:db8::1")).toBe("2001:db8:0:0");
  expect(addressKey("::1")).toBe("0:0:0:0");
});
