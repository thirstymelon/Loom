# Loom Proof — Formal Verification Guide

**Loom Proof** is Loom's built-in formal verification system. It discharges explicit proof obligations at compile time for the modeled properties and declared assumptions. A proof does not establish correctness outside those obligations. Everything is written directly inside `.loom` source code, and normal Loom commands run verification when a module opts in.

---

## 1. When to Use Loom Proof

Use Loom Proof wherever a bug, overflow, out-of-bounds read, or broken invariant would be costly or dangerous:

| Use Loom Proof For | Keep Unverified (or Bridge with `Trust`) |
| :--- | :--- |
| Financial / ledger arithmetic (`Safe_Debit`, balances) | Top-level `Main` / CLI / UI orchestration |
| Ring buffers, allocators, slice/tensor indexing | Raw C FFI / OS syscall wrappers |
| Safety-critical embedded control loops (WCET + bounds) | Hardware MMIO register reads (`Volatile`) |
| Protocol parsers, packet framing, crypto buffer zeroization | Rapidly changing exploratory prototypes |

Because verification is **opt-in per `Block`**, you can formally verify your core 20% of critical algorithms while leaving the surrounding I/O and glue code unverified.

---

## 2. Where & How to Enable Loom Proof

1. **Declare the module with `Formal_Verification`**:
   ```loom
   Module MyEngine with Formal_Verification
   ```
   Any `Module` containing a `Proves` section, `Keep:`, `Decreasing:`, `Prove(...)`, or `Trust(...)` **must** include `with Formal_Verification` on its `Module` line.
2. **Add a `Proves` section to the `Block`s you want verified**:
   Inside a `Module ... with Formal_Verification`, **only `Block`s with a `Proves` section are verified**. Other `Block`s in the same module remain unverified.
3. **Run normal Loom commands (no extra flags needed)**:
   ```bash
   loom check
   loom build
   loom run
   ```

---

## 3. Complete Syntax & Keyword Reference

### `Module <Name> with Formal_Verification`
Enables Loom Proof for the module. Required if any `Block` or `Record` in the file uses proof constructs.

### `Proves` Section (Inside `Block`, between `Declares` and `Implements`)
Placed **after** `Takes` / `Produces` / `Declares` and **before** `Implements`. Any return variable referenced in `Guarantees:` must be explicitly declared in `Declares` (no undeclared `Result` variable):

```loom
Block Safe_Index
Takes
    Idx : Signed_32
    Cap : Signed_32
Produces Signed_32
Declares
    Out : Signed_32 = 0
Proves
    Given: Cap > 0
    Given: Idx >= 0
    Guarantees: Out >= 0 and Out < Cap
Implements
    Out = Idx % Cap
    Give Out
End Safe_Index
```

> [!NOTE]
> Use **lowercase** `and`, `or`, `not` for logical conjunctions, and **uppercase** `AND`, `OR`, `NOT`, `XOR` for bitwise operations (`&`, `|`, `~`, `^`).

| Clause | Purpose & Use Case |
| :--- | :--- |
| **`Given: <cond>`** | **Precondition.** Every caller must prove `<cond>` before calling this `Block`. Inside the `Block`, the solver assumes `<cond>` is true. |
| **`Guarantees: <cond>`** | **Postcondition.** The `Block` must prove `<cond>` at every normal `Give` / exit path. Callers may assume `<cond>` holds after the call returns. |
| **`Guarantees_On_Error: <cond>`** | **Error-path postcondition.** For `Block`s returning `Or <ErrorType>`, proves `<cond>` holds even when exiting with an error. |
| **`Reads: g1, g2`** | **Global read contract.** Lists every global variable this `Block` is allowed to read. Reading an unlisted global is a compile error. |
| **`Writes: g1, g2`** | **Global write contract.** Lists every global variable this `Block` is allowed to mutate. Writing an unlisted global is a compile error. |
| **`Decreasing: <expr>`** | **Recursion termination measure.** For recursive verified `Block`s, proves `<expr>` is non-negative and strictly smaller on every recursive call. |

### Contract Expressions & Intrinsics
- **`Result`**: Refers to the return value inside `Guarantees:` (or the error value inside `Guarantees_On_Error:`).
- **`Old(expr)`**: Refers to the value of `expr` at `Block` entry (useful in `Guarantees:` when mutating globals or `Mut`/`Ref` parameters).
- **`For_All(K in Lo .. Hi, <cond>)`**: Universal quantifier over integer index `K` from `Lo` to `Hi` (inclusive, 1-based: `1 .. N`).
  ```loom
  Given: For_All(K In 1 .. N, Arr[K] >= 0)
  ```
- **`Exists(K in Lo .. Hi, <cond>)`**: Existential quantifier proving at least one index `K` in `Lo .. Hi` satisfies `<cond>`.

*(All contract expressions must be pure—no `Allocate`, `Release`, `Spawn`, or calls to `Block`s with `Writes:`.)*

---

### `Record` Invariants (`Proves` inside `Record`)
Attach an invariant to a `Record` so every instance maintains its structural validity across verified `Block`s:

```loom
Record Bounded_Window
    Start : Signed_32
    End_I : Signed_32
Proves
    Invariant: Start >= 0 and Start <= End_I
End Bounded_Window
```

---

