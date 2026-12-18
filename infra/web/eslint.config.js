// @ts-check
const eslint = require("@eslint/js");
const { defineConfig } = require("eslint/config");
const tseslint = require("typescript-eslint");
const angular = require("angular-eslint");

module.exports = defineConfig([
  {
    files: ["**/*.ts"],
    extends: [
      eslint.configs.recommended,
      tseslint.configs.recommended,
      tseslint.configs.stylistic,
      angular.configs.tsRecommended,
    ],
    processor: angular.processInlineTemplates,
    rules: {
      "object-shorthand": ["error", "never"],
      "@typescript-eslint/no-empty-function": ["error", {
        "allow": [
          "arrowFunctions"
        ]
      }],
      "@angular-eslint/directive-selector": [
        "error",
        [
          {
            type: "attribute",
            prefix: "afr",
            style: "camelCase",
          },
          {
            type: "element",
            prefix: "afr",
            style: "kebab-case",
          },
        ]
      ],
      "@angular-eslint/component-selector": [
        "error",
        {
          type: "element",
          prefix: "afr",
          style: "kebab-case",
        },
      ],
      "@angular-eslint/prefer-inject": "off",
      "@typescript-eslint/consistent-indexed-object-style": [
        "error",
        "index-signature"
      ],
      "@typescript-eslint/no-unused-vars": [
        "error",
        {
          "argsIgnorePattern": "^_",
          "varsIgnorePattern": "^_",
          "caughtErrorsIgnorePattern": "^_"
        }
      ]
    },
  },
  {
    files: ["**/*.html"],
    extends: [
      angular.configs.templateRecommended,
      angular.configs.templateAccessibility,
    ],
    rules: {
      "@angular-eslint/template/click-events-have-key-events": "off",
      "@angular-eslint/template/interactive-supports-focus": "off"
    },
  }
]);
