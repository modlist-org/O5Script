using System.Text;
using O5Script.Common;
using Xunit;

namespace O5Script.Tests;

public class HostValueTests {
    private static O5StaticType Types(string name) => name switch {
        "Title" => O5StaticType.Str,
        "Any" => O5StaticType.Dynamic,
        _ => O5StaticType.Num
    };

    [Fact]
    public void String_Host_Tags_Reach_The_Script() {
        using var program = O5ScriptEngine.Compile("tag Line => \"{#Title} @ {#Bpm}\"; #Title == \"Song\"", Types);
        Assert.Equal(["Title", "Bpm"], program.HostTags);
        Assert.Equal([O5StaticType.Str, O5StaticType.Num], program.HostTagTypes);
        O5Value[] host = [new("Song"), new(180.0)];
        Assert.Equal("Song @ 180", program.EvalTagString(0, host));
        Assert.Equal(1.0, program.ExecuteNum(host));
        host[0] = new("\uD55C\uAE00");
        Assert.Equal("\uD55C\uAE00 @ 180", program.EvalTag(0, host).Str);
        Assert.Equal(0.0, program.ExecuteNum(host));
        host[0] = new((string?)null);
        Assert.Equal(" @ 180", program.EvalTagString(0, host));
        Assert.Equal(" @ 0", program.EvalTagString(0, ReadOnlySpan<O5Value>.Empty));
    }

    [Fact]
    public void Tag_Result_Types_Are_Known_After_Compile() {
        using var program = O5ScriptEngine.Compile("""
            sta n = 0;
            tag N => { n += 1; n }
            tag S => "v{#Bpm}";
            tag D => #Any;
            tag H => #Title;
            tag F => later;
            fun later() => #Bpm * 2;
            """, Types);
        Assert.Equal([O5StaticType.Num, O5StaticType.Str, O5StaticType.Dynamic, O5StaticType.Str, O5StaticType.Num], program.TagTypes);
    }

    [Fact]
    public void Misused_Host_Tag_Is_A_Compile_Error() {
        var e = Assert.Throws<O5CompileException>(() => O5ScriptEngine.Compile("let a = 1;\n#Title * 2", Types));
        Assert.Equal("TypeMismatch", e.Error);
        Assert.Equal(2, e.Line);
        // Without types every host tag is a number, as before.
        using var plain = O5ScriptEngine.Compile("#Title * 2");
        Assert.Equal([O5StaticType.Num], plain.HostTagTypes);
    }

    [Fact]
    public void Wrong_Host_Value_Type_Fails_The_Run() {
        using var program = O5ScriptEngine.Compile("tag T => #Bpm + 1;", Types);
        Assert.Equal(O5Value.Zero, program.EvalTag(0, [new O5Value("x")], out var status));
        Assert.Equal(O5RunStatus.InvalidType, status);
        Assert.Equal(3.0, program.EvalTag(0, [new O5Value(2.0)], out status).Num);
        Assert.Equal(O5RunStatus.Ok, status);
    }

    [Fact]
    public void Tag_That_Breaks_Its_Type_Fails_The_Run() {
        using var program = O5ScriptEngine.Compile("fun id(x): num => x; tag Lie => id(#Any);", Types);
        Assert.Equal(O5StaticType.Num, program.TagTypes[0]);
        Assert.Equal(2.0, program.EvalTagNum(0, [new O5Value(2.0)]));
        Assert.True(double.IsNaN(program.EvalTagNum(0, [new O5Value("x")])));
        Assert.Equal(O5RunStatus.InvalidType, program.LastStatus);
    }

    [Fact]
    public void Host_Use_Is_Per_Tag() {
        using var program = O5ScriptEngine.Compile("tag A => #Bpm; tag B => #A + 1; #Title", Types);
        int bpm = 0, a = 1, title = 2;
        Assert.True(program.TagUsesHost(0, bpm));
        Assert.False(program.TagUsesHost(0, a));
        Assert.True(program.TagUsesHost(1, a));
        Assert.False(program.TagUsesHost(1, bpm));
        Assert.True(program.MainUsesHost(title));
        Assert.False(program.MainUsesHost(bpm));
        Assert.False(program.TagUsesHost(2, title));
        Assert.False(program.TagUsesHost(0, 9));
    }