### `Loop` Verification: Auto-Inference, `Keep:`, and `Step_Down:`

Simple `Loop I in Lo .. Hi` range loops and standard `Loop while I < N` counter loops are **automatically inferred** by Loom Proof. For complex loops with accumulators, write clean `Keep:` (invariant) and `Step_Down:` (termination measure) lines inside the `Loop` body:

```loom
Loop While I < N
    Keep: I >= 0 and I <= N and Total >= 0 and Total <= (I As Signed_64) * 1000
    Step_Down: N - I
    Total = Total + (Arr[I] As Signed_64)
    I = I + 1
End Loop
```

---

### Inline Proof Statements: `Prove(...)` and `Trust(...)`

Inside `Implements`:

- **`Prove(<cond>)`**:
  - Tells the solver to prove `<cond>` at that exact line, then adds `<cond>` as a known fact for the rest of the `Block`.
  - Useful for breaking complex proofs into small intermediate steps or sanity-checking loop post-conditions (e.g., `Prove(I == N)`).
- **`Trust(<cond>)`**:
  - Explicitly bridges **unverified `Block`s, `Unsafe` blocks, C FFI, or hardware MMIO** from inside a verified `Block`.
  - Calling an unverified `Block` from a `Proves` `Block` is a **compile error** unless `Trust(...)` is used to state what you trust the boundary to guarantee:
  ```loom
  V = Unverified_Sensor_Read()
  Trust(V >= 0 and V <= 4095)
  ```

---

### `Ghost` Variables & `Ghost` Blocks

`Ghost` code exists **only for proofs** and is **completely erased** before LLVM IR generation (zero runtime memory or CPU cost):

- **`Ghost` Local / Parameter**:
  ```loom
  Declares
      Ghost Prev_Total : Signed_64 = 0
  ```
- **`Ghost Block`**:
  ```loom
  Ghost Block Is_Valid_Balance
  Takes
      Balance : Signed_64
  Produces Boolean
  Implements
      Give Balance >= 0
  End Is_Valid_Balance
  ```
- **Isolation rules**: Runtime code cannot read `Ghost` variables or call `Ghost` blocks; `Ghost` code cannot mutate runtime state or perform I/O (`Print`, `Write`).

---

### Integration with `Ensure { ... }`

Loom's `Ensure { ... }` scope-exit cleanup blocks work seamlessly with Loom Proof:
- Active `Ensure { ... }` blocks are symbolically executed in LIFO order along **every** exit path (`Give`, `Exit`, `Skip`, and `Try` errors) before `Guarantees:` and leak-freedom are checked.
- Operations inside `Ensure { ... }` (such as `Release(Ptr)` or `Zeroize(Secret_Key)`) are themselves verified for AoRTE and discharge resource-leak and `Secret`-zeroization proofs.

---

## 4. What Loom Proof Automatically Proves (AoRTE & Safety)

Inside every `Block` with a `Proves` section, Loom Proof automatically checks:

1. **Integer Overflow**: `+`, `-`, `*` on `Signed_8..64` and `Unsigned_8..64` (unless `Wrapping(...)` is explicitly used).
2. **Bit-Shift Bounds**: `0 <= rhs < bitwidth` for `lsl` and `lsr`.
3. **Division & Modulo Safety**: `rhs != 0` and signed `MIN / -1` overflow.
4. **Value-Preserving Narrowing Casts (`as`)**: Proves `expr` fits within the target type's range when narrowing (e.g., `Unsigned_64` to `Signed_32`).
5. **Array & Slice Bounds**: `1 <= idx and idx <= Arr.Length` (1-based indexing).
6. **Pointer & Resource Safety**: Non-null dereferences, anti-aliasing of mutable pointer arguments, no double-`Release`, and no leaked `Allocate` resources.
7. **Domain & `range` Checks**: `Sqrt(x)` requires `x >= 0`, and `range min..max` assignments must stay in bounds.
   - **Zero-Overhead Elision**: Proven `range` checks automatically elide `__loom_range_trap` calls in generated machine code.
8. **Data-Flow & Definite Assignment**: Rejects uninitialized local reads and undeclared global `Reads:`/`Writes:`.

---

## 5. Reading Counterexamples & Fixing Failed Proofs

When a proof fails, Loom Proof prints the exact check that failed and a **concrete Z3 counterexample** showing inputs that break it:

```text
error[E2001]: [Loom Proof] integer overflow in '+' in Block 'Sum_Prefix'
  (counterexample: Total_loop_5 = 9223372034707292161, N = 1, I_loop_6 = 0)
```

How to fix common failures:
1. **Missing `Given:` precondition**: Add bounds on inputs (e.g., `Given: Cap > 0`, `Given: N <= 1000`).
2. **Weak `holding(...)` invariant**: Inside a loop, the solver only knows what you state in `holding(...)`. Add upper/lower bounds on accumulators (e.g., `Total <= (I as Signed_64) * 1000`).
3. **Solver returned `unknown`**: Usually caused by nonlinear multiplication (`x * y` where both vary). Add an intermediate `Prove(...)` lemma or constrain inputs with tighter `range` / `Given:` bounds.
4. **Incremental Proof Cache**: Proven Verification Conditions are cached in `.loom_proofs` in your project directory so unchanged `Block`s re-verify almost instantaneously.
