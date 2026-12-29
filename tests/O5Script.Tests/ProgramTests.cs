using System.Text;
using O5Script.Common;
using Xunit;

namespace O5Script.Tests;

// The language itself is tested in tests/lang; this is about the way in and out.
public class ProgramTests {
    private const string Hud = """
        ext Bpm: f64;
        ext Title: str;
        ext Alive: bool;
        ext Hits: i64;
        sta total = 0;
        sta last = "";

        pub fn Label(): str => "{Title} @ {Bpm:.1}";
        pub fn Total(): i64 { total += Hits; ret total; }
        pub fn Swap(): str { let was = last; last = Title; ret was; }
        pub fn Mix(a: f64, b: i64, c: str, d: bool): str => "{a + b} {c} {d}";
        pub fn Dead(): bool => !Alive;
        pub fn Half(): f64 => Bpm / 2;
        Bpm * 2
        """;

    [Fact]
    public void Native_Library_Is_There() => Assert.True(O5ScriptEngine.IsAvailable);

    [Fact]
    public void Eval_Gives_Each_Type() {
        Assert.Equal(new O5Value(7), O5ScriptEngine.Eval("1 + 2 * 3"));
        Assert.Equal(new O5Value(3), O5ScriptEngine.Eval("7 / 2"));
        Assert.Equal(new O5Value(3.5), O5ScriptEngine.Eval("7 / 2.0"));
        Assert.Equal(new O5Value(true), O5ScriptEngine.Eval("1 < 2"));
        Assert.Equal(new O5Value("a1"), O5ScriptEngine.Eval("\"a{1}\""));
        Assert.Equal(O5Type.None, O5ScriptEngine.Eval("let _ = 1;").Type);
        Assert.Equal("", O5ScriptEngine.Eval("\"\"").Str);
        Assert.Equal("한글 😀", O5ScriptEngine.Eval("\"한글 😀\"").Str);
        Assert.Equal(long.MinValue, O5ScriptEngine.Eval("i64.min").Int);
    }

    [Fact]
    public void Whole_Numbers_Of_Any_Size_Arrive_As_Int() {
        Assert.Equal(new O5Value(2147483647), O5ScriptEngine.Eval("i32.max"));
        Assert.Equal(new O5Value(-128), O5ScriptEngine.Eval("i8.min"));
        Assert.Equal(new O5Value(4294967295), O5ScriptEngine.Eval("u32.max"));
        Assert.Equal(new O5Value(3), O5ScriptEngine.Eval("\"abc\".len"));
        using var p = O5ScriptEngine.Compile("""
            ext Title: str;
            ext fn seen(n: i64): i64;
            sta count = 0;
            pub fn Length(): siz => Title.len;
            pub fn Count(): i32 { count += 1; ret count; }
            pub fn Ask(): i64 => seen(count) + 1;
            """);
        long got = 0;
        p.Bind("seen", a => { got = a[0].Int; return a[0].Int * 2; });
        p.SetInput("Title", "four");
        Assert.Equal((O5Type.Int, 4), (p.Call("Length").Type, p.Call("Length").Int));
        p.Call("Count");
        Assert.Equal(2, p.Call("Count").Int);
        Assert.Equal(5, p.Call("Ask").Int);
        Assert.Equal(2, got);
        // What comes in is an `i64`, and nothing else has room for a `u64`.
        using var q = O5ScriptEngine.Compile("pub fn In(n: i32): i32 => n;\npub fn Out(): u64 => 1;");
        Assert.Equal(["a host cannot call `In`: `i32` is not `i64`, `f64`, `bool` or `str`", "a host cannot call `Out`: `u64` is not `i64`, `f64`, `bool` or `str`"], q.Warnings.Select(w => w.Text));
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
            ext A: i64;
            sta last: fn(): i64 = fn() => A;
            pub fn Set(k: i64) { last = fn() => A * k; }
            pub fn Get(): i64 => last();
            pub fn One(): i64 => 1;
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
        Assert.Throws<ArgumentException>(() => p.SetInput("Hits", default(O5Value)));
    }