    [Theory]
    [InlineData("a", 300, 256)]
    [InlineData("\uD55C", 200, 85)]
    [InlineData("\uD83D\uDE00", 100, 64)]
    public void Long_Host_Strings_Are_Cut_At_A_Character_Boundary(string unit, int count, int kept) {
        using var program = O5ScriptEngine.Compile("#Title", Types);
        string got = program.ExecuteString([new O5Value(string.Concat(Enumerable.Repeat(unit, count)))]);
        Assert.Equal(string.Concat(Enumerable.Repeat(unit, kept)), got);
        Assert.True(Encoding.UTF8.GetByteCount(got) <= 256);
    }

    [Fact]
    public void String_State_Outlives_The_Host_Value() {
        using var program = O5ScriptEngine.Compile("sta first = #Title; tag First => first; 0", Types);
        program.ExecuteNum([new O5Value("one")]);
        Assert.Equal("one", program.EvalTagString(0, [new O5Value("two")]));
    }

    [Fact]
    public void Step_Limit_Applies_To_Later_Runs() {
        using var program = O5ScriptEngine.Compile("let s = 0; lop 1000 { s += 1; } s");
        Assert.Equal(1000.0, program.ExecuteNum());
        program.SetStepLimit(500);
        Assert.True(double.IsNaN(program.ExecuteNum()));
        Assert.Equal(O5RunStatus.StepLimitExceeded, program.LastStatus);
        program.SetStepLimit(0);
        Assert.Equal(1000.0, program.ExecuteNum());
    }

    [Fact]
    public void Unchanged_Strings_Do_Not_Allocate() {
        using var program = O5ScriptEngine.Compile("tag T => \"{#Title}: {#Bpm}\";", Types);
        O5Value[] host = [new("Song"), new(180.0)];
        string first = program.EvalTagString(0, host);
        long before = GC.GetAllocatedBytesForCurrentThread();
        for (int i = 0; i < 1000; i++) program.EvalTagString(0, host);
        Assert.Equal(0, GC.GetAllocatedBytesForCurrentThread() - before);
        Assert.Same(first, program.EvalTagString(0, host));
    }

    [Fact]
    public void Disposed_Program_Rejects_Values_And_Limits() {
        var program = O5ScriptEngine.Compile("tag T => #Title;", Types);
        program.Dispose();
        program.SetStepLimit(5);
        Assert.Equal(O5Value.Zero, program.EvalTag(0, [new O5Value("x")], out var status));
        Assert.Equal(O5RunStatus.Invalid, status);
    }

    [Fact]
    public void Concurrent_String_Runs_And_Dispose_Are_Safe() {
        for (int round = 0; round < 30; round++) {
            var program = O5ScriptEngine.Compile("sta s = \"\"; s = #Title; s + s", Types);
            Parallel.For(0, 8, worker => {
                O5Value[] host = [new("w" + worker)];
                for (int i = 0; i < 200; i++) {
                    if (worker == 0 && i == 100) program.Dispose();
                    var got = program.Execute(host, out var status);
                    Assert.True(status == O5RunStatus.Ok ? got.Str == $"w{worker}w{worker}" : status == O5RunStatus.Invalid);
                }
            });
        }
    }

    [Fact]
    public void SharedProgramSerializesRuns() {
        using var prog = O5ScriptEngine.Compile("sta n = 0; n += #Step; tag T => \"{#Name}:{#Step}\"; n", n => n == "Name" ? O5StaticType.Str : O5StaticType.Num);
        int step = prog.HostTags.ToList().IndexOf("Step");
        const int threads = 4, runs = 20000;
        Parallel.For(0, threads, new ParallelOptions { MaxDegreeOfParallelism = threads }, t => {
            var host = new O5Value[2];
            host[step] = new(1);
            host[1 - step] = new("thread" + t);
            for (int i = 0; i < runs; i++) {
                prog.ExecuteNum(host);
                Assert.Equal($"thread{t}:1", prog.EvalTagString(0, host));
            }
        });
        Assert.Equal(threads * runs + 1, prog.ExecuteNum(new[] { step == 0 ? new O5Value(1) : new(""), step == 1 ? new O5Value(1) : new("") }));
    }

    [Fact]
    public void ResultsStayTheSameOnceCompiled() {
        using var prog = O5ScriptEngine.Compile("let s = 0; lop |i| 100 { s += i * #A; if s > 1000 { out; } } s");
        for (int i = 0; i < 10; i++) {
            Assert.Equal(1035, prog.ExecuteNum(new double[] { 1 }));
            prog.SetStepLimit(20);
            Assert.True(double.IsNaN(prog.ExecuteNum(new double[] { 1 })));
            Assert.Equal(O5RunStatus.StepLimitExceeded, prog.LastStatus);
            prog.SetStepLimit(0);
        }
    }
}
