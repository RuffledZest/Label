import { guidePages } from "./guide";

/** The user guide's pages. Built into the app with the rest of the UI, so they're there without a
    connection and match this version. */
export const pages = guidePages(import.meta.glob<string>("../../../docs/guide/*.md", { query: "?raw", import: "default", eager: true }));
