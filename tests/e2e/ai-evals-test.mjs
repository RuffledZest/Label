// The assistant's evaluation set checks itself (tests/ai-evals): with the stand-in AI playing a
// model that does each request right, every scenario passes (the harness's tools and context can
// do what musicians ask); with one that only talks, every scenario that asks for a change fails
// (the checks look at the song, not at what the AI says).
// Usage: node ai-evals-test.mjs   (app running with the DevTools port; run-all.mjs does it)
import { runEvals } from "../ai-evals/run-evals.mjs";

const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const quiet = () => {};

const good = await runEvals({ mode: "mock", log: quiet });
for (const s of good.scenarios)
  check(`done right, "${s.request}" passes`, s.passed === s.of, s.checks.filter((c) => !c.pass).map((c) => `${c.name}: ${c.detail}`).join("; "));

const lazy = await runEvals({ mode: "mock-lazy", log: quiet });
for (const s of lazy.scenarios.filter((s) => s.name !== "a question, not a change" && s.name !== "nothing of the user's lost"))
  check(`only talking, "${s.request}" fails`, s.passed < s.of, `${s.passed}/${s.of}`);
