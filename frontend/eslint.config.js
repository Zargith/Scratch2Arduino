// ESLint for the block editor (audit #173): TypeScript rules and the React hooks rules
// (hooks called in a fixed order, effect dependencies complete). `pnpm lint` runs it; CI fails on
// any warning.
import js from "@eslint/js";
import reactHooks from "eslint-plugin-react-hooks";
import globals from "globals";
import tseslint from "typescript-eslint";

export default tseslint.config(
  { ignores: ["dist/", "node_modules/"] },
  js.configs.recommended,
  tseslint.configs.recommended,
  {
    files: ["**/*.{ts,tsx}"],
    plugins: { "react-hooks": reactHooks },
    languageOptions: {
      globals: { ...globals.browser },
    },
    linterOptions: { reportUnusedDisableDirectives: "error" },
    rules: {
      // The two classic hooks rules. The React Compiler rules of the plugin's "recommended" set
      // (refs, set-state-in-effect, globals...) are left out for now: they flag the "latest
      // value in a ref" pattern used on purpose across App.tsx, which the split of App.tsx into
      // focused hooks (#198) will replace.
      "react-hooks/rules-of-hooks": "error",
      "react-hooks/exhaustive-deps": "error",
      // `_name` marks a parameter kept for its position; `{ omitted, ...rest }` drops a field.
      "@typescript-eslint/no-unused-vars": [
        "error",
        { argsIgnorePattern: "^_", varsIgnorePattern: "^_", ignoreRestSiblings: true },
      ],
    },
  },
  {
    files: ["*.config.{js,ts}"],
    languageOptions: {
      globals: { ...globals.node },
    },
  },
);
