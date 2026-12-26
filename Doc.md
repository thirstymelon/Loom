This documentation contains tutorials for beginners with basic programming knowledge.
---

## 1. Blocks, Structure and Preferred Style

### First, let's look at the Preferred Style for Loom.

Every loom source file(`File_Name.loom`) starts with `Module <File_Name>` at the very top. Unlike functions in other programming languages, Loom uses `Block`(s) and multiple Sections inside a Block.

- **Naming**: Always use `Pascal_Case` for Naming Variables, Blocks and everything and f`UPPER_SNAKE_CASE` for `Constant`s.
- **Initialization**: Always initialize variables during declaration to avoid bugs and sleepless nights.

There are two types of Blocks in Loom.
1. **Regular Block** : Does not Give(return) any value
2. **Giving Block** : Gives(returns) a value of declared data type(`T`)

### Let's start with installing the toolchain and creating a new Loom project.

- First install the Loom toolchain from Loom [GitHub releases](https://github.com/thirstymelon/Loom/releases). **Currently Loom has toolchain for only Apple Silicon(macOS). I will bring-up support for Arm64(Linux, Windows) and X86_64(Linux, Windows) soon**.

- Once you installed the toolchain, you can use the CLI tool called `loom` for everything like from compiling code, debugging, installing new toolchains, installing new libraries. We don't have much libraries at this time but you got the point.

- Once you installed the toolchain, create a new Loom project by typing
    `loom new Example` in your terminal. This creates the complete project directory.

- Open the project directory in your code editor and open `src/main.loom` file. This is our main file. Every Loom file is called a `Module`. We can have multiple Modules, we will look at it later.

- Once you open the `main.loom` file, you can see there is already some code like in the below. Now we will learn what a Block is.

```loom
Module Main

Block Main
    Implements
        Print("Hello, Loom!\n")
End Main
```
### Now let's look at the structure of a Loom source file and Blocks.
1. `Module <File_Name>` : This should be at the top of every Loom file. This tells the compiler that this is a Module and this can be used in other Modules by importing it.

2. `Block Main` : This is the main function and entry point for our code.

> [!WARNING]
> There should be only one `Main` Block in the entire codebase.

3. Now this is where Loom structure rules comes. Every Block will have multiple sections
    - **Takes** : This section defines the Block parameters
    - **Produces** : It defines the return type of the Block
    - **Declares** : All the variables should only be declared in this section. Defining any variables outside this section are invalid.
    - **Implements** : This section will have the actual code of the Block.

This looks overwhelming and feels unnecessary just to Print "Hello Loom". But Loom is designed for absolute type safety and clear English-like syntax with some strict rules.

> [!NOTE]
> ***Should I write each section for every Block?*** - No. You can omit(remove) empty sections in any Block.

First let's look at a Block with all the sections and then we omit each section one by one.

```loom
Block Add
Takes
    A : Signed_64
    B : Signed_64
Produces Signed_64
Declares
    Result : Signed_64 = 0
Implements
    Result = A + B
    Give Result
End Add

Block Main
Declares
    First_Num : Signed_64 = 4
    Second_Num : Signed_64 = 5
    Value : Signed_64 = 0
Implements
    Value = Add(First_Num, Second_Num)
    Print(Value)
End Main
```

- Like I said, `Takes` Section defines the Block parameters. In the `Add` Block, it takes two parameters of `Signed_64` type.

> [!WARNING]
> `Main` Block should not contain `Takes` and `Produces` sections and will not take any arguments explicitly.

- Next is the `Produces` Section, `Add` Block returns the `Signed_64` type.
- Then comes the `Declares` Section with one variable `Result` of type `Signed_64`.
- Finally the `Implements` Section with the actual code. We have added `A` and `B` and stored its value in `Result` Variable.
- Then there is a new keyword `Give`, this is the `return` keyword for Loom. So the `Add` Block returns `Result` Variable. We called the `Add` Block in the `Main` Block and Print its value.
- As you can see we will use `Print()` for printing a message, variable, etc. We will look at it in next tutorials.

### Now let's start omitting each unnecessary Sections one by one.
In the `Add` Block, we can remove the `Result` variable and `Give` the final Value directly. So the `Add` Block will look like this without any `Declares` Section

```loom
Block Add
Takes
    A : Signed_64
    B : Signed_64
Produces Signed_64
Implements
    Give (A + B)
End Add
```

We have successfully remove a Section and the code still compiles and runs without any errors.

Now let's remove the `Implements` Section.

```loom
Block Add
Takes
    A : Signed_64
    B : Signed_64
Produces (A + B)
End Add
```

Earlier I told that we should write the code only inside the `Implements` Section but we have eliminated that Section and the code still works perfectly. This is a small trick in Loom used to minimise the Code as much as possible.

For any Giving(returning) Block, if the code can be written in a single line, then it can be written in the `Produces` Section without any Giving value type and `Implements` Section.

For non-Giving Block, there will be no `Produces` Section so we have to write the code in `Implements` Section. But there is a trick for this as well. We will see that soon.

> [!TIP]
> As we are not defining the return type, try to keep the code as minimal as possible or write the code in `Implements` Section to avoid bugs.

Now let's remove some Sections in the `Main` Block.

```loom
Block Main
Declares
    First_Num : Signed_64 = 4
    Second_Num : Signed_64 = 5
    Value : Signed_64
Implements
    Value = Add(First_Num, Second_Num)
    Print(Value)
End Main
```

In the `Declares` Section, you can keep the Variable declaration or just pass the raw arguments to the Block calls. I will remove the `Declares` Section. So now the code looks like this.

```loom
Block Main
Implements
    Print(Add(4, 5))
End Main
```

Now the `Main` Block looks way smaller than before. Let's take this even further. Now the final trick is, in any Block, even in `Main` Block,  if there are no Sections other than `Implements`, then we can completely remove the `Implements` keyword even if the code is one line or 100 lines.

So our `Main` Block will look like this.

```loom
Block Main
    Print(Add(4, 5))
End Main
```

Now let's see our full code.

```loom
Module Main

Block Add
Takes
    A : Signed_64
    B : Signed_64
Produces (A + B)
End Add

Block Main
    Print(Add(4, 5))
End Main
```

See how small the code has become. Feel free to remove the unwanted Sections to make the code smaller. Now write the code yourself and build it with `loom build` or directly run it with `loom run` in the terminal.

### Now a quick recap of what we have learned so far
- Every Loom source file should have "`Module <File_Name>`" at the top of the file.
- Entire Loom project should have only one `Main` Block
- In a Block, every empty Section can be omitted. If there are no section other than `Implements` Section, we can remove the `Implements` keyword even if it is `Main` Block and contains multiple lines of code.
> [!IMPORTANT]
> Giving Blocks should contain `Produces` keyword even if there are no other sections.

## 2. Data Types

Now that we have learned the structure of a Loom file, Block and its rules, let's see what data types Loom has.


### 2.1 Primitive Scalar Types

These are the basic data types.

| Type | Bit Width | Description & Literals |
| :--- | :--- | :--- |
| `Signed_8` | 8-bit | Signed integer (`-128 .. 127`) |
| `Signed_16` | 16-bit | Signed integer (`-32_768 .. 32_767`) |
| `Signed_32` | 32-bit | Signed integer (`-2_147_483_648 .. 2_147_483_647`) |
| `Signed_64` | 64-bit | Signed integer |
| `Unsigned_8` | 8-bit | Unsigned integer (`0 .. 255`), e.g. `0b1111_0000` |
| `Unsigned_16` | 16-bit | Unsigned integer (`0 .. 65_535`), e.g. `0xCAFE` |
| `Unsigned_32` | 32-bit | Unsigned integer (`0 .. 4_294_967_295`) |
| `Unsigned_64` | 64-bit | Unsigned integer |
| `Float_32` | 32-bit | IEEE-754 single-precision float (`1.5 as Float_32`) |
| `Float_64` | 64-bit | IEEE-754 double-precision float (`3.14159`) |
| `Boolean` | 1-bit | `True` or `False` |
| `Character` | 32-bit | Unicode scalar (`'A'`, `'\n'`) |
| `String` | Pointer | Immutable UTF-8 string literal/view (`"hello"`) |

> [!IMPORTANT]
> All the `Primitive` Data Types are mutable, but `String` is immutable.

### 2.2 Ranged & Qualified Types

Loom supports `Ranged` and other special Types for strict bounds and limits checked at compile time.

- **Ranged integers / floats**: We can declare custom range for both Integers and Floats. For Example: `Score : Signed_32 Range 0 .. 100 = 85` (If the value not in bound, the compiler shows error.).
- **Constants**: Now we will learn about a special Block called `Global`. It is used to declare Global variables, Constants, etc. Global Variables should only be declared inside `Global Block`. Each file may or may not have a `Global Block` but each file should have at most one `Global Block`.

  ```loom
  Block Global
  Declares
      MAX_BUFFER : Constant Unsigned_32 = 4096
  End Global
  ```

- **Type Qualifiers**:
  - `Volatile T`: This keyword tells the compiler that a variable's value can change unexpectedly outside the normal flow of the code and prevents the compiler from optimizing that variable. Here `T` is nothing but a Data Type(Signed_32, Unsigned_64, Float_64, etc). We will use `T` more often in this tutorial.

  - `Secret T`: This is probably the one of the coolest feature in Loom. This keyword treats the Variable as a classified credential and prevents it from leaking unless user explicitly calls `Declassify(...)`. Secret Variables Cannot be printed with `Print` or cannot do operations with other secret or non-secret types without `Declassify(...)`. To completely erase the Secret Variable, we can use `Zeroize(...)` with volatile .

  - `Unique T`: This is another type safety feature for type identity so two `Unique` aliases cannot be mixed. We cannot use one `Unique` Variable with other Unique or regular Variable.

  - `Unit Name : T`: One more type safety feature to declare Physical and Mathematical units. No two different `Unit` Variables can be mixed together but can be used with regular Variables but [Terms and Conditions](#) Apply. We will see those later.

### 2.3 Dynamic types and Collection

| Type | Indexing / Semantics | Key Operations |
| :--- | :--- | :--- |
| `T Array[N]` | Fixed stack array, **1-based** (`1 .. N`) | `Arr[1]`, `Arr.Length`, `Arr[2 .. 4]` |
| `T Slice` | Non-owning contiguous view, **1-based** | `Slice(Address(Arr[1]), Arr.Length)`, `S[1 .. 3]` |
| `Text[N]` | Heap-backed growable UTF-8 string | `+=`, `.Length`, `.Capacity`, `To_String` |
| `T Vector[N]` | Heap-backed growable dynamic array | `.Push(v)`, `.Pop()`, `.Length`, `.Capacity`, `.Contains(v)`, `.Index(v)`, `.Index_All(v)`, `.Clear()` |
| `HMap[K : V]` | Heap-backed hash map | `Map[Key] = Val`, `.Contains(k)`, `.Remove(k)`, `.Length`, `.Clear()` |
| `(T1, T2)` | Lightweight tuple | Multi-value returns and destructuring |
| `Record` | Value product type | `Point{ X: 1.0, Y: 2.0 }`, `Packed Record ... Align N`, `Big_Endian` / `Little_Endian` |
| `Tagged Record` | Single-inheritance polymorphic record | `Inherits Base`, virtual method dispatch on `Ptr` / value |
| `Enum` | Strongly typed enumeration | Optional underlying width (`Enum Status : Unsigned_8`); values are optional |
| `T Pointer` | Raw pointer (`Null` default) | `Address(X)`, `Deref(P)`, `Allocate(N)`, `Resize(P, N)`, `Release(P)` |
| `T Smt_Pointer` | Reference-counted smart pointer | `Make_Smt(val)`, `Smt_Count(sp)`, `Deref(sp)` |
| `Block_Pointer(T1, T2)` | First-class function pointer | Indirect calls and callbacks |


---

## 3. Operators, Control Flow and Pattern Matching

### 3.1 Arithmetic, `Wrapping(...)` and Type Casting

In Loom, integer `+`, `-`, `*`, and `/` are checked for overflow by default. If the compiler detects that an operation might overflow the type width, it warns you or inserts a runtime trap. When you want wraparound (for example in counters, hashes, or bit math), wrap the expression in `Wrapping(...)`.

For type conversions, Loom never does implicit conversions. Use `as` to convert explicitly between types (`Value as Float_64`).

```loom
Module Main

Block Main
Declares
    Counter : Unsigned_8 = 250
    Ratio   : Float_64 = 0.0
Implements
    Counter = Wrapping(Counter + 10)        // Wraps around cleanly to 4
    Ratio = (Counter as Float_64) / 255.0   // Explicit cast using 'as'
    Print("Counter = <Counter>, Ratio = <Ratio>")
End Main
```

- **Arithmetic operators**: `+`, `-`, `*`, `/`, `Mod` (or `%`), `Pow` (`Pow(A, B)`).
- **Bitwise operators (ALWAYS UPPERCASE)**: `AND`, `OR`, `XOR`, `NOT`, `LSL` (shift left), `LSR` (shift right). Legacy symbols (`&`, `|`, `^`, `~`) are removed in Loom 2.0.0 and rejected at lex time.
- **Logical operators (ALWAYS lowercase)**: `and`, `or`, `not`. Mixed-case spellings (`And`, `Or`, `Not`) are rejected so logical and bitwise code can never be confused.

```loom
Module Main

Block Main
Declares
    Flags : Unsigned_32 = 0b0000_1010
    Mask  : Unsigned_32 = 0b0000_1100
    Out   : Unsigned_32 = 0
    Ready : Boolean = True
Implements
    # Bitwise operations use UPPERCASE keywords
    Out = (Flags OR Mask) AND (NOT 0b0000_0001)
    Out = Out XOR 0b0000_0010

    # Logical operations use lowercase keywords
    If (Ready and not False) or (Out == 0)
        Print("Flags combined = 0x<Out:x>")
    End If
End Main
```

### 3.2 Conditionals (`If` / `Else If` / `Else`)

Conditionals use `If`, `Else If`, and `Else`, and always close with `End If`. Remember: `End` closes `Block`, `Loop`, `If`, `Match`, `Record`, and `Enum` constructs.

```loom
Module Main

Block Main
Declares
    Score : Signed_32 = 85
Implements
    If Score >= 90
        Print("Grade A")
    Else If Score >= 75
        Print("Grade B")
    Else
        Print("Grade C")
    End If
End Main
```

### 3.3 Loops (`Loop`, `While`, `Until`, `In`, and `Max N`)

Loom has only one loop keyword: `Loop`. You can write an infinite loop
```loom
Loop
    Print(This is an Infinite Loop)
End Loop
```
Conditional Loops with `Loop While`, `Loop Until`

```loom
Loop While Condition
    Print(This Loop runs While the Condition is true)   # Loop stops if condition is false
End Loop

Loop Until Condition
    Print(This Loop runs Until the Condition is true)   # Loop stops if condition is true
End Loop
```

You can also iterate over ranges and collections with `Loop ... In`.

```loom
Loop Index, Value In Num_Array
    Print("Index: <Index> OR Value : <Value>")
End Loop
```

Use `Exit` to break out of a loop and `Skip` to jump to the next iteration.

For real-time and safety-critical code, attach `max N` to any loop so the compiler proves a finite Worst-Case Execution Time (WCET) instead of reporting an unbounded loop.

```loom
Module Main

Block Sum_Bounded
Takes
    Limit : Unsigned_32
Produces Unsigned_32
Declares
    Total : Unsigned_32 = 0
    I     : Unsigned_32 = 1
Implements
    Loop While (I <= Limit) Max 10  # Iterates at-most 10 times
        If I == 5
            I = Wrapping(I + 1)
            Skip
        Else If I > 8
            Exit
        End If
        Total = Wrapping(Total + I)
        I = Wrapping(I + 1)
    End Loop

    Loop J In 1 .. 3
        Total = Wrapping(Total + (J as Unsigned_32))
    End Loop
    Give Total
End Sum_Bounded

Block Main
    Print(Sum_Bounded(10))
End Main
```

### 3.4 Pattern Matching (`Match`)

`Match` compares a value against literals, inclusive ranges (`1 .. 9`), tuples, or records. You can add conditions with `where`, and you must include a `Default:` branch so no case is missed.

```loom
Module Main

Block Check_Status
Takes
    Code  : Signed_32
    Retry : Boolean
Implements
    Match Code
        When 200:
            Print("OK")
        When 400 .. 499 Where Code == 404:
            Print("Not Found")
        When 500 .. 599 Where Retry:
            Print("Retrying request")
        Default:
            Print("Status: <Code>")
    End Match
End Check_Status

Block Main
    Check_Status(404, False)
End Main
```

---

## 4. Error Handling, `Block_Pointer`, Closures and Generics

### 4.1 Error Handling (`Produces T or Error`, `Try`, `.On_Error`)

Giving Blocks can Give a single value or an error. When a Block can fail, declare `Produces T or Error_Type`. Inside the caller, use `Try` to propagate the error automatically up to the caller, or handle it inline with `.On_Error(Panic | Ignore | Propagate)`.

#### Example 1: Propagating errors with `Try`
```loom
Module Main

Enum Div_Err
    By_Zero
End Div_Err

Block Safe_Div
Takes
    A : Signed_32
    B : Signed_32
Produces Signed_32 or Div_Err
Implements
    If B == 0
        Give Div_Err.By_Zero
    End If
    Give A / B
End Safe_Div

Block Compute
Takes
    V : Signed_32
Produces Signed_32 or Div_Err
Declares
    Q : Signed_32 = 0
Implements
    Q = Try Safe_Div(100, V)
    Give Q + 1
End Compute

Block Main
Declares
    Res : Signed_32 or Div_Err = 0
Implements
    Res = Compute(4)
    Print(Res)
End Main
```

#### Example 2: Inline error handling with `.On_Error(...)`
Use `.On_Error(Panic)` when an error should halt immediately, or `.On_Error(Ignore)` when you want to continue safely.
```loom
Module Main

Enum Parse_Err
    Empty_Input
End Parse_Err

Block Parse_Port
Takes
    Raw : String
Produces Signed_32 or Parse_Err
Implements
    If Raw == ""
        Give Parse_Err.Empty_Input
    End If
    Give 8080
End Parse_Port

Block Main
Declares
    Port : Signed_32 = 0
Implements
    Port = Parse_Port("8080").On_Error(Panic)
    Print("Port = <Port>")
End Main
```

### 4.2 `Block_Pointer`

A `Block_Pointer` stores the address of a Block inside a variable so you can pass behavior as an argument, build callback tables, or swap algorithms at runtime without branching. Declare the parameter types inside `Block_Pointer(T1, T2)` (or `Block_Pointer()` if it takes no parameters).

```loom
Module Main

Block Double_Val
Takes
    X : Signed_32
Produces Signed_32
Implements
    Give X * 2
End Double_Val

Block Apply
Takes
    Fn  : Signed_32 Block_Pointer(Signed_32)
    Val : Signed_32
Produces Signed_32
Implements
    Give Fn(Val)
End Apply

Block Main
Declares
    Callback : Signed_32 Block_Pointer(Signed_32) = Double_Val
    Result   : Signed_32 = 0
Implements
    Result = Apply(Callback, 21)
    Print("Result = <Result>")
End Main
```

### 4.3 Closures

Closures let you write short, unnamed inline Blocks on a single line using `(Param : Type) => Expr`, without writing a full `Block ... End` declaration. They are ideal when passing a quick transformation or predicate to a higher-order Block that accepts a `Block_Pointer`.

```loom
Module Main

Block Transform
Takes
    Fn  : Signed_32 Block_Pointer(Signed_32)
    Val : Signed_32
Produces Signed_32
Implements
    Give Fn(Val)
End Transform

Block Main
Declares
    Out : Signed_32 = 0
Implements
    Out = Transform((X : Signed_32) => X * 3 + 1, 10)
    Print("Closure output = <Out>")
End Main
```

### 4.4 Generics and `Requires` Constraints

Generics let you write one Block or Record that works across multiple types using `[T]` type parameters. The compiler monomorphizes (specializes) a separate machine-code version for each concrete type you pass, so there is zero runtime boxing or overhead.

Suppose if you want a Block to support multiple Data types at the same time, you can do it with Generics.

> [!NOTE] In Generic, T for all the variables should be same. If you pass Signed_64, then all the variables with T will be of Signed_64

**What `Requires` is and how to use it**: Often a generic Block only makes sense for certain categories of types—for example, `A + B` requires numbers, not `Boolean` or `File_Handle`. Adding `Requires T : Constraint` right below `Block Name[T]` tells the compiler to reject invalid type arguments with a clear compile-time error. Available constraints include `Numeric`, `Integer`, `Signed`, `Unsigned`, `Float`, `Comparable`, and `Copyable` (or multiple constraints in parentheses: `Requires (T : Numeric, U : Comparable)`).

```loom
Module Main

Block Pick_First[T] Requires T : Comparable
Takes
    A : T
    B : T
Produces T
Implements
    Give A
End Pick_First

Block Add_Numbers[T] Requires T : Numeric
Takes
    A : T
    B : T
Produces T
Implements
    Give A + B
End Add_Numbers

Block Main
Declares
    Num : Signed_32 = 0
    Flt : Float_64 = 0.0
    Msg : String = ""
Implements
    Num = Add_Numbers[Signed_32](10, 20)
    Flt = Add_Numbers[Float_64](1.5, 2.5)
    Msg = Pick_First[String]("first", "second")
    Print("Num = <Num>, Flt = <Flt>, Msg = <Msg>")
End Main
```

---

## 5. Collections - `Array`, `Slice`, `Text`, `Vector` and `HMap`

Every sequence and string in Loom (`Array`, `Slice`, `Vector`, `Text`, `String`) uses **1-based indexing**: the first element is always at index `1`, and the last element is at index `.Length`. Accessing index `0` or an index greater than `.Length` traps at runtime (or fails at compile time if known).

### 5.1 `Array` (Fixed-Size Stack Array)

An `Array[N]` allocates `N` elements of type `T` directly on the stack (no heap allocation). Its size `N` must be a compile-time constant, making it fast and safe for embedded targets too.

```loom
Module Main

Block Main
Declares
    Scores : Signed_32 Array[4] = {10, 20, 30, 40}
    Total  : Signed_32 = 0
Implements
    Scores[2] = 25
    Loop V In Scores
        Total = Total + V
    End Loop
    Print("First = <Scores[1]>, Len = <Scores.Length>, Total = <Total>")
End Main
```

### 5.2 `Slice` (Non-Owning Contiguous View)

A `Slice` borrows a contiguous range of elements without copying them. You can pass an `Array` slice to a Block using `Arr[Start .. End]` or `Slice(Address(Arr[1]), Arr.Length)`.

```loom
Module Main

Block Sum_Slice
Takes
    Items : Signed_32 Slice
Produces Signed_32
Declares
    Total : Signed_32 = 0
Implements
    Loop V In Items
        Total = Total + V
    End Loop
    Give Total
End Sum_Slice

Block Main
Declares
    Data : Signed_32 Array[5] = {5, 10, 15, 20, 25}
    Part : Signed_32 Slice = Data[2 .. 4]
Implements
    Print("Middle sum = <Sum_Slice(Part)>")
End Main
```

### 5.3 `Text` (Growable Heap String)

Unlike `String` (which is immutable), `Text` is a mutable, heap-backed UTF-8 string buffer. Append to it with `+=`, inspect `.Length` and `.Capacity`, and convert it to a `String` view with `To_String`.

```loom
Module Main

Block Main
Declares
    Greeting : Text[32]
Implements
    Greeting += "Hello, "
    Greeting += "Loom!"
    Print("<Greeting> (len=<Greeting.Length>, cap=<Greeting.Capacity>)")
End Main
```

### 5.4 `Vector` (Growable Dynamic Array)

`Vector` is a heap-backed dynamic list that grows automatically as you push elements. It supports `.Push(v)`, `.Pop()`, `.Length`, `.Capacity`, `.Contains(v)`, `.Index(v)`, `.Index_All(v)`, and `.Clear()`.

In Vector, `.Index(v)` returns the index of first match but `.Index_All(v)` returns the tuple of Indices of all matches.

```loom
Module Main

Block Main
Declares
    Nums : Signed_32 Vector[4]
Implements
    Nums.Push(10)
    Nums.Push(20)
    Nums.Push(30)
    Print("Item 1 = <Nums[1]>, Len = <Nums.Length>, Has 20 = <Nums.Contains(20)>")
    Nums.Clear()
    Print("After Clear, Len = <Nums.Length>")
End Main
```

### 5.5 `HMap` (Hash Map)

`HMap[Key : Value]` stores key-value pairs with fast average $O(1)$ lookup. Assign with `Map[Key] = Value`, check membership with `.Contains(Key)`, remove with `.Remove(Key)`, and query `.Length`.

```loom
Module Main

Block Main
Declares
    Ages : HMap[String : Signed_32]
Implements
    Ages["Ada"] = 36
    Ages["Linus"] = 54
    Print("Ada = <Ages[\"Ada\"]>, Has Bob = <Ages.Contains(\"Bob\")>, Count = <Ages.Length>")
    Ages.Remove("Linus")
    Print("After Remove, Count = <Ages.Length>")
End Main
```

---

## 6. `Record`, `Packed Record`, `Tagged Record` and `Enum`

Loom separates data grouping, binary wire layout, polymorphism, and enumerations into four distinct constructs:

| Construct | Purpose | Key Difference |
| :--- | :--- | :--- |
| `Record` | Plain value struct | Compiler may add alignment padding between fields for CPU speed. |
| `Packed Record` | Exact binary / register layout | Removes padding (`Align N`, `Big_Endian` / `Little_Endian`); used for network packets and MMIO. |
| `Tagged Record` | Inheritance & virtual dispatch | Carries a vtable pointer so child types can `Inherits Base` and override Blocks dynamically. |
| `Enum` | Named discrete states | Stored as an integer (`Signed_32` by default, or `: Unsigned_8`, etc.); values are optional. |

### 6.1 `Record` Example
```loom
Module Main

Record Point
    X : Float_64
    Y : Float_64
End Point

Block Main
Declares
    P : Point = Point{ X: 3.0, Y: 4.0 }
Implements
    Print("Point = (<P.X>, <P.Y>)")
End Main
```

### 6.2 `Packed Record` Example
In `Big_Endian Packed Record Net_Header Align 1`, every keyword controls how bytes sit in memory:
- **`Big_Endian`**: Stores multi-byte fields (like `Unsigned_16`) with the most significant byte first, matching standard network byte order (use `Little_Endian` for x86/ARM hardware buffers).
- **`Packed`**: Removes all compiler-inserted padding bytes between fields so fields sit back-to-back in memory.
- **`Record`**: Declares a value struct type.
- **`Net_Header`**: The name of this Record type.
- **`Align 1`**: Sets the struct's byte alignment to 1 byte (instead of rounding up to 2, 4, or 8 bytes), ensuring `SizeOf(Net_Header)` is the exact sum of its fields.
```loom
Module Main

Big_Endian Packed Record Net_Header Align 1
    Version : Unsigned_8
    Length  : Unsigned_16
End Net_Header

Block Main
Declares
    Hdr : Net_Header = Net_Header{ Version: 2, Length: 512 }
Implements
    Print("Packet v<Hdr.Version>, bytes=<Hdr.Length>")
End Main
```

### 6.3 `Tagged Record` Example
```loom
Module Main

Tagged Record Animal
    Legs : Unsigned_8
End Animal

Tagged Record Dog Inherits Animal
    Bark_Volume : Unsigned_8
End Dog

Block Print_Legs
Takes
    A : Animal Pointer
Implements
    Print("Animal has <Deref(A).Legs> legs")
End Print_Legs

Block Main
Declares
    D : Dog = Dog{ Legs: 4, Bark_Volume: 80 }
Implements
    Print_Legs(Address(D))
End Main
```

### 6.4 `Enum` Example
Assigning numeric values to `Enum` variants is completely optional—only specify them when an external protocol or hardware register requires exact numbers.
```loom
Module Main

Enum Traffic_Light : Unsigned_8
    Red
    Yellow
    Green
End Traffic_Light

Block Main
Declares
    Signal : Traffic_Light = Traffic_Light.Green
Implements
    Match Signal
        When Traffic_Light.Red:
            Print("Stop")
        When Traffic_Light.Yellow:
            Print("Caution")
        Default:
            Print("Go")
    End Match
End Main
```

---

## 7. Memory Management, RAII (`Ensure`, `Drop`) and File I/O

### 7.1 Manual Heap (`Allocate`, `Resize`, `Release`)

When you do not know how much memory you need until the program runs, you allocate memory on the heap:
- **`Allocate(bytes)`**: Requests a contiguous block of `bytes` from the system allocator and returns a `Pointer` to the start of that block.
- **`Resize(ptr, new_bytes)`**: Grows or shrinks an existing heap allocation to `new_bytes`, preserving existing data up to the smaller size and returning the updated `Pointer`.
- **`Release(ptr)`**: Returns the heap memory back to the operating system. Always pair every `Allocate` with `Release` (usually inside `Ensure`) so memory never leaks.

```loom
Module Main

Block Main
Declares
    Buf : Unsigned_8 Pointer = Allocate(32)
Implements
    Ensure { Release(Buf) }
    Buf = Resize(Buf, 64)
    Print("Allocated 32 bytes and resized to 64 bytes safely")
End Main
```

### 7.2 Ownership and Borrowing Rules

Loom enforces memory safety at compile time without a garbage collector using three explicit ownership operations:
- **`Move`**: Transfers ownership of a variable or heap pointer to a new owner. After a `Move`, the original variable cannot be used again (preventing double-free and use-after-free).
- **`Copy`**: Explicitly duplicates a value so both the original and the copy remain valid and independent.
- **`Borrow`**: Temporarily lends read/write access to a value without transferring ownership; the borrower cannot `Release` it or outlive the owner's stack frame.
- **Static Borrow Rules**: The compiler rejects freeing the same pointer twice (double-free), reading a pointer after `Release` (use-after-free), and returning `Address(Local_Var)` from a Block (stack escape).

```loom
Module Main

Block Read_Value
Takes
    Val : Signed_32
Implements
    Print("Borrowed value = <Val>")
End Read_Value

Block Main
Declares
    X      : Signed_32 = 50
    Moved  : Signed_32 = 0
    Copied : Signed_32 = 0
Implements
    Read_Value(Borrow(X))
    Copied = Copy(X)
    Moved = Move(X)
    Print("Copied = <Copied>, Moved = <Moved>")
End Main
```

### 7.3 Smart Pointers (`T Smt_Pointer`)

Raw pointers (`T Pointer`) require you to track manually when `Release` should run. When multiple parts of your program need to share ownership of the same heap value—and you cannot tell ahead of time which part will finish last—declare `Shared : Signed_32 Smt_Pointer = Make_Smt(42)` (or initialize from `Allocate`/`Address`).

Why `Smt_Pointer` is useful:
- It keeps an automatic reference count (`Smt_Count(Shared)`).
- Every time `Shared` is shared, the count increments; when a scope exits, the count decrements.
- When the reference count hits `0`, Loom frees the memory automatically—zero leaks and zero double-frees.

```loom
Module Main

Block Main
Declares
    Shared : Signed_32 Smt_Pointer = Make_Smt(42)
Implements
    Print("Value = <Deref(Shared)>, RefCount = <Smt_Count(Shared)>")
End Main
```

### 7.4 RAII with `Ensure` and `Drop`

- **`Ensure { ... }`**: Cleanup statements inside `Ensure` always run in reverse (LIFO) order when the Block exits—whether normally, via `Give`, or via `Exit`. A Block may have one consolidated `Ensure` section.
- **`Drop`**: Define `Drop` inside a `Record` to run custom cleanup automatically whenever an instance of that `Record` goes out of scope.

```loom
Module Main

Record Temp_Resource
    Id : Signed_32
    Drop
        Print("Dropping resource #<Id>")
End Temp_Resource

Block Main
Declares
    Res : Temp_Resource = Temp_Resource{ Id: 7 }
Implements
    Ensure { Print("Ensure cleanup ran before exit") }
    Print("Using resource #<Res.Id>")
End Main
```

### 7.5 File I/O (`File_Handle`)

On Native targets, `File_Handle` gives you safe file stream operations:
- **`File.Open(path, mode)`**: Opens a file at `path`. Supported modes are `"r"` (read), `"w"` (write/truncate), `"a"` (append), `"r+"` (read/write), and `"w+"` (create/read/write).
- **`File.Write(val)` / `File.Write_Line(val)`**: Writes strings, numbers, or values to the open file (`Write_Line` appends a newline).
- **`Read_All(path)`**: Reads an entire file's contents into a `String`.
- **`Seek_File(File, offset, whence)`**: Moves the file cursor (`0` = start, `1` = current, `2` = end).
- **`File.Close()`**: Closes the handle and flushes buffers. Always place `File.Close()` inside `Ensure` so files close even on early returns.

```loom
Module Main

Block Main
Declares
    File    : File_Handle
    Content : String = ""
Implements
    File.Open("/tmp/loom_doc_io.txt", "w")
    Ensure { File.Close() }
    File.Write("Line 1 ")
    File.Write_Line("complete")
    File.Close()

    File.Open("/tmp/loom_doc_io.txt", "a")
    File.Write_Line("Line 2 appended")
    File.Close()

    Content = Read_All("/tmp/loom_doc_io.txt")
    Print("File contents:\n<Content>")
End Main
```

---

## 8. Concurrency (`Spawn`, `Join`, `Lock M { ... }`, `Channel`, `Atomic`)

Concurrency lets your program perform multiple tasks at the same time across CPU cores without blocking the main thread. Loom gives you five tools that cover every concurrency pattern:

### 8.1 `Spawn` and `Join`
- **`Spawn`**: Launches a Block in the background on a worker thread and immediately returns a `Task_Handle` without waiting. Useful for running slow I/O, network requests, or heavy math in parallel.
- **`Join`**: Pauses the current Block until the `Task_Handle` finishes and returns whatever value the Block produced via `Give` (you can also pass a timeout with `Join T Within ms`).

```loom
Module Main

Block Worker
Takes
    Id : Signed_32
Produces Signed_32
Implements
    Give Id * 10
End Worker

Block Main
Declares
    T1  : Signed_32 Task_Handle
    T2  : Signed_32 Task_Handle
    Sum : Signed_32 = 0
Implements
    T1 = Spawn Worker(3)
    T2 = Spawn Worker(4)
    Sum = (Join T1) + (Join T2)
    Print("Combined result = <Sum>")
End Main
```

### 8.2 `Mutex` and `Lock M { ... }`
When two spawned tasks try to read and update the same variable at the exact same time, a race condition corrupts the data. A `Mutex` (mutual exclusion lock) guarantees only one task can enter the `Lock M { ... }` section at a time, and automatically unlocks when the `{ ... }` block finishes.

```loom
Module Main

Block Main
Declares
    M      : Mutex
    Shared : Signed_32 = 0
Implements
    Lock M {
        Shared = Shared + 10
    }
    Print("Protected value = <Shared>")
End Main
```

### 8.3 `Channel`
A `Channel` is a thread-safe queue for sending messages directly from one task to another (`Channel_Create`, `Channel_Send`, `Channel_Receive`, `Channel_Try_Receive`, `Channel_Close`). Instead of sharing memory with locks, one task sends data into the channel and another receives it in FIFO order.

```loom
Module Main

Block Producer
Takes
    Ch : Signed_32 Channel
Implements
    Channel_Send(Ch, 99)
    Channel_Close(Ch)
End Producer

Block Main
Declares
    Ch  : Signed_32 Channel = Channel_Create[Signed_32](4)
    T   : No_Type Task_Handle
    Msg : Signed_32 = 0
Implements
    T = Spawn Producer(Ch)
    Msg = Channel_Receive(Ch)
    Join T
    Print("Received from channel: <Msg>")
End Main
```

### 8.4 `Atomic`
An `Atomic` variable performs lock-free hardware atomic operations directly on the CPU—no `Mutex` needed. Use `.Store(val)`, `.Load()`, `.Fetch_Add(delta)`, `.Fetch_Sub(delta)`, and `.CAS(expected, desired)` for high-speed counters and flags shared across threads.

```loom
Module Main

Block Main
Declares
    Counter : Signed_32 Atomic
    Old     : Signed_32 = 0
    Val     : Signed_32 = 0
    Swapped : Boolean = False
Implements
    Counter.Store(10)
    Old = Counter.Fetch_Add(5)
    Swapped = Counter.CAS(15, 20)
    Val = Counter.Load()
    Print("Old = <Old>, Swapped = <Swapped>, Val = <Val>")
End Main
```

---

## 9. Low-Level and Safety-Critical Features

Each low-level and safety-critical feature in Loom solves a distinct problem:

| Feature | How it differs & why it exists | Where it is used |
| :--- | :--- | :--- |
| `Unsafe { ... }` | Explicitly marks a small block where raw pointer dereferencing (`Deref(Ptr)`) or inline assembly is allowed. Everything outside remains memory-safe. | Hardware drivers, custom allocators, OS kernels. |
| `Volatile` | Tells LLVM not to cache, merge, or delete reads/writes to a variable (`Volatile T`) or an entire `Volatile Block`. Unlike `Unsafe`, `Volatile` controls compiler optimization of memory accesses. | Memory-mapped I/O (MMIO) registers, ISR-shared flags. |
| `LASM { ... }` | Lets you embed raw target assembly instructions inside any Loom Block with automatic variable-to-register bindings. | Reading CPU cycle counters, CSRs, cache/TLB barriers. |
| `Unit` | Creates compile-time dimensional types (`Meter`, `Second`) with algebra (`Meter / Second`) and zero runtime cost. Unlike `Unique`, `Unit` tracks exponents across `*` and `/`. | Robotics, avionics, physics, motor control. |
| `Secret T` | Taint-tracks sensitive values so they can never be printed or sent to UART/files unless wrapped in `Declassify(...)`. `Zeroize(Var)` guarantees volatile memory erasure. | Cryptographic keys, passwords, tokens. |
| `Comptime(...)` | Forces an expression to be evaluated at compile time into a constant, guaranteeing zero runtime CPU cost. | Lookup tables, bitmasks, buffer size math. |
| `No_Alloc` / `No_Panic` | Verifies across the entire call graph that a Block (and everything it calls) never allocates heap memory or triggers a panic trap. | Hard real-time loops, interrupt handlers, flight code. |

### 9.1 `Unsafe { ... }` and `Volatile` Example
```loom
Module Main

Volatile Block Inspect_Flag
Takes
    Val : Unsigned_32
Produces Unsigned_32
Declares
    Reg : Volatile Unsigned_32 = 0
Implements
    Reg = Val
    Give Reg
End Inspect_Flag

Block Main
Declares
    X   : Unsigned_32 = 10
    Ptr : Unsigned_32 Pointer = Address(X)
Implements
    Unsafe {
        Deref(Ptr) = Inspect_Flag(25)
    }
    Print("X = <X>")
End Main
```

### 9.2 Inline `LASM { ... }` Example
```loom
Module Main

Block Touch_Register
Takes
    In_Val : Unsigned_64
Produces Unsigned_64
Declares
    Out_Val : Unsigned_64 = 0
Implements
    Out_Val = In_Val
    LASM {
        nop
    }
    Give Out_Val
End Touch_Register

Block Main
    Print("LASM inline result = <Touch_Register(7)>")
End Main
```

### 9.3 `Unit`, `Comptime`, `No_Alloc` and `No_Panic` Example
```loom
Module Main

Unit Meter : Float_64
Unit Second : Float_64

No_Alloc No_Panic Block Compute_Speed
Takes
    Dist : Meter
    Time : Second
Produces Float_64
Implements
    Give (Dist / Time) as Float_64
End Compute_Speed

Block Main
Declares
    D   : Meter = 100.0
    T   : Second = 10.0
    LUT : Unsigned_32 = Comptime(16 * 1024)
Implements
    Print("Speed = <Compute_Speed(D, T)>, LUT = <LUT>")
End Main
```

### 9.4 `Secret T`, `Declassify` and `Zeroize` Example
In the example below, `<Public:x>` uses Loom's string interpolation format specifier `:x` to print `Public` in lowercase hexadecimal (matching `0xDEADBEEF`) instead of base-10 decimal.
```loom
Module Main

Block Main
Declares
    Api_Key : Secret Unsigned_32 = 0xDEADBEEF
    Public  : Unsigned_32 = 0
Implements
    // Print(Api_Key) -> Compile error! Secret value cannot leak.
    Public = Declassify(Api_Key)
    Zeroize(Api_Key)
    Print("Declassified copy = <Public:x>")
End Main
```

---

## 10. Standard Library, Debugging and Sanitizers

All standard library modules (`Math`, `SoftFloat`, `Crypto`, `Encoding`, `Json`, `Net`, `NetAsync`, `Dns`, `Tls`, `Http`, `Http2`, `Http3`, `Quic`, `Hpack`, `Qpack`, `WSocket`) are automatically included on Native without writing `Import`.

> **Note (Loom 2.0.0):** The old `Use` keyword (and `Use Import`) has been completely removed. Always use `Import <Module>` or `Import <Module> as <Alias>`.

### Debugging & Sanitizers
- **DWARF Debug Info (`-g`)**: `loom build -g` emits full variable, parameter, and line-number metadata for `lldb` and `gdb`.
- **Sanitizers (`--sanitize=...`)**:
  - Native: `loom build -g --sanitize=address,undefined,leak` (or `thread`).
  - Bare-metal / Stack: `loom build --sanitize=stack,bounds,overflow`.
- **Static Analysis Report**: `loom build --opt-report` prints constant folding, vectorization, worst-case stack depth (WCSD), and WCET cycle bounds.

---

## 11. Modules, Ada-Style Hierarchical Imports & Receiver Dot-Notation

Loom 2.0.0 uses a single, unambiguous import system inspired by Ada's child packages. The old `Use` and `Use Import` keywords have been removed so every external dependency is explicit at the call site.

### 11.1 `Import <Module>` and `Import <Module> as <Alias>`

There are two forms of import:

1. **Qualified import** — access symbols using the module name:
   ```loom
   Module Main
   Import Math

   Block Main
   Implements
       Print("Done")
   End Main
   ```
2. **Aliased import (lowercase `as`)** — shorten long module names without losing clarity:
   ```loom
   Module Main
   Import Hal.I2c.Sensors.BME280 as BME

   Block Main
   Produces Signed_32
   Implements
       Give BME.Read_Temp_C()
   End Main
   ```

### 11.2 Deep Nested Modules (Ada Style)

Instead of chaining awkward runtime calls like `a.b().c().d()`, Loom lets you organize deep functionality into **hierarchical dotted modules** — one file per module.

Loom discovers module files by matching the **lowercase dotted module name** plus `.loom` (via `lower(entry.path().stem())`):

```text
src/
  main.loom
  hal.loom
  hal.i2c.loom
  hal.i2c.sensors.bme280.loom
```

Inside `src/hal.i2c.sensors.bme280.loom`:
```loom
Module Hal.I2c.Sensors.BME280

Block Read_Temp_C
Produces Signed_32
Implements
    Give 25
End Read_Temp_C
```

Inside `src/main.loom`:
```loom
Module Main
Import Hal.I2c.Sensors.BME280
# Or: Import Hal.I2c.Sensors.BME280 as BME

Block Main
Produces Signed_32
Implements
    Give Hal.I2c.Sensors.BME280.Read_Temp_C()
End Main
```

### 11.3 Receiver Dot-Notation (`Takes This : T` — or Any Parameter Name)

Across the embedded BSPs you will see Blocks written with a first parameter named `This`:

```loom
Module Counter

Tagged Record Counter_State
    Value : Unsigned_32
End Counter_State

Block Increment
Takes
    This   : Counter_State
    Amount : Unsigned_32
Implements
    This.Value = This.Value + Amount
End Increment

Block Get
Takes
    This : Counter_State
Produces Unsigned_32
Implements
    Give This.Value
End Get
```

`This` is **not** a reserved keyword in the compiler — it is purely a convention (like `self` in Python or Rust). **Any** `Block` whose first parameter has type `T` can be called with dot-notation on a value of type `T`:

```loom
Block Reset
Takes
    Self_Counter : Counter_State
Implements
    Self_Counter.Value = 0
End Reset

# Both calls are valid:
C.Increment(5)   # passes C as the first parameter
C.Reset()        # works even though the parameter is named Self_Counter
```

### 11.4 Practical Multi-File Example

```loom
# File: src/app.math_helpers.loom
Module App.Math_Helpers

Block Clamp_Byte
Takes
    X : Unsigned_32
Produces Unsigned_32
Implements
    If X > 255
        Give 255
    End If
    Give X
End Clamp_Byte
```

```loom
# File: src/main.loom
Module Main
Import App.Math_Helpers as MH

Block Main
Produces Signed_32
Declares
    V : Unsigned_32 = 300
Implements
    V = MH.Clamp_Byte(V)
    Print("Clamped = <V>\n")
    Give V as Signed_32
End Main
```

---

## 12. String Interpolation with `Print` and BSP `Write_Str`

Loom supports inline string interpolation using `<expr>` inside double-quoted strings, with optional format specifiers after `:`. In Loom 2.0.0, this works across **both** built-in output statements and **BSP `Write_Str` calls** (standalone and dot-notation).

### 12.1 Supported Functions
- `Print("...")` and `Print_Line("...")`
- `Write("...")` and `Write_Line("...")`
- `Write_UART("...")`
- `Write_Str("...")` — standalone or dot-notation (`Port.Write_Str("...")`, `Serial.Write_Str("...")`, `Usb_Cdc.Write_Str("...")`)

### 12.2 Format Specifiers
- `<X>` — default formatting for integers, floats, booleans, characters, and strings
- `<X:x>` — lowercase hexadecimal (e.g. `ff`)
- `<X:X>` — uppercase hexadecimal (e.g. `FF`)
- `<X:b>` — binary
- `<X:f>` — fixed-point floating output

### 12.3 Practical Embedded Example

```loom
Module Main
Import Uart
Import Usb_Cdc
Import Time

Block Main
Declares
    Port : Uart.Port
    Usb  : Usb_Cdc.Serial
    Reg  : Unsigned_32 = 0xCAFE
    Tick : Unsigned_32 = 0
Implements
    Port = Uart.From_Pins(0, 1)
    Usb.Init()

    Loop Until Tick == 10
        Tick = Wrapping(Tick + 1)
        Port.Write_Str("Tick=<Tick>, Reg=0x<Reg:x>\n")
        If Usb.Is_Configured()
            Usb.Write_Str("USB Tick=<Tick>\n")
        End If
        Time.Sleep_MS(500)
    End Loop
End Main
```

Plain non-interpolated calls (like `Port.Write_Str(Msg)`) continue calling the underlying BSP `Write_Str` method directly with zero overhead.

---

## 13. Formal Verification (`with Formal_Verification` & Z3 SMT Proofs)

Loom ships with built-in **Z3 SMT-backed formal verification** across **Native Desktop, RP2040 (Pico), STM32F411CEU6, and ESP32**. Instead of only testing a few sample inputs, Z3 mathematically proves your postconditions hold for **every possible input**.

### 13.1 Enabling Verification on a Module

Add lowercase `with Formal_Verification` to the `Module` header:

```loom
Module Safety_Math with Formal_Verification
```

### 13.2 Exact Section Order (Required)

Inside a verified `Block`, sections must appear in this exact order:

1. `Takes` — parameters
2. `Produces` — return type
3. `Declares` — local variables (including the variable returned by `Give`)
4. `Proves` — preconditions (`Given:`) and postconditions (`Guarantees:`)
5. `Implements` — the implementation body

> Placing `Proves` before `Declares`, or referencing an undeclared `Result` variable, is rejected immediately with a clear `E2001` error.

### 13.3 Practical Example 1: Path-Sensitive `Safe_Clamp` (`If / Else If / Else`)

In Loom 2.0.0, the Z3 verifier (`VCGen.h`) performs **path-sensitive SSA branch merging** using guarded implications and `z3::ite`. Multi-branch assignments to a declared output variable prove cleanly:

```loom
Module Clamp_Demo with Formal_Verification

Block Safe_Clamp
Takes
    X  : Unsigned_32
    Lo : Unsigned_32
    Hi : Unsigned_32
Produces Unsigned_32
Declares
    Out : Unsigned_32 = 0
Proves
    Given: Lo <= Hi
    Guarantees: Out >= Lo and Out <= Hi
Implements
    If X < Lo
        Out = Lo
    Else If X > Hi
        Out = Hi
    Else
        Out = X
    End If
    Give Out
End Safe_Clamp
```

Try removing the `If X < Lo` check and run `loomc --check clamp_demo.loom` — Z3 immediately rejects the build and prints a **concrete counterexample** showing the exact values of `X`, `Lo`, `Hi`, and `Out` that violate `Guarantees`.

### 13.4 Practical Example 2: Embedded PWM & Watchdog Proofs

**RP2040 (Pico) — 12-bit PWM & Servo Pulse Bounds:**
```loom
Module Formal_Verification_RP2040 with Formal_Verification

Block Clamp_Pwm_12Bit
Takes
    Value : Unsigned_32
Produces Unsigned_32
Declares
    Out : Unsigned_32 = 0
Proves
    Guarantees: Out <= 4095
Implements
    If Value > 4095
        Out = 4095
    Else
        Out = Value
    End If
    Give Out
End Clamp_Pwm_12Bit

Block Servo_Angle_To_Pulse_US
Takes
    Angle_Deg : Unsigned_32
Produces Unsigned_32
Declares
    Pulse : Unsigned_32 = 500
Proves
    Guarantees: Pulse >= 500 and Pulse <= 2500
Implements
    If Angle_Deg > 180
        Pulse = 2500
    Else
        Pulse = 500 + ((Angle_Deg * 2000) / 180)
    End If
    Give Pulse
End Servo_Angle_To_Pulse_US
```

**STM32F411CEU6 — Independent Watchdog Reload Bounds:**
```loom
Module Formal_Verification_STM32 with Formal_Verification

Block Watchdog_Reload_Ticks
Takes
    Timeout_Ms : Unsigned_32
Produces Unsigned_32
Declares
    Ticks : Unsigned_32 = 1
Proves
    Guarantees: Ticks >= 1 and Ticks <= 4095
Implements
    If Timeout_Ms < 2
        Ticks = 1
    Else If Timeout_Ms > 8190
        Ticks = 4095
    Else
        Ticks = Timeout_Ms / 2
    End If
    Give Ticks
End Watchdog_Reload_Ticks
```

**ESP32 — Safe UART Baud Divisor (No Division by Zero):**
```loom
Module Formal_Verification_ESP32 with Formal_Verification

Block Safe_Baud_Divisor
Takes
    Baud : Unsigned_32
Produces Unsigned_32
Declares
    Div : Unsigned_32 = 1
Proves
    Given: Baud >= 1 and Baud <= 80000000
    Guarantees: Div >= 1
Implements
    Div = 80000000 / Baud
    Give Div
End Safe_Baud_Divisor
```

### 13.5 `Ghost Block` and Proof Certificates (`.loom_cert.json`)

- **`Ghost Block`** defines specification-only helper functions used inside `Proves` — they are **completely erased** from compiled machine code (zero runtime cost).
- Compiling a verified module emits a **`.loom_cert.json`** proof certificate summarizing verified blocks and proof statistics.
- Hardware MMIO register drivers remain unwrapped (or bridged with `Trust(condition)`) because raw register reads/writes are inherently `Unsafe`.

---

## 14. Embedded Toolchains & Unified BSPs (`RP2040`, `STM32F411CEU6`, `ESP32`)

Loom 2.0.0 unifies the compiler frontend, Z3 formal verification, and shared BSP APIs across all embedded targets.

### 14.1 Toolchain Matrix

| Toolchain | Compiler Binary | Target Triple | Z3 Proofs | Firmware Output |
| :--- | :--- | :--- | :--- | :--- |
| `native` | `loomc` / `loomc-native` | Host (`arm64-apple-macosx`, `x86_64-linux`) | Yes | Native executable |
| `rp2040` | `loomc-rp2040` | `thumbv6m-none-eabi` | Yes | `.elf` / `.uf2` |
| `stm32f411` | `loomc-stm32f411` | `thumbv7em-none-eabihf` | Yes | `.elf` / `.bin` |
| `esp32` | `loomc-esp32` *(Espressif LLVM)* | `xtensa-esp32-elf` / `riscv32-esp-elf` | Yes | `.elf` / `partitions.bin` |
| `loom-lasm` | `loom-lasm` | ARM64 / Thumb / x86 / RISC-V | Checks | `.o` |

### 14.2 Unified `config.toml` Example (STM32F411CEU6)

```toml
[project]
name = "Tasks"
version = "2.0.0"

[build]
main = "src/main.loom"
sources = ["src/*.loom"]
target-dir = "target"
executable = "Tasks"
target = "thumbv7em-none-eabihf"
cpu = "cortex-m4"
baremetal = true

[toolchain]
name = "stm32f411"
```

### 14.3 Shared BSP Modules Across Pico & STM32F411

Every shared module stays source-compatible while using each MCU's native registers underneath:

- **`Gpio`**: `From_Pin`, `Init`, `Init_Output`, `Init_Output_With_State`, `Init_Input_Pullup`, `Deinit`, `Write`, `High`, `Low`, `Toggle`, `Read`, `Configure_Pulls` (including `Pull.Bus_Keep`), `Configure_Input`. Single-field pin records accept integer literals (`LED : Gpio.Pin = 45`) or `Gpio.From_Pin(45)`.
- **`Time`**: `Now_US`, `Now_US_32`, `Now_MS`, `Millis`, `Micros`, `Sleep_US`, `Sleep_MS`.
- **`Thread`**: `Yield`, `Sleep_MS`, `Core_ID` (`0` on single-core STM32F411), `Task_ID`.
- **`Uart`**: `From_Pins`, `Init`, `Init_Baud`, `Set_Baud`, `Is_Writable`, `Is_Readable`, `Available`, `Write_Byte`, `Read_Byte`, `Write_Str`, `Enable_Rx_Irq`, `Deinit`.
- **`I2c`**: `From_Pins`, `Init`, `Init_Advanced`, `Write_Byte`, `Read_Byte`, `Write_Reg`, `Read_Reg`, `Write_Bytes`, `Read_Bytes`, `Write_Reg_Bytes`, `Read_Reg_Bytes`, `Read`, `Deinit`.
- **`Pwm`**: `From_Pin`, `Init`, `Init_12Bit`, `Init_Timer`, `Set_Wrap`, `Set_Clkdiv`, `Set_Level`, `Set_Enabled`, `Set_Frequency`, `Set_Duty`, `Set_Duty_12Bit`, `Set_Pulse_US`, `Set_Angle`, `Write`.
- **`Adc`**: `From_Pin`, `Init`, `Init_Pin`, `Init_Adc`, `Pin_To_Channel`, `Read_Raw`, `Read_Channel`, `Read_MV`, `Read_Temp_C`, `Read`.
- **`Dma`**: `Init`, `Channel_Base`, `Is_Busy`, `Is_Busy_Id`, `Wait_Complete`, `Wait`, `Wait_Id`, `Abort`, `Abort_Id`, `Transmit`, `Receive`, `Transfer_32`, `Chain`.
- **`Clock`**: `Get_Sys_Hz`, `Get_Peri_Hz`, `Get_USB_Hz`, `Get_ADC_Hz`, `Configure`, `Enable_Peripheral`, `Disable_Peripheral`.
- **`Sync`**: `Mutex_Init`, `Mutex_Lock`, `Mutex_Unlock`, `Channel_Init`, `Send`, `Try_Send`, `Receive`, `Count`, `Is_Empty`, `Is_Full`.
- **`Usb_Cdc`**: `Serial` dot-notation (`Init`, `Is_Configured`, `Available`, `Read_Byte`, `Write_Byte`, `Write_Str`), `Set_Output_Sink`, `Get_Output_Sink`.
- **`Watchdog`**: `Enable`, `Enable_2S`, `Disable`, `Update`, `Feed`, `Caused_Reboot`, `Set_Scratch`, `Get_Scratch`, `Reboot`.
  *(Note: On STM32F411 hardware, IWDG cannot be stopped once started — `Disable` refreshes it instead.)*
- **`Math` (RP2040)**: `Pow` was renamed to **`Power`** in Loom 2.0.0 to avoid colliding with the reserved `Pow` keyword.

### 14.4 Building & Flashing

```bash
# Build & print flashing instructions
loom run --config config.toml

# STM32F411CEU6 (Black Pill)
st-flash write target/Tasks.bin 0x08000000
dfu-util -a 0 -s 0x08000000:leave -D target/Tasks.bin

# Raspberry Pi Pico (RP2040)
picotool load -x target/MyApp.uf2
```

> **Note:** Running `loom test` on an embedded project without a host `tests/` directory reports cleanly that no host tests exist instead of invoking the host test runner.

---

## 15. VS Code Interactive Safety-Critical Auditing System

The official **Loom 2.0.0 VS Code Extension (`Loom-2.0.0.vsix`)** combines live LSP compiler diagnostics (`loomc` + Z3) with an interactive **Activity Bar control & safety-auditing sidebar** so you can view code and audit results side by side.

### Key Features
- **Loom Activity Bar Sidebar**:
  - **Project Header**: displays project name, version, target triple, scanned file count, clickable **Toolchain Pill** (`native`, `loom-lasm`, `rp2040`, `stm32f411`, `esp32`), and **Firmware Artifact Pill** (`Tasks.elf · 146.8 KB`) when built.
  - **Primary & Tool Actions**: **Build**, **Run**, **Flash**, **Debug**, **Monitor**, **Check**, **Test**, **Format**, plus a collapsible **Workspace & Tools** drawer (**Clean**, **New Project**, **Fetch Deps**, **Restart LSP**, **Output Log**, **Full Report**).
- **Live Safety Audit & Pre-Compile Rules (`LOOM2001`–`LOOM2009`)**:
  - Instantly detects removed bitwise symbols (`&`, `|`, `^`, `~`), mixed-case logical keywords (`And`, `Or`, `Not`), capital `As`, removed `Use`, reserved `Block Pow`, and semicolons `;`.
  - Smart safety cues skip bounded loops (`Loop While` / `Loop Until`) and explicit overflow-safe arithmetic (`Wrapping(...)` / `Saturating(...)`) so warnings clear immediately once fixed.
- **Interactive Findings Navigation**:
  - Live search box (filters by message, filename, or rule ID).
  - Filter by **Severity** (`error`, `warning`, `info`) and **Safety Standard** (`ISO 26262`, `DO-178C / DO-333`, `IEC 62304`, `IEC 61508`).
  - Toggle **By Severity / By File** grouping.
  - Click any row (in either the Sidebar Webview or TreeView) to jump directly to the **exact `line:column` span** centered in the editor.
  - One-click inline **Fix** button on syntax findings (applies `WorkspaceEdit.replace(...)` immediately).
  - Auto-refreshes (450 ms debounced) on typing, saving, or switching editors.
  - One-click **JSON** and **Markdown** report export.
- **Full Embedded LSP Support**:
  - Automatically detects `stm32f411`, `rp2040`, `esp32`, and `uno` projects and passes the toolchain's BSP/runtime files during live `--check`.

---

## 16. Migrating from Loom 1.x to Loom 2.0.0

| Loom 1.x Syntax | Loom 2.0.0 Canonical Syntax |
| :--- | :--- |
| `A & B`, `A \| B`, `A ^ B`, `~A` | `A AND B`, `A OR B`, `A XOR B`, `NOT A` |
| `True And False`, `Or`, `Not` | `True and False`, `or`, `not` |
| `X As Float_64` | `X as Float_64` |
| `Import Foo As F` | `Import Foo as F` |
| `Use Foo` / `Use Import Foo` | `Import Foo` or `Import Foo as F` |
| `Block Pow Takes ...` | `Block Power Takes ...` |
| `X = 1; X = 2` | Put each statement on its own line |
| `Proves` before `Declares` | `Declares` → `Proves` → `Implements` |
| `Result` (implicit in `Proves`) | Explicitly declared return variable in `Declares` |
| `With Formal_Verification` | `with Formal_Verification` |
