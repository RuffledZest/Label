import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

export default defineConfig({
  plugins: [react()],
  // Relative asset URLs: the built UI is served from the app's embedded zip, not a web root.
  base: "./",
  // fs.allow: the UI imports ../product.json (the single source of the app's name).
  server: { port: 5173, strictPort: true, fs: { allow: [".."] } },
  build: { target: "es2022" },
});
