using System;
using System.Diagnostics;
using O5Script;
using O5Script.Common;

// dotnet run -c Release --project tests/O5Script.Bench
// ns and managed bytes per call for the calls a host makes every frame.

static void Bench(string name, Action<int> loop) {
    int n = 1;
    while (true) {
        long t = Stopwatch.GetTimestamp();
        loop(n);
        if (Stopwatch.GetElapsedTime(t).TotalMilliseconds > 5) break;
        n *= 2;
    }
    n *= 4;
    double best = double.MaxValue;
    long before = GC.GetAllocatedBytesForCurrentThread();
    for (int i = 0; i < 9; i++) {
        long t = Stopwatch.GetTimestamp();
        loop(n);
        best = Math.Min(best, Stopwatch.GetElapsedTime(t).TotalNanoseconds / n);
    }
    double bytes = (GC.GetAllocatedBytesForCurrentThread() - before) / (9.0 * n);
    Console.WriteLine($"{name,-24} {best,10:F1} ns/call {bytes,8:F1} B/call {1e9 / best,14:F0} calls/s");
}

static void Check(bool ok, string what) {
    if (!ok) throw new InvalidOperationException("wrong result: " + what);
}

const string Source = """
    fun half(n: num): num { ret n / 2; }
    tag Num => #Bpm * 2 + 1;
    tag Call => half(#Bpm) + half(#Acc);
    tag Label => #Bpm > 300 ? "FAST" : "NORMAL";
    tag Text => "{#Title} @ {#Bpm}";
    tag Loop => { let s = 0; lop |i| 1000 { s += i * 2; } s }
    #Bpm * 2 + #Acc
    """;

using var prog = O5ScriptEngine.Compile(Source, n => n == "Title" ? O5StaticType.Str : O5StaticType.Num);
// Host order of first appearance: Bpm, Acc, Title.
O5Value[] host = [new(180), new(97.5), new("Song Title")];
double[] nums = [180, 97.5];

using var numeric = O5ScriptEngine.Compile("#Bpm * 2 + #Acc");

Check(numeric.ExecuteNum(nums) == 457.5, "nums");
Check(prog.EvalTag(0, host, out _).Num == 361, "Num");
Check(prog.EvalTag(1, host, out _).Num == 138.75, "Call");
Check(prog.EvalTag(2, host, out _).Str == "NORMAL", "Label");
Check(prog.EvalTag(3, host, out _).Str == "Song Title @ 180", "Text");
Check(prog.EvalTag(4, host, out _).Num == 999000, "Loop");

Bench("ExecuteNum(double[])", n => { for (int i = 0; i < n; i++) numeric.ExecuteNum(nums); });
Bench("EvalTag num", n => { for (int i = 0; i < n; i++) prog.EvalTag(0, host, out _); });
Bench("EvalTag num changing", n => { for (int i = 0; i < n; i++) { host[0] = new(i & 255); prog.EvalTag(0, host, out _); } host[0] = new(180); });
Bench("EvalTag call", n => { for (int i = 0; i < n; i++) prog.EvalTag(1, host, out _); });
Bench("EvalTag label (str)", n => { for (int i = 0; i < n; i++) prog.EvalTag(2, host, out _); });
Bench("EvalTag text (same)", n => { for (int i = 0; i < n; i++) prog.EvalTag(3, host, out _); });
Bench("EvalTag text changing", n => { for (int i = 0; i < n; i++) { host[0] = new(i & 255); prog.EvalTag(3, host, out _); } host[0] = new(180); });
Bench("EvalTag loop_1000", n => { for (int i = 0; i < n; i++) prog.EvalTag(4, host, out _); });
