using System;
using System.Diagnostics;
using O5Script;
using O5Script.Common;

// dotnet run -c Release --project tests/O5Script.Bench
// ns and managed bytes per call for what a host does every frame.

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
    ext Bpm: num;
    ext Acc: num;
    ext Title: str;
    fun half(n: num): num => n / 2;
    pub fun Number(): num => Bpm * 2 + 1;
    pub fun Calls(): num => half(Bpm) + half(Acc);
    pub fun Label(): str => Bpm > 300 ? "FAST" : "NORMAL";
    pub fun Text(): str => "{Title} @ {Bpm}";
    pub fun Args(a: num, b: int, c: bool): num => c ? a + b : a;
    pub fun Size(a: str): int => a.len;
    ext fun next(x: num): num;
    ext fun play(name: str);
    pub fun Host(): num => next(Bpm);
    pub fun HostText() { play("hit.wav"); }
    pub fun Loop(): num { let s = 0.0; lop |i| 1000 { s += i * 2; } ret s; }
    """;

using var p = O5ScriptEngine.Compile(Source);
p.SetInput("Bpm", 180);
p.SetInput("Acc", 97.5);
p.SetInput("Title", "Song Title");
int number = p.FindFunction("Number"), calls = p.FindFunction("Calls"), label = p.FindFunction("Label"), text = p.FindFunction("Text"), sum = p.FindFunction("Loop");
Check(p.Call(number).Num == 361, "Number");
Check(p.Call(calls).Num == 138.75, "Calls");
Check(p.Call(label).Str == "NORMAL", "Label");
Check(p.Call(text).Str == "Song Title @ 180", "Text");
Check(p.Call(sum).Num == 999000, "Loop");
int three = p.FindFunction("Args"), size = p.FindFunction("Size"), host = p.FindFunction("Host"), hostText = p.FindFunction("HostText");
long heard = 0;
p.Bind("next", a => a[0].Num + 1);
p.Bind("play", a => { heard += a[0].Str!.Length; return default; });
Check(p.Call(three, [1.5, 2, true]).Num == 3.5 && p.Call(size, ["abc"]).Int == 3 && p.Call(host).Num == 181, "Args");
p.Call(hostText);
Check(heard == 7, "HostText");

Bench("number", n => { for (int i = 0; i < n; i++) p.TryCall(number, out _); });
Bench("set input, number", n => { for (int i = 0; i < n; i++) { p.SetInput(0, i & 255); p.TryCall(number, out _); } p.SetInput(0, 180); });
Bench("two calls inside", n => { for (int i = 0; i < n; i++) p.TryCall(calls, out _); });
Bench("fixed text", n => { for (int i = 0; i < n; i++) p.TryCall(label, out _); });
Bench("made text, same", n => { for (int i = 0; i < n; i++) p.TryCall(text, out _); });
Bench("made text, changing", n => { for (int i = 0; i < n; i++) { p.SetInput(0, i & 255); p.TryCall(text, out _); } p.SetInput(0, 180); });
Bench("three arguments", n => { for (int i = 0; i < n; i++) p.TryCall(three, [1.5, i, true], out _); });
Bench("text argument", n => { for (int i = 0; i < n; i++) p.TryCall(size, ["Song Title"], out _); });
Bench("by name", n => { for (int i = 0; i < n; i++) { p.SetInput("Bpm", 180); p.Call("Args", 1.5, 2, true); } });
Bench("host function", n => { for (int i = 0; i < n; i++) p.TryCall(host, out _); });
Bench("host function, text", n => { for (int i = 0; i < n; i++) p.TryCall(hostText, out _); });
Bench("loop of 1000", n => { for (int i = 0; i < n; i++) p.TryCall(sum, out _); });
Bench("compile", n => { for (int i = 0; i < n; i++) O5ScriptEngine.Compile(Source).Dispose(); });
