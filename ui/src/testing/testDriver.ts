/** End-to-end test driver (tests/e2e/hook.mjs).

    Only a debug build started by the tests defines window.__LABEL_TEST_DRIVER__
    (engine/app/MainComponent.cpp); anywhere else this does nothing. The page then connects out to
    the test runner on this machine, runs the scripts it sends, and reports their results plus
    console output and uncaught errors, much as WebView2's DevTools port does on Windows. Linux
    needs it: WebKitGTK has no such port that the tests can use. */

declare global {
  interface Window {
    __LABEL_TEST_DRIVER__?: string;
  }
}

type Request = { id: number; expression: string };

/** Turns console arguments into one line, as the DevTools logs did. */
export function describeArgs(args: unknown[]): string {
  return args
    .map((a) => {
      if (typeof a === "string") return a;
      if (a instanceof Error) return a.stack ?? a.message;
      try {
        return JSON.stringify(a) ?? String(a);
      } catch {
        return String(a);
      }
    })
    .join(" ");
}

/** Runs a test's script in the page's global scope (as DevTools' Runtime.evaluate does) and
    awaits it if it's a promise. Values come back as JSON, so undefined becomes null. */
export async function runScript(expression: string, evaluate: (code: string) => unknown = globalThis.eval) {
  try {
    const value = await evaluate(expression);
    return { value: value === undefined ? null : value };
  } catch (e) {
    // WebKit's stack doesn't include the message, so give both.
    return { error: e instanceof Error ? `${e.name}: ${e.message}${e.stack ? `\n${e.stack}` : ""}` : String(e) };
  }
}

export function startTestDriver(address = typeof window === "undefined" ? undefined : window.__LABEL_TEST_DRIVER__) {
  if (!address || !address.startsWith("ws://127.0.0.1:")) return;

  let socket: WebSocket | null = null;
  const post = (message: object) => {
    if (socket?.readyState === WebSocket.OPEN) socket.send(JSON.stringify(message));
  };

  for (const type of ["log", "info", "warn", "error"] as const) {
    const original = console[type].bind(console);
    console[type] = (...args: unknown[]) => {
      post({ log: `${type}: ${describeArgs(args)}` });
      original(...args);
    };
  }
  window.addEventListener("error", (e) => post({ log: `EXCEPTION: ${e.message}${e.error instanceof Error && e.error.stack ? `\n${e.error.stack}` : ""}` }));
  window.addEventListener("unhandledrejection", (e) => post({ log: `EXCEPTION: ${describeArgs([e.reason])}` }));

  // The runner comes and goes (one connection per test suite): keep trying.
  const connect = () => {
    socket = new WebSocket(address);
    socket.onmessage = async (e) => {
      const { id, expression } = JSON.parse(String(e.data)) as Request;
      post({ id, ...(await runScript(expression)) });
    };
    socket.onclose = () => {
      socket = null;
      setTimeout(connect, 300);
    };
  };
  connect();
}
