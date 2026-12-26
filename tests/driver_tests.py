#!/usr/bin/env python3
import pathlib
import json
import os
import subprocess
import sys
import tempfile

loom = pathlib.Path(sys.argv[1]).resolve()
loomc = pathlib.Path(sys.argv[2]).resolve()

def run(args, cwd, check=True):
    env = os.environ.copy()
    env["HOME"] = str(test_home)
    env["LOOM_TOOLCHAIN"] = "native"
    env["LOOM_SDK_PATH"] = str(pathlib.Path(__file__).resolve().parent.parent / "sdk")
    test_home.mkdir(parents=True, exist_ok=True)
    result = subprocess.run([str(loom), *args], cwd=cwd, text=True, capture_output=True, env=env)
    if check and result.returncode:
        raise AssertionError(f"command failed: {args}\nstdout:\n{result.stdout}\nstderr:\n{result.stderr}")
    return result

with tempfile.TemporaryDirectory(prefix="loom-cli-suite-") as tmp:
    parent = pathlib.Path(tmp)
    test_home = parent / "home"
    repo_root = pathlib.Path(__file__).resolve().parent.parent
    tc_nat = test_home / ".loom" / "toolchains" / "native"
    (tc_nat / "bin").mkdir(parents=True, exist_ok=True)
    (tc_nat / "bin" / "loomc").symlink_to(loomc)
    (tc_nat / "toolchain.toml").write_text('name = "native"\nkind = "native"\nversion = "1.7.0"\ndescription = "Loom Native Desktop Toolchain"\n')

    # SDK stdlib modules can live in sdk/std as well as a directory named stdlib.
    sdk = parent / "sdk"
    sdk_std = sdk / "std"
    sdk_std.mkdir(parents=True)
    (sdk_std / "Net.loom").write_text("Module Net\nRecord Marker\n    Value : Signed_32\nEnd Marker\n")
    legacy_std = parent / "legacy" / "stdlib"
    legacy_std.mkdir(parents=True)
    (legacy_std / "Net.loom").write_text("Module Net\n")
    stdlib_main = parent / "stdlib_main.loom"
    stdlib_main.write_text("""Module Main
Block Main Declares
    Value : Net.Marker
Implements
    Value.Value = 42
End Main
""")
    stdlib_check = subprocess.run(
        [
            str(loomc),
            "--check",
            "--sdk",
            str(sdk),
            "-I",
            str(sdk_std),
            "-I",
            str(sdk),
            "-I",
            str(legacy_std),
            str(stdlib_main),
        ],
        text=True,
        capture_output=True,
    )
    assert stdlib_check.returncode == 0, stdlib_check.stderr

    imported_module = parent / "hardware_bindings.loom"
    imported_module.write_text("Module Hardware\nExtern Block Ping\nEnd Ping\n")
    imported_main = parent / "imported_module_main.loom"
    imported_main.write_text(
        "Module Main\nImport Hardware\nUse Hardware\n"
        "Block Main\nImplements\n    Ping()\nEnd Main\n"
    )
    imported_check = subprocess.run(
        [str(loomc), "--check", str(imported_main), str(imported_module)],
        text=True,
        capture_output=True,
    )
    assert imported_check.returncode == 0, imported_check.stderr

    run(["new", "hello"], parent)
    project = parent / "hello"
    assert (project / "config.toml").exists()
    assert (project / "README.md").exists()
    assert (project / "src/main.loom").read_text().find("Block Main") >= 0
    run(["graph"], project)
    one_file_graph = (project / "loom-deps.mmd").read_text()
    assert 'b0["Main"]' in one_file_graph and "|calls|" not in one_file_graph
    assert "project.o" not in one_file_graph and "Native Build" not in one_file_graph
    run(["graph", "--config", "config.toml"], project)
    assert (project / "loom-deps.mmd").read_text() == one_file_graph
    (project / "src/main.loom").write_text('Module Main\nImport Math\nImport IO\nUse Math\nUse IO\n\nBlock Main Declares\n    Answer : Signed_32\nImplements\n    Answer = Helper(41)\n    Answer = Identity(Answer)\n    Log()\n    Print_Line("Hello from Loom!")\n    Print_Line("")\nEnd Main\n')

    (project / "src/math.loom").write_text("Module Math\n\nBlock Helper Takes\n    Value : Signed_32\nProduces Signed_32\nImplements\n    Give Value + 1\nEnd Helper\n")
    (project / "src/io helper.loom").write_text("Module IO\nImport Math\nUse Math\n\nBlock Identity Takes\n    Value : Signed_32\nProduces Signed_32\nImplements\n    Give Helper(Value)\nEnd Identity\nBlock Log Implements\nEnd Log\n")
    config = (project / "config.toml").read_text().replace('clang = "clang"', f'clang = "{__import__("shutil").which("clang")}"')
    (project / "config.toml").write_text(config)
    (project / "config.toml").write_text(config.replace('target-dir = "target"', 'target-dir = "artifacts/build"').replace('executable = "hello"', 'executable = "app"'))
    result = run(["build", "--release"], project)
    executable = project / "artifacts/build/app"
    assert executable.is_file(), result.stdout
    assert "Dependency analysis" not in result.stdout
    assert not (project / "loom-deps.mmd").exists()
    assert (project / "artifacts/build/obj/hello.o").is_file()
    assert "Build succeeded" in result.stdout
    run(["graph"], project)
    graph = project / "loom-deps.mmd"
    graph_text = graph.read_text()
    assert graph_text.startswith("flowchart TD")
    assert '"Main"' in graph_text and '"Helper"' in graph_text, graph_text
    assert "|calls|" in graph_text and "hello.o" not in graph_text and "hello" not in graph_text
    assert " -->|calls| " in graph_text
    assert "sources" not in graph_text.lower() and "native build" not in graph_text.lower()
    run(["graph"], project)
    assert (project / "loom-deps.mmd").read_text() == graph_text
    data_result = run(["graph", "--view", "data", "--output", "loom-data.mmd"], project)
    data_text = (project / "loom-data.mmd").read_text()
    assert "|reads|" in data_text and "|writes|" in data_text
    json_result = run(["graph", "--view", "data", "--format", "json"], project)
    model = json.loads((project / "loom-graph.json").read_text())
    assert model["schemaVersion"] == 1 and model["view"] == "data"
    assert set(model["sourceFiles"]) == {"src/main.loom", "src/math.loom", "src/io helper.loom"} and model.get("diagnostics") == [], model
    assert any(node["kind"] == "local" for node in model["nodes"])
    assert any(edge["kind"] == "reads" for edge in model["edges"])
    (project / "loom-graph.json").unlink()
    (project / "loom-data.mmd").unlink()
    run_result = subprocess.run([str(executable)], cwd=project, text=True, capture_output=True)
    assert run_result.returncode == 0 and run_result.stdout == "Hello from Loom!\n\n", run_result
    run_result = run(["run", "--config", "config.toml"], project)
    assert "Hello from Loom!\n\n" in run_result.stdout, run_result.stdout
    assert len(list((project / "artifacts/build/obj").glob("*.o"))) == 1
    assert not (project / "artifacts/build/loom_entry.c").exists()

    # Verify that missing Import triggers compilation failure
    (project / "src/main.loom").write_text('Module Main\n\nBlock Main Implements\n    Helper(1)\nEnd Main\n')
    fail_res = run(["build"], project, check=False)
    assert fail_res.returncode != 0 and "Cannot call block 'Helper' from module 'Math' unqualified" in (fail_res.stderr + fail_res.stdout), fail_res.stderr + fail_res.stdout

    (project / "src/main.loom").write_text('''Module Main

Record Pair
    Value : Signed_32
    Label : String
End Pair
Block Main Declares
    A : Signed_32 = 4
    B : Signed_32 = 5
    Sum : Signed_32 = Add(A, B)
    Ready : Boolean = True
    Ratio : Float_64 = 1.5
    Letter : Character = 'é'
    Text : String = "done"
    Pair_Value : Pair
Implements
    Pair_Value.Value = Sum
    Pair_Value.Label = "record"
    Print_Line(Sum)
    Print_Line(Ready)
    Print_Line(Ratio)
    Print_Line(Letter)
    Print_Line(Text)
    Print_Line(Pair_Value)
End Main
Block Add Takes
    Left : Signed_32
    Right : Signed_32
Produces Signed_32
Implements
    Give Left + Right
End Add
''')
    run(["build"], project)
    typed_run = subprocess.run([str(executable)], cwd=project, text=True, capture_output=True)
    expected_typed = "9\nTrue\n1.5\né\ndone\nPair{Value: 9, Label: record}\n"
    assert typed_run.returncode == 0 and typed_run.stdout == expected_typed, typed_run
    run(["build"], project)  # Replacing an existing output is supported.
    assert not (project / "loom-deps.mmd").exists()
    run(["graph"], project)
    graph_text = (project / "loom-deps.mmd").read_text()
    run_result = subprocess.run([str(executable)], cwd=project, text=True, capture_output=True)
    assert run_result.returncode == 0 and run_result.stdout == expected_typed, run_result

    run(["clean"], project)
    assert not (project / "artifacts/build").exists()
    assert (project / "src/main.loom").exists()

    checked = run(["graph", "--check"], project)
    assert "validated" in checked.stdout.lower()
    custom_graph = run(["graph", "--output", "docs/graph with spaces.mmd", "--format", "mermaid"], project)
    assert "graph with spaces.mmd" in custom_graph.stdout
    assert (project / "docs/graph with spaces.mmd").read_text() == graph_text
    invalid_output = run(["graph", "--output", "config.toml/nope.mmd"], project, check=False)
    assert invalid_output.returncode != 0 and "graph" in invalid_output.stderr.lower()
    missing_config = run(["graph", "--config", "missing.toml"], project, check=False)
    assert missing_config.returncode != 0 and "missing.toml" in missing_config.stderr
    version = run(["--version"], project)
    assert "1.7.0" in version.stdout
    help_text = run(["--help"], project)
    assert "loom graph" in help_text.stdout and "--verbose" in help_text.stdout
    unsupported_mode = run(["build", "--freestanding"], project, check=False)
    assert unsupported_mode.returncode != 0 and "unknown argument" in unsupported_mode.stderr

    (project / "src/main.loom").write_text("Module Main\n\nBlock Other\n    Implements\nEnd Other\n")
    failed = run(["build"], project, check=False)
    assert failed.returncode != 0
    assert "must declare the parameterless procedure Block Main" in failed.stderr
    (project / "src/main.loom").write_text("Module Main\n\nBlock Main\nImplements\nWrite(Unknown)\nEnd Main\n")
    failed = run(["build"], project, check=False)
    assert failed.returncode != 0 and "error[E" in failed.stderr
    assert failed.stderr.count("error[E") == 1 and "Loom compilation failed" not in failed.stderr

    original = parent / "outside-marker"
    original.write_text("keep")
    (project / "config.toml").write_text((project / "config.toml").read_text().replace('target-dir = "artifacts/build"', 'target-dir = ".."'))
    failed = run(["clean"], project, check=False)
    assert failed.returncode != 0
    assert original.read_text() == "keep"

    run(["new", "feature_tour"], parent)
    feature_project = parent / "feature_tour"
    feature_project.rename(parent / "feature tour")
    feature_project = parent / "feature tour"
    (feature_project / "src/main.loom").write_text(pathlib.Path(__file__).resolve().parent.joinpath("fixtures/basic.loom").read_text())
    feature_config = (feature_project / "config.toml").read_text().replace('clang = "clang"', f'clang = "{__import__("shutil").which("clang")}"')
    (feature_project / "config.toml").write_text(feature_config)
    native_build = run(["build"], feature_project)
    feature_executable = feature_project / "target/feature_tour"
    assert feature_executable.is_file() and "Build succeeded" in native_build.stdout
    native_run = subprocess.run([str(feature_executable)], cwd=feature_project, text=True, capture_output=True)
    expected = ("==========================================\n"
                "       Loom Language Feature Showcase     \n"
                "==========================================\n\n"
                "1. Scalars, Function Calls & Recursion:\n"
                "Loom: Native Block-Oriented Systems Language\n"
                "⚡\n"
                "42\n"
                "120\n\n"
                "2. Structured Records, Record Returns & Pointers:\n"
                "Feature_Tour.Telemetry{Reading_Id: 101, Mode: 2, Position: Feature_Tour.Vector3{X: 12.5, Y: 48.2, Z: 3500}, Speed: 240, Active: True, Tag: Telemetry: Nominal}\n"
                "2\n"
                "240\n\n"
                "3. Multi-branch Conditionals (Else If):\n"
                "Cruising Altitude\n"
                "Condition branch: Verified (>=, And, Not)\n\n"
                "4. Low-Level Systems Operations:\n"
                "6619140\n"
                "218\n"
                "18\n"
                "5\n\n"
                "5. Loops and Flow Control:\n"
                "3\n"
                "Loop finished successfully with Exit\n\n"
                "==========================================\n"
                "Selected Loom language features demonstrated!\n"
                "==========================================\n")
    assert native_run.returncode == 0 and native_run.stdout == expected, native_run
    assert not (feature_project / "loom-deps.mmd").exists()
    assert (feature_project / "target/obj/feature_tour.o").is_file()
    assert not (feature_project / "target/obj/project.o").exists()
    run(["clean"], feature_project)
    assert not (feature_project / "target").exists()
    assert (feature_project / "src/main.loom").exists()

    # Verify toolchain CLI commands: loom toolchains, loom use <tc>
    tc_list = run(["toolchains"], parent)
    assert "Installed Loom toolchains:" in tc_list.stdout
    assert "native" in tc_list.stdout

    use_nat = run(["use", "native"], parent)
    assert "Using toolchain 'native'" in use_nat.stdout
    use_show = run(["use"], parent)
    assert "Active toolchain: native" in use_show.stdout

    tc_list_nat = run(["toolchains"], parent)
    assert "native" in tc_list_nat.stdout and "(default)" in tc_list_nat.stdout

    # Build and clean feature project
    nat_build = run(["build"], feature_project)
    assert "Build succeeded" in nat_build.stdout

    run(["clean"], feature_project)
    assert not (feature_project / "target").exists()

print("loom workspace CLI tests passed")
