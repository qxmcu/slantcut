// Swaps a sign-in code for tokens and refreshes tokens. It adds the client secret, which the app
// must not hold. It stores nothing and writes no logs, so nothing here may call console.

const tokenAddress = "https://auth.atlassian.com/oauth/token";
const callbackAddress = "http://localhost:51837/callback";
const longestBody = 16 * 1024;
const atlassianTimeout = 15_000;

type Problem =
  | "bad_request"
  | "not_found"
  // Atlassian no longer accepts the code or the refresh token. Only this may sign someone out.
  | "sign_in_again"
  | "too_many_requests"
  | "atlassian_unavailable"
  | "server_not_ready";

function answer(status: number, body: object, headers: Record<string, string> = {}): Response {
  return Response.json(body, {
    status,
    headers: { "Cache-Control": "no-store", "X-Content-Type-Options": "nosniff", ...headers },
  });
}

function problem(status: number, error: Problem, headers?: Record<string, string>): Response {
  return answer(status, { error }, headers);
}

// One home or office usually has a whole /64 of IPv6 addresses.
export function addressKey(address: string): string {
  if (!address.includes(":")) return address;
  const [start = "", end] = address.toLowerCase().split("::");
  const first = start === "" ? [] : start.split(":");
  const last = end === undefined || end === "" ? [] : end.split(":");
  const zeros = end === undefined ? 0 : Math.max(0, 8 - first.length - last.length);
  return [...first, ...Array<string>(zeros).fill("0"), ...last]
    .slice(0, 4)
    .map((part) => part.replace(/^0+(?=.)/, ""))
    .join(":");
}

async function readBody(request: Request): Promise<Record<string, unknown> | null> {
  if (Number(request.headers.get("Content-Length") ?? 0) > longestBody) return null;
  const text = await request.text();
  if (text.length > longestBody) return null;
  try {
    const body: unknown = JSON.parse(text);
    return typeof body === "object" && body !== null ? (body as Record<string, unknown>) : null;
  } catch {
    return null;
  }
}

function isFilled(value: unknown): value is string {
  return typeof value === "string" && value !== "";
}

async function askAtlassian(grant: Record<string, string>, env: Env): Promise<Response> {
  let reply: Response;
  let body: Record<string, unknown>;
  try {
    reply = await fetch(tokenAddress, {
      method: "POST",
      headers: { "Content-Type": "application/json", Accept: "application/json" },
      body: JSON.stringify({
        ...grant,
        client_id: env.ATLASSIAN_CLIENT_ID,
        client_secret: env.ATLASSIAN_CLIENT_SECRET,
      }),
      redirect: "manual",
      signal: AbortSignal.timeout(atlassianTimeout),
    });
    body = (await reply.json()) as Record<string, unknown>;
  } catch {
    return problem(502, "atlassian_unavailable");
  }
  if (reply.ok) {
    const { access_token, refresh_token, expires_in, scope } = body;
    if (!isFilled(access_token) || !isFilled(refresh_token) || typeof expires_in !== "number")
      return problem(502, "atlassian_unavailable");
    return answer(200, { access_token, refresh_token, expires_in, scope });
  }
  if (reply.status === 429 || reply.status >= 500) return problem(502, "atlassian_unavailable");
  if (body.error === "invalid_grant") return problem(401, "sign_in_again");
  // Anything else, such as a wrong client secret, is a mistake in this server.
  return problem(503, "server_not_ready");
}

export default {
  async fetch(request, env): Promise<Response> {
    const path = new URL(request.url).pathname;
    const isSignIn = path === "/token";
    if (request.method !== "POST" || (!isSignIn && path !== "/refresh"))
      return problem(404, "not_found");

    const limit = isSignIn ? env.SIGN_IN_LIMIT : env.REFRESH_LIMIT;
    const key = addressKey(request.headers.get("CF-Connecting-IP") ?? "");
    if (!(await limit.limit({ key })).success)
      return problem(429, "too_many_requests", { "Retry-After": "60" });

    if (!env.ATLASSIAN_CLIENT_SECRET) return problem(503, "server_not_ready");
    const body = await readBody(request);
    if (isSignIn) {
      if (!isFilled(body?.code) || !isFilled(body.verifier)) return problem(400, "bad_request");
      return askAtlassian(
        {
          grant_type: "authorization_code",
          code: body.code,
          code_verifier: body.verifier,
          redirect_uri: callbackAddress,
        },
        env,
      );
    }
    if (!isFilled(body?.refresh_token)) return problem(400, "bad_request");
    return askAtlassian({ grant_type: "refresh_token", refresh_token: body.refresh_token }, env);
  },
} satisfies ExportedHandler<Env>;
