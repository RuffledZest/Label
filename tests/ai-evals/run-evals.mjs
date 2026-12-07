// Runs the assistant's evaluation set (scenarios.mjs) in a running Label (debug build with the
// DevTools port, as the e2e tests run it), and scores what each request did to the song.
//
//   node tests/ai-evals/run-evals.mjs --mock            the stand-in AI playing a model that does it
//                                                       right: checks the harness and the checks
//   node tests/ai-evals/run-evals.mjs --mock-lazy       a model that only talks: the checks must fail
//   node tests/ai-evals/run-evals.mjs --real --yes-it-costs
//                                                       the provider set in the assistant's settings,
//                                                       with the user's key (costs API money; ask first)
//   --only <name part>                                  one scenario
//
// Writes a report to tests/ai-evals/results/<when>-<mode>.json (not committed).
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, sleep } from "../e2e/cdp.mjs";
import { startMockAi, lastResults } from "../e2e/mock-ai.mjs";
import { scenarios } from "./scenarios.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));

export async function runEvals({ mode = "mock", only = null, log = console.log } = {}) {
  if (mode === "real" && !process.argv.includes("--yes-it-costs"))
    throw new Error("A real run sends every scenario to your AI provider and costs money: add --yes-it-costs.");

  const app = await connect();
  const saved = (await app.send({ type: "ai.settings" })).settings;
  const ai = mode === "real" ? null : await startMockAi();
  const report = { mode, when: new Date().toISOString(), provider: null, scenarios: [] };

  await app.evaluate(`(() => {
    window.__ai = [];
    // Once per page, shared with ai-assistant-test (same Label): two sets of listeners would
    // count every event twice.
    if (!window.__aiEventsHooked) {
      window.__aiEventsHooked = true;
      for (const name of ["ai.text", "ai.tool", "ai.confirm", "ai.done", "ai.busy", "ai.note"])
        window.__JUCE__.backend.addEventListener(name, (p) => window.__ai.push({ ...p, event: name }));
    }
    return true;
  })()`);
  const events = () => app.evaluate("window.__ai");
  const state = async () => (await app.send({ type: "project.state" })).state;

  try {
    if (ai) {
      await app.send({ type: "ai.setSettings", protocol: "anthropic", baseUrl: ai.url, model: "claude-opus-5-5", effort: "medium" });
      await app.send({ type: "ai.setKey", key: "eval-mock-key" });
    }
    const settings = (await app.send({ type: "ai.settings" })).settings;
    report.provider = ai ? "stand-in AI" : `${settings.protocol} ${settings.model} @ ${settings.baseUrl}`;
    if (!ai && !settings.hasKey && settings.protocol === "anthropic") throw new Error("No key is saved for the configured provider.");

    for (const sc of scenarios.filter((s) => !only || s.name.includes(only))) {
      await app.send({ type: "ai.stop" });
      await app.send({ type: "project.new", discardChanges: true });
      const ids = await sc.setup(app);
      const before = await state();
      await app.send({ type: "ai.newChat" });
      await app.evaluate("(window.__ai = [], true)");

      if (ai) {
        ai.requests.length = 0;
        ai.script((req, n) => mode === "mock-lazy" ? { text: "Done, that should sound better now." } : sc.ideal(req, n, ids, lastResults(req)));
      }

      const started = Date.now();
      const focus = sc.focus ? sc.focus(ids) : { selection: [], editorClip: null };
      const asked = await app.send({ type: "ai.ask", text: sc.request, focus });
      let done = null;
      const answered = new Set();
      while (asked.ok && !done && Date.now() - started < 300000) {
        const ev = await events();
        for (const q of ev.filter((e) => e.event === "ai.confirm" && !answered.has(e.id))) {
          answered.add(q.id);
          await app.send({ type: "ai.confirm", id: q.id, yes: (sc.confirm ?? "no") === "yes" });
        }
        done = ev.find((e) => e.event === "ai.done") ?? null;
        if (!done) await sleep(250);
      }

      const ev = await events();
      const after = await state();
      const texts = ev.filter((e) => e.event === "ai.text");
      const tools = ev.filter((e) => e.event === "ai.tool");
      const run = { text: texts.length ? texts[texts.length - 1].text : "", tools, error: done?.error ?? (asked.ok ? null : asked.error), questions: answered.size };

      const checks = sc.checks(before, after, run, ids);
      checks.push({ name: `no more than ${sc.budget} tool calls`, pass: tools.length <= sc.budget, detail: `${tools.length} calls` });
      checks.push({ name: "finished without an error", pass: !!done && !run.error && !done.stopped, detail: run.error ?? (done ? "" : "timed out") });

      const failedCalls = tools.filter((t) => !t.ok).length;
      const result = { name: sc.name, request: sc.request, passed: checks.filter((c) => c.pass).length, of: checks.length, checks,
                       calls: tools.length, failedCalls, seconds: +((Date.now() - started) / 1000).toFixed(1), answer: run.text };
      report.scenarios.push(result);
      log(`${result.passed === result.of ? "PASS" : "FAIL"}  ${sc.name}: ${result.passed}/${result.of} checks, ${result.calls} calls (${failedCalls} failed), ${result.seconds} s`);
      for (const c of checks.filter((c) => !c.pass))
        log(`        ✕ ${c.name}${c.detail ? "  " + c.detail : ""}`);
    }
  } finally {
    await app.send({ type: "ai.stop" });
    if (ai) {
      await app.send({ type: "ai.setKey", key: "" });
      await app.send({ type: "ai.setSettings", protocol: saved.protocol, baseUrl: saved.baseUrl, model: saved.model, effort: saved.effort, fallback: saved.fallback });
      await ai.close();
    }
    await app.send({ type: "project.new", discardChanges: true });
    app.close();
  }

  const total = report.scenarios.reduce((s, x) => s + x.passed, 0), of = report.scenarios.reduce((s, x) => s + x.of, 0);
  report.score = `${total}/${of}`;
  fs.mkdirSync(path.join(here, "results"), { recursive: true });
  const file = path.join(here, "results", `${report.when.replace(/[:.]/g, "-")}-${mode}.json`);
  fs.writeFileSync(file, JSON.stringify(report, null, 2));
  log(`score ${report.score} (${report.provider}); report: ${file}`);
  return report;
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const mode = process.argv.includes("--real") ? "real" : process.argv.includes("--mock-lazy") ? "mock-lazy" : "mock";
  const onlyAt = process.argv.indexOf("--only");
  const report = await runEvals({ mode, only: onlyAt > 0 ? process.argv[onlyAt + 1] : null });
  process.exit(mode === "mock" && report.scenarios.some((s) => s.passed !== s.of) ? 1 : 0);
}
