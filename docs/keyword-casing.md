# Loom syntax compatibility update

General Loom keywords now require their canonical `PascalCase` spelling. Logical word operators are lowercase `and`, `or`, and `not`. Bitwise word operators are uppercase `AND`, `OR`, `NOT`, and `XOR`. Statements remain newline-separated, and semicolons are rejected.

Update existing source manually:

| Old spelling | Canonical spelling |
| --- | --- |
| `if`, `else`, `while`, `until` | `If`, `Else`, `While`, `Until` |
| `use`, `as`, `try`, `in` | `as`, `Try`, `In` (`Use` is removed) |
| `Use <Module>` / `Use Import <Module>` | `Import <Module>` (dot-notation) or `Import <Module> as <Alias>` |
| `As` | `as` (lowercase) |
| `&`, `|`, `^`, `~` | `AND`, `OR`, `XOR`, `NOT` (bitwise symbols are removed) |
| `And`, `Or`, `Not` | `and`, `or`, `not` for logical operations |
| `And`, `Or`, `Not` used bitwise | `AND`, `OR`, `NOT` |
| `;` between statements | Put each statement on its own line |

The compiler reports noncanonical keyword casing at the source location and suggests the canonical form.
