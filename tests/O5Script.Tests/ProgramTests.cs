using System.Text;
using O5Script.Common;
using Xunit;

namespace O5Script.Tests;

// The language itself is tested in tests/lang; this is about the way in and out.
public class ProgramTests {
    private const string Hud = """
        ext Bpm: num;
        ext Title: str;
        ext Alive: bool;
        ext Hits: int;
        sta total = 0;
        sta last = "";

        pub fun Label(): str => "{Title} @ {Bpm:.1}";
        pub fun Total(): int { total += Hits; ret total; }
        pub fun Swap(): str { let was = last; last = Title; ret was; }
        pub fun Mix(a: num, b: int, c: str, d: bool): str => "{a + b} {c} {d}";
        pub fun Dead(): bool => !Alive;
        pub fun Half(): num => Bpm / 2;
        Bpm * 2
        """;

    [Fact]
    public void Native_Library_Is_There() => Assert.True(O5ScriptEngine.IsAvailable);

    [Fact]
    public void Eval_Gives_Each_Type() {
        Assert.Equal(new O5Value(7), O5ScriptEngine.Eval("1 + 2 * 3"));
        Assert.Equal(new O5Value(3.5), O5ScriptEngine.Eval("7 / 2"));
        Assert.Equal(new O5Value(true), O5ScriptEngine.Eval("1 < 2"));
        Assert.Equal(new O5Value("a1"), O5ScriptEngine.Eval("\"a{1}\""));
        Assert.Equal(O5Type.None, O5ScriptEngine.Eval("let _ = 1;").Type);
        Assert.Equal("", O5ScriptEngine.Eval("\"\"").Str);
        Assert.Equal("한글 😀", O5ScriptEngine.Eval("\"한글 😀\"").Str);
        Assert.Equal(long.MinValue, O5ScriptEngine.Eval("-9223372036854775807 - 1").Int);
    }

    [Fact]
    public void Members_Are_Known_After_Compiling() {
        using var p = O5ScriptEngine.Compile(Hud);
        Assert.Equal(["", "Label", "Total", "Swap", "Mix", "Dead", "Half"], p.Functions.Select(f => f.Name));
        Assert.Equal(O5Type.Num, p.Main.Result);
        Assert.Equal([O5Type.Num, O5Type.Int, O5Type.Str, O5Type.Bool], p.Functions[p.FindFunction("Mix")].Parameters);
        Assert.Equal(["Bpm", "Title", "Alive", "Hits"], p.Inputs.Select(i => i.Name));
        Assert.Equal([O5Type.Num, O5Type.Str, O5Type.Bool, O5Type.Int], p.Inputs.Select(i => i.Type));
        Assert.Equal(-1, p.FindFunction("Nope"));
        Assert.True(p.UsesInput(p.FindFunction("Label"), 0));
        Assert.False(p.UsesInput(p.FindFunction("Label"), 2));
        Assert.True(p.UsesInput(0, 0));
        Assert.False(p.UsesInput(0, 1));
        Assert.False(p.UsesInput(99, 0));
    }

    [Fact]
    public void Stored_Functions_Count_As_Using_Inputs() {
        using var p = O5ScriptEngine.Compile("""
            ext A: int;
            sta last: fun(): int = fun() => A;
            pub fun Set(k: int) { last = fun() => A * k; }
            pub fun Get(): int => last();
            pub fun One(): int => 1;
            """);
        Assert.True(p.UsesInput(p.FindFunction("Get"), 0));
        Assert.False(p.UsesInput(p.FindFunction("One"), 0));
        p.SetInput("A", 5);
        Assert.Equal(5, p.Call("Get").Int);
        p.Call("Set", 3);
        for (int i = 0; i < 100; i++) Assert.Equal(15, p.Call("Get").Int);
        p.Reset();
        Assert.Equal(5, p.Call("Get").Int);
    }

    [Fact]
    public void Inputs_Keep_Their_Value() {
        using var p = O5ScriptEngine.Compile(Hud);
        Assert.Equal(" @ 0.0", p.Call("Label").Str);
        p.SetInput("Title", "Song");
        p.SetInput("Bpm", 180);
        Assert.Equal("Song @ 180.0", p.Call("Label").Str);
        p.SetInput("Title", "한글");
        Assert.Equal("한글 @ 180.0", p.Call("Label").Str);
        p.SetInput("Title", null);
        Assert.Equal(" @ 180.0", p.Call("Label").Str);
        Assert.Equal(360.0, p.Run().Num);
        Assert.Equal(new O5Value(true), p.Call("Dead"));
        p.SetInput("Alive", true);
        Assert.Equal(new O5Value(false), p.Call("Dead"));
        Assert.False(p.SetInput("Nope", 1));
    }

