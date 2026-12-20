// A module hook for UI tests: adds ".ts" to extensionless relative imports inside ui/src, as Vite
// allows and Node doesn't. Import it first, before any ui/src module that needs it; it acts only
// in the test process that imports it (node --test runs each file in its own process).
import { registerHooks } from "node:module";

registerHooks({
  resolve(specifier, context, nextResolve) {
    const inUi = context.parentURL?.includes("/ui/src/");
    const bare = /^\.\.?\//.test(specifier) && !/\.[cm]?[jt]sx?$/.test(specifier);
    return nextResolve(inUi && bare ? `${specifier}.ts` : specifier, context);
  },
});