    [Theory]
    [InlineData(-9223372036854775808.0, long.MinValue)]
    [InlineData(9223372036854774784.0, 9223372036854774784L)]
    [InlineData(-0.0, 0L)]
    [InlineData(9223372036854775808.0, null)]
    [InlineData(-9223372036854777856.0, null)]
    [InlineData(double.PositiveInfinity, null)]
    public void Whole_Numbers_Up_To_The_Border(double value, long? want) {
        using var p = O5ScriptEngine.Compile("pub fn F(a: i64): i64 => a;");
        if (want == null) Assert.Throws<ArgumentException>(() => p.Call("F", value));
        else Assert.Equal(want, p.Call("F", value).Int);
        Assert.Equal(long.MaxValue, p.Call("F", long.MaxValue).Int);
        Assert.Equal(long.MinValue, p.Call("F", long.MinValue).Int);
    }

    [Fact]
    public void Texts_Of_All_Kinds() {
        using var p = O5ScriptEngine.Compile("""
            ext In: str;
            ext fn echo(s: str): str;
            pub fn Input(s: str): str => In;
            pub fn Same(s: str): str => s;
            pub fn Host(s: str): str => echo(s);
            """);
        p.Bind("echo", a => a[0]);
        foreach (string s in new[] { "", "\0", "a\0b\0", "\ud800", "x\udc00y", "\U0001F600", "\ufeffx", "\uffff", new('\0', 5000) }) {
            // Half of a pair has no UTF-8.
            string want = s.Replace('\ud800', '\ufffd').Replace('\udc00', '\ufffd');
            if (s == "\U0001F600") want = s;
            p.SetInput("In", s);
            foreach (string f in new[] { "Input", "Same", "Host" }) Assert.Equal(want, p.Call(f, s).Str);
        }
        Assert.Equal("", p.Call("Same", (string?)null).Str);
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
            ext I: i64;
            fn get(l: []i64): i64 => l[siz(I)];
            pub fn Get(): i64 => get([1, 2, 3]);
            pub fn Loop() { lop { } }
            """, "hud.o5s");
        p.SetInput(0, 5);
        var e = Assert.Throws<O5RunException>(() => p.Call("Get"));
        Assert.Equal("hud.o5s:2:27: index 5 is out of range for length 3", e.Message);
        Assert.Equal((O5RunStatus.Failed, 2, 27), (e.Status, e.Line, e.Column));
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
        var e = Assert.Throws<O5CompileException>(() => O5ScriptEngine.Compile("let a = 1;\nlet b = nope;\nlet c: i64 = \"x\";\n", "hud.o5s"));
        Assert.Equal([2, 3], e.Errors.Select(x => x.Line));
        Assert.Equal((2, 9), (e.Line, e.Column));
        Assert.StartsWith("hud.o5s:2:9: error: ", e.Message);
        using var p = O5ScriptEngine.Compile("let a = 1;\n2");
        Assert.Equal("1:5: warning: `a` is never used; put `@shh` in front if that is meant", Assert.Single(p.Warnings).ToString());
    }

    [Theory]
    [InlineData("con Io = @(\"std.io\"); Io.write(\"x\", \"y\"); 1", "reaches outside")]
    [InlineData("con Io = @(\"std.io\"); Io.run(\"true\")", "reaches outside")]
    [InlineData("ext fn o5_system(c: str): i64; let s = @str(\"/etc/passwd\"); s", "cannot read files")]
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
            ext fn add(a: f64, b: i64): f64;
            ext fn name(s: str, up: bool): str;
            ext fn hush();
            pub fn Go(): str { hush(); ret name("{add(1.5, 2)}한", tru) + name("B", fls); }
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
    public void Faults_Of_The_Host_Stay_In_The_Host() {
        using var p = O5ScriptEngine.Compile("""
            ext fn a(): i64;
            fn down(n: i64): i64 => n == 0 ? a() : down(n - 1) + 1;
            pub fn F(n: i64): i64 => down(n);
            """);
        // .NET turns a signal into this one, below machine code it does not know.
        p.Bind("a", _ => ((string)null!).Length);
        Assert.IsType<NullReferenceException>(Assert.Throws<O5RunException>(() => p.Call("F", 5)).InnerException);
        p.Bind("a", _ => { p.Dispose(); return 1; });
        Assert.IsType<InvalidOperationException>(Assert.Throws<O5RunException>(() => p.Call("F", 5)).InnerException);
        Assert.True(p.IsValid);
        // The script leaves enough of the stack for a host function.
        p.Bind("a", _ => { GC.Collect(); return string.Format("{0:N3}", 1.5).Length; });
        var t = new Thread(() => {
            int ran = 0, refused = 0;
            for (int n = 100; n < 20000; n += 700) if (p.TryCall(1, [n], out var _)) ran++; else refused++;
            Assert.True(ran > 0 && refused > 0);
        }, 256 << 10);
        t.Start();
        t.Join();
    }

    [Fact]
    public void Garbage_Collections_Do_Not_Disturb_Calls() {
        bool stop = false;
        var collector = new Thread(() => { while (!Volatile.Read(ref stop)) { GC.Collect(); GC.WaitForPendingFinalizers(); } });
        collector.Start();
        try {
            Parallel.For(0, 4, t => {
                for (int round = 0; round < 10; round++) {
                    // Nobody disposes it.
                    var p = O5ScriptEngine.Compile("ext S: str; ext fn e(s: str, n: i64): str; pub fn F(s: str, n: i64): str => e(s + S, n) + \"!\";");
                    p.Bind("e", a => a[0].Str + a[1].Int);
                    p.SetInput(0, "한" + t);
                    for (int i = 0; i < 300; i++) Assert.Equal($"x{i}한{t}{i}!", p.Call("F", "x" + i, i).Str);
                }
            });
        } finally {
            Volatile.Write(ref stop, true);
            collector.Join();
        }
    }

    // Each one has memory that the garbage collector does not see. The system
    // only gives 65530 pieces of it, and a script takes several.
    [Fact]
    public void Forgotten_Programs_Are_Freed() {
        for (int i = 0; i < 8000; i++) Assert.Equal(1, O5ScriptEngine.Compile("1").Run().Int);
        if (OperatingSystem.IsLinux()) Assert.InRange(File.ReadLines("/proc/self/maps").Count(), 0, 8000);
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
    public void Arguments_Names_And_Host_Functions_Do_Not_Allocate() {
        using var p = O5ScriptEngine.Compile("""
            ext X: f64;
            ext fn play(name: str, volume: f64): bool;
            pub fn F(a: f64, b: i64, c: bool, d: str): bool => play("hit.wav", a + b + X) && c && d.len > 0;
            """);
        int heard = 0;
        p.Bind("play", a => { heard += a[0].Str!.Length; return a[1].Num == 6; });
        void Frame() {
            p.SetInput("X", 3);
            Assert.True(p.TryCall(1, [1.0, 2, true, "text"], out var a) && a.Bool);
            Assert.True(p.Call("F", 1.0, 2, true, "text").Bool);
        }
        Frame();
        long before = GC.GetAllocatedBytesForCurrentThread();
        for (int i = 0; i < 1000; i++) Frame();
        Assert.Equal(0, GC.GetAllocatedBytesForCurrentThread() - before);
        Assert.Equal(2002 * "hit.wav".Length, heard);
    }

    [Fact]
    public void Text_Of_Any_Result() {
        using var p = O5ScriptEngine.Compile("ext X: f64; pub fn N(): f64 => X; pub fn B(): bool => X > 1; pub fn V() { } pub fn S(): str => \"s{X}\"; X");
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
            var p = O5ScriptEngine.Compile("sta s = \"\"; pub fn F(a: i64): str { s = \"v{a}\"; ret s + s; }");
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