    [Fact]
    public void Numbers_Convert_And_Everything_Else_Is_Refused() {
        using var p = O5ScriptEngine.Compile(Hud);
        p.SetInput("Hits", 3.0);
        Assert.Equal(3, p.Call("Total").Int);
        Assert.Throws<ArgumentException>(() => p.SetInput("Hits", 2.5));
        Assert.Throws<ArgumentException>(() => p.SetInput("Hits", double.NaN));
        Assert.Throws<ArgumentException>(() => p.SetInput("Hits", "3"));
        Assert.Throws<ArgumentException>(() => p.SetInput("Title", 3));
        Assert.Throws<ArgumentOutOfRangeException>(() => p.SetInput(9, 3));
        Assert.Equal(6, p.Call("Total").Int);
    }

    [Fact]
    public void Arguments() {
        using var p = O5ScriptEngine.Compile(Hud);
        Assert.Equal("3.5 x\0한 tru", p.Call("Mix", 1.5, 2, "x\0한", true).Str);
        Assert.Throws<ArgumentException>(() => p.Call("Mix", 1.5));
        Assert.Throws<ArgumentException>(() => p.Call("Mix", 1.5, 2, 3, true));
        Assert.Throws<ArgumentException>(() => p.Call("Nope"));
        Assert.Throws<O5RunException>(() => p.Call(99));
        Assert.False(p.TryCall(-1, out _));
        Assert.Equal(O5RunStatus.Invalid, p.LastStatus);
        string big = new('가', 100_000);
        Assert.Equal($"3 {big} fls", p.Call("Mix", 1, 2, big, false).Str);
    }

    [Fact]
    public void Globals_Stay_Until_Reset() {
        using var p = O5ScriptEngine.Compile(Hud);
        using var other = O5ScriptEngine.Compile(Hud);
        p.SetInput("Hits", 2);
        for (int i = 1; i <= 3; i++) Assert.Equal(i * 2, p.Call("Total").Int);
        Assert.Equal(0, other.Call("Total").Int);
        p.SetInput("Title", "one");
        Assert.Equal("", p.Call("Swap").Str);
        p.SetInput("Title", "two");
        Assert.Equal("one", p.Call("Swap").Str);
        Assert.Equal("two", p.Call("Swap").Str);
        p.Reset();
        Assert.Equal("", p.Call("Swap").Str);
        Assert.Equal(2, p.Call("Total").Int);
    }

    [Fact]
    public void Failures_Say_Why_And_Where() {
        using var p = O5ScriptEngine.Compile("""
            ext I: int;
            fun get(l: []int): int => l[I];
            pub fun Get(): int => get([1, 2, 3]);
            pub fun Loop() { lop { } }
            """, "hud.o5s");
        p.SetInput(0, 5);
        var e = Assert.Throws<O5RunException>(() => p.Call("Get"));
        Assert.Equal("hud.o5s:2:28: index 5 is out of range for length 3", e.Message);
        Assert.Equal((O5RunStatus.Failed, 2, 28), (e.Status, e.Line, e.Column));
        Assert.False(p.TryCall(p.FindFunction("Get"), out var none));
        Assert.Equal(default, none);
        p.SetInput(0, 1);
        Assert.Equal(2, p.Call("Get").Int);
        Assert.Equal(O5RunStatus.Ok, p.LastStatus);
        p.SetLimit(1000);
        Assert.False(p.TryCall(p.FindFunction("Loop"), out _));
        Assert.Equal(O5RunStatus.TooLong, p.LastStatus);
        Assert.Equal(4, p.LastError.Line);
    }

    [Fact]
    public void Compile_Errors_Come_Together() {
        var e = Assert.Throws<O5CompileException>(() => O5ScriptEngine.Compile("let a = 1;\nlet b = nope;\nlet c: int = \"x\";\n", "hud.o5s"));
        Assert.Equal([2, 3], e.Errors.Select(x => x.Line));
        Assert.Equal((2, 9), (e.Line, e.Column));
        Assert.StartsWith("hud.o5s:2:9: error: ", e.Message);
        using var p = O5ScriptEngine.Compile("let a = 1;\n2");
        Assert.Equal("1:5: warning: `a` is never used; a name that starts with `_` may be", Assert.Single(p.Warnings).ToString());
    }

    [Theory]
    [InlineData("con Io = @(\"std.io\"); Io.write(\"x\", \"y\"); 1", "reaches outside")]
    [InlineData("con Io = @(\"std.io\"); Io.run(\"true\")", "reaches outside")]
    [InlineData("ext fun o5_system(c: str): int; let s = @str(\"/etc/passwd\"); s", "cannot read files")]
    [InlineData("ext \"x.c\"; 1", "C files")]
    public void Scripts_Cannot_Leave_The_Host(string source, string why) =>
        Assert.Contains(why, Assert.Throws<O5CompileException>(() => O5ScriptEngine.Compile(source)).Message);

    [Fact]
    public void Printed_Text_Is_Collected() {
        using var p = O5ScriptEngine.Compile("con Io = @(\"std.io\"); con Dbg = @(\"std.dbg\"); Io.out(\"hi\"); Dbg.see(1.5)");
        Assert.Equal(1.5, p.Run().Num);
        Assert.Equal("hi\n1.5\n", p.TakeOutput());
        Assert.Equal("", p.TakeOutput());
    }

