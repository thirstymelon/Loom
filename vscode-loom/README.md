# Loom Language Support for Visual Studio Code

Official Visual Studio Code extension providing intelligent language support for the **Loom** systems programming language.

## Features

- **Rich Syntax Highlighting**:
  - TextMate grammars for current Loom constructs (including generics, tagged records, ownership/safety keywords, and modern type constructors) and Loom-LASM instructions, directives, registers, and SIMD types.
  - Semantic token highlighting (`textDocument/semanticTokens/full`) for high-fidelity token distinction (modules, types, blocks, parameters, variables, fields).
- **Intelligent Autocompletion & Snippets**:
  - Context-aware completions for blocks, types, records, enums, keywords, and parameters.
  - Built-in snippets for `Module`, `Block`, `Record`, `Enum`, `If`, `Loop`, `Match`, and concurrency primitives.
  - ESP32 SDK module completions after `Import`, plus an ESP32 MMIO access snippet.
- **Accurate Indentation & Formatting**:
  - Comprehensive language configuration rules (`language-configuration.json`) for automatic block indentation, bracket matching, and on-enter rules.
  - Document formatting delegates to `loom fmt` when available, with an intelligent built-in fallback indenter.
- **Editor Navigation & Intelligence**:
  - **Go to Definition**: Jump directly to declarations across files and modules.
  - **Find All References**: Find all usages of blocks, variables, and types across the workspace.
  - **Symbol Rename**: Workspace-wide symbol renaming with prepareRename validation.
  - **Hover Tooltips**: Inspect type information, block signatures, and documentation comments.
  - **Signature Help**: Parameter hints and active parameter tracking during block calls.
  - **Document & Workspace Symbols**: Outline view and workspace-wide symbol search (`Ctrl+T` / `Cmd+T`).
  - **Document Highlights**: Highlight all occurrences of the symbol under the cursor.
- **Real-Time Compiler Diagnostics**:
  - Fast, background diagnostics reporting syntax errors and type mismatches directly in the editor and Problems panel.
  - Non-polluting: only genuine compiler diagnostics from `loomc` are displayed.
  - Standalone LASM files declare their own `Module`; Loom-file diagnostics generate and include bindings for imported LASM modules.
- **Workspace Build & Tooling Integration**:
  - `Loom: Build Workspace` (`loom build`)
  - `Loom: Safety Report` opens an interactive workspace review with category counts, possible hazards, explicit trust-boundary cues, refresh, and exact source navigation. Current findings are heuristic review cues; empty categories are not proof of safety.
  - `Loom: Build and Run Workspace` (`loom run`)
  - `Loom: Run Tests` (`loom test`)
  - `Loom: Clean Workspace` (`loom clean`)
  - `Loom: Fetch Dependencies` (`loom fetch`)
  - `Loom: New Project...` scaffolds native, RP2040, ESP32, or bare-metal/QEMU projects.
  - `Loom: Flash Firmware` (`loom flash --monitor`)
  - `Loom: Open Serial Monitor` (`loom monitor`)
  - Flash and monitor commands offer serial-port selection, macOS/Linux device discovery, and manual path entry; the monitor also offers baud-rate selection.
  - `Loom: Check Current File` (`loomc --check`)
  - Standalone `.lasm` diagnostics use the Loom-LASM checker (`loom-lasm --check`) and architecture-aware register/instruction suggestions.
  - `Loom: Select LASM Checker` configures the standalone LASM checker when automatic discovery is not sufficient.
  - `Loom: Format Document` (`loom fmt`)
  - `Loom: Restart Language Server`
  - `Loom: Refresh Workspace Index`
  - Toolchain detection and switching for native, Loom-LASM, RP2040, and ESP32 projects.

## Installation

Install the `.vsix` package directly in Visual Studio Code:
1. Open the Extensions view (`Ctrl+Shift+X` / `Cmd+Shift+X`).
2. Click the `...` menu in the top-right corner.
3. Select **Install from VSIX...** and choose `Loom-1.7.0.vsix`.

Alternatively, via the command line:
```bash
code --install-extension Loom-1.7.0.vsix
```

## Configuration

| Setting | Default | Description |
|---|---|---|
| `loom.compilerPath` | `""` | Explicit path to `loomc`. If left empty, automatically detects the toolchain from `config.toml` or `loom.toml`, `~/.loom/toolchains/`, workspace `bin/`, or `PATH`. |
| `loom.lasmCompilerPath` | `""` | Explicit path to the standalone `loom-lasm` checker for `.lasm` diagnostics. If left empty, searches workspace, toolchain, and standard installation paths before using `loom-lasm` from `PATH`. |
| `loom.toolPath` | `""` | Explicit path to the `loom` workspace CLI tool. |
| `loom.lint.run` | `"onType"` | When to run compiler diagnostics: `"onType"` (debounced) or `"onSave"`. |
| `loom.lint.delay` | `500` | Debounce delay in milliseconds before triggering background diagnostics on edit. |
| `loom.format.indentSize` | `4` | Number of spaces per indentation level for the fallback indenter. |

## Development & Testing

Run all language service and integration tests:
```bash
npm test
```

Package the extension into a `.vsix` bundle:
```bash
npm run package
```
