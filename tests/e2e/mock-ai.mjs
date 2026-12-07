// A stand-in AI provider for the assistant's tests: a local HTTP server that speaks Anthropic's
// Messages API and the OpenAI-compatible chat API, streamed (Server-Sent Events), and plays turns
// the test scripts. Every request is kept, so tests check what Label sent (headers, history, tool
// results). No network, no key.
//
//   const ai = await startMockAi();          // ai.url, ai.requests, ai.script(fn), ai.close()
//   ai.script((request) => turn)              // turn: { text, calls: [{ name, args }], stall, status, body }
import http from "node:http";

export async function startMockAi() {
  const requests = [];
  let next = () => ({ text: "Done." });
  let counter = 0;
  const open = new Set();

  const server = http.createServer((req, res) => {
    let raw = "";
    req.on("data", (d) => (raw += d));
    req.on("end", async () => {
      let body = null;
      try { body = JSON.parse(raw); } catch {}
      const request = { url: req.url, headers: req.headers, body };
      requests.push(request);
      const turn = (await next(request, requests.length)) ?? { text: "" };

      if (turn.status && turn.status !== 200) {
        res.writeHead(turn.status, { "content-type": "application/json" });
        return res.end(JSON.stringify(turn.body ?? { type: "error", error: { type: "api_error", message: "mock error" } }));
      }

      res.writeHead(200, { "content-type": "text/event-stream", "cache-control": "no-cache" });
      open.add(res);
      res.on("close", () => open.delete(res));
      const send = (data, event) => res.write(`${event ? `event: ${event}\n` : ""}data: ${typeof data === "string" ? data : JSON.stringify(data)}\n\n`);

      if (turn.stall) {
        // Keeps the stream open, sending only keep-alives, until the client goes away.
        const timer = setInterval(() => res.write(": keep-alive\n\n"), 200);
        res.on("close", () => clearInterval(timer));
        return;
      }

      if (req.url.endsWith("/chat/completions")) {
        // OpenAI-compatible.
        if (turn.text) send({ choices: [{ index: 0, delta: { role: "assistant", content: turn.text } }] });
        (turn.calls ?? []).forEach((c, i) => {
          const id = `call_${++counter}`;
          const args = JSON.stringify(c.args ?? {});
          send({ choices: [{ index: 0, delta: { tool_calls: [{ index: i, id, type: "function", function: { name: c.name, arguments: args.slice(0, 5) } }] } }] });
          send({ choices: [{ index: 0, delta: { tool_calls: [{ index: i, function: { arguments: args.slice(5) } }] } }] });
        });
        send({ choices: [{ index: 0, delta: {}, finish_reason: turn.calls?.length ? "tool_calls" : "stop" }] });
        send("[DONE]");
        return res.end();
      }

      // Anthropic: a thinking block (with a signature that must come back), text, tool uses.
      send({ type: "message_start", message: { id: `msg_${++counter}`, type: "message", role: "assistant", content: [] } }, "message_start");
      let index = 0;
      send({ type: "content_block_start", index, content_block: { type: "thinking", thinking: "", signature: "" } }, "content_block_start");
      send({ type: "content_block_delta", index, delta: { type: "signature_delta", signature: `sig-${counter}` } }, "content_block_delta");
      send({ type: "content_block_stop", index }, "content_block_stop");
      index++;
      if (turn.text) {
        send({ type: "content_block_start", index, content_block: { type: "text", text: "" } }, "content_block_start");
        for (const word of turn.text.split(/(?<= )/)) {
          send({ type: "content_block_delta", index, delta: { type: "text_delta", text: word } }, "content_block_delta");
          await new Promise((r) => setTimeout(r, 5));
        }
        send({ type: "content_block_stop", index }, "content_block_stop");
        index++;
      }
      for (const c of turn.calls ?? []) {
        const args = JSON.stringify(c.args ?? {});
        send({ type: "content_block_start", index, content_block: { type: "tool_use", id: `toolu_${++counter}`, name: c.name, input: {} } }, "content_block_start");
        send({ type: "content_block_delta", index, delta: { type: "input_json_delta", partial_json: args.slice(0, 7) } }, "content_block_delta");
        send({ type: "content_block_delta", index, delta: { type: "input_json_delta", partial_json: args.slice(7) } }, "content_block_delta");
        send({ type: "content_block_stop", index }, "content_block_stop");
        index++;
      }
      send({ type: "message_delta", delta: { stop_reason: turn.stopReason ?? (turn.calls?.length ? "tool_use" : "end_turn") }, usage: { output_tokens: 10 } }, "message_delta");
      send({ type: "message_stop" }, "message_stop");
      res.end();
    });
  });

  await new Promise((r) => server.listen(0, "127.0.0.1", r));
  const { port } = server.address();
  return {
    url: `http://127.0.0.1:${port}`,
    requests,
    script(fn) { next = fn; },
    close() { for (const r of open) r.destroy(); return new Promise((r) => server.close(r)); },
  };
}

/** The tool results in the last Anthropic request (the newest user message), parsed. */
export function lastResults(request) {
  const messages = request.body?.messages ?? [];
  const last = messages[messages.length - 1];
  if (Array.isArray(last?.content))
    return last.content.filter((b) => b.type === "tool_result").map((b) => ({ id: b.tool_use_id, error: !!b.is_error, ...JSON.parse(b.content) }));
  // OpenAI: the trailing "tool" messages.
  const out = [];
  for (let i = messages.length - 1; i >= 0 && messages[i].role === "tool"; i--) out.unshift({ id: messages[i].tool_call_id, ...JSON.parse(messages[i].content) });
  return out;
}