    [Fact]
    public void Host_Functions() {
        using var p = O5ScriptEngine.Compile("""
            ext fun add(a: num, b: int): num;
            ext fun name(s: str, up: bool): str;
            ext fun hush();
            pub fun Go(): str { hush(); ret name("{add(1.5, 2)}한", tru) + name("B", fls); }
            """);
        Assert.Equal(["add", "name", "hush"], p.HostFunctions.Select(f => f.Name));
        Assert.Contains("does not provide `hush`", Assert.Throws<O5RunException>(() => p.Call("Go")).Message);
        int hushed = 0;
        Assert.True(p.Bind("hush", _ => { hushed++; return default; }));
        Assert.True(p.Bind("add", a => a[0].Num + a[1].Num));
        Assert.True(p.Bind("name", a => a[1].Bool ? a[0].Str + "!" : a[0].Str!.ToLowerInvariant()));
        Assert.False(p.Bind("nope", _ => default));
        GC.Collect();
        Assert.Equal("3.5한!b", p.Call("Go").Str);
        Assert.Equal(1, hushed);
        p.Bind("add", _ => throw new FormatException("bad"));
        var e = Assert.Throws<O5RunException>(() => p.Call("Go"));
        Assert.IsType<FormatException>(e.InnerException);
        Assert.Equal(4, e.Line);
        p.Bind("add", _ => "text");
        Assert.IsType<ArgumentException>(Assert.Throws<O5RunException>(() => p.Call("Go")).InnerException);
        p.Bind("add", _ => p.Call("Go"));
        Assert.IsType<InvalidOperationException>(Assert.Throws<O5RunException>(() => p.Call("Go")).InnerException);
        p.Bind("add", _ => 0);
        Assert.Equal("0한!b", p.Call("Go").Str);
    }

    [Fact]
    public void Same_Results_Do_Not_Allocate() {
        using var p = O5ScriptEngine.Compile(Hud);
        p.SetInput("Title", "Song");
        int label = p.FindFunction("Label"), half = p.FindFunction("Half");
        string first = p.Call(label).Str!;
        p.TryCallText(half, out _);
        long before = GC.GetAllocatedBytesForCurrentThread();
        for (int i = 0; i < 1000; i++) {
            p.SetInput(1, "Song");
            p.TryCall(label, out _);
            p.TryCall(half, out _);
            p.TryCallText(half, out _);
        }
        Assert.Equal(0, GC.GetAllocatedBytesForCurrentThread() - before);
        Assert.Same(first, p.Call(label).Str);
    }

    [Fact]
    public void Text_Of_Any_Result() {
        using var p = O5ScriptEngine.Compile("ext X: num; pub fun N(): num => X; pub fun B(): bool => X > 1; pub fun V() { } pub fun S(): str => \"s{X}\"; X");
        foreach (double x in new[] { 2, 2.5, -0.0, 0.0 }) {
            p.SetInput(0, x);
            Assert.True(p.TryCallText(1, out string n) && n == x.ToString(System.Globalization.CultureInfo.InvariantCulture));
            Assert.True(p.TryCallText(2, out string b) && b == (x > 1 ? "true" : "false"));
            Assert.True(p.TryCallText(3, out string v) && v == "");
            Assert.True(p.TryCallText(4, out string s) && s.StartsWith('s'));
        }
    }

    [Fact]
    public void Disposed_Program_Refuses() {
        var p = O5ScriptEngine.Compile(Hud);
        p.Dispose();
        p.Dispose();
        p.Reset();
        p.SetLimit(5);
        p.SetInput("Title", "x");
        Assert.False(p.IsValid);
        Assert.Equal("", p.TakeOutput());
        Assert.False(p.TryCall(1, out _));
        Assert.Equal(O5RunStatus.Invalid, p.LastStatus);
        Assert.Contains("disposed", Assert.Throws<O5RunException>(() => p.Run()).Message);
    }

    [Fact]
    public void Threads_Share_A_Program() {
        using var p = O5ScriptEngine.Compile(Hud);
        p.SetInput("Hits", 1);
        const int threads = 4, runs = 20000;
        int mix = p.FindFunction("Mix"), total = p.FindFunction("Total");
        Parallel.For(0, threads, new ParallelOptions { MaxDegreeOfParallelism = threads }, t => {
            for (int i = 0; i < runs; i++) {
                Assert.Equal($"{t} t{t} tru", p.Call(mix, [0, t, "t" + t, true]).Str);
                p.Call(total);
            }
        });
        Assert.Equal(threads * runs + 1, p.Call(total).Int);
    }

    [Fact]
    public void Compile_Run_And_Dispose_Race() {
        Parallel.For(0, 100, round => {
            var p = O5ScriptEngine.Compile("sta s = \"\"; pub fun F(a: int): str { s = \"v{a}\"; ret s + s; }");
            Parallel.For(0, 4, worker => {
                for (int i = 0; i < 200; i++) {
                    if (worker == 0 && i == 100) p.Dispose();
                    if (p.TryCall(1, [worker], out var v)) Assert.Equal($"v{worker}v{worker}", v.Str);
                    else Assert.Equal(O5RunStatus.Invalid, p.LastStatus);
                }
            });
        });
    }
}
