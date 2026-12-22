using System;
using System.Runtime.InteropServices;
using System.Text;
using O5Script.Common;
using O5Script.Native;

namespace O5Script;

public static class O5ScriptEngine {
    public static bool IsAvailable => NativeO5Script.IsAvailable;

    /// <exception cref="O5CompileException">The source does not compile.</exception>
    /// <exception cref="DllNotFoundException">The native library is missing or outdated.</exception>
    public static O5ScriptProgram Compile(string source) {
        if (source == null) throw new ArgumentNullException(nameof(source));
        return Compile(Encoding.UTF8.GetBytes(source).AsSpan());
    }

    /// <summary>Compiles a source whose host tags are all numbers.</summary>
    public static O5ScriptProgram Compile(ReadOnlySpan<byte> utf8Source) => Compile(utf8Source, default(ReadOnlySpan<O5StaticType>));

    /// <summary>
    /// Compiles with the type <paramref name="hostType"/> gives for each host tag,
    /// so misused tags are compile errors and tag result types are known.
    /// </summary>
    /// <exception cref="O5CompileException">The source does not compile.</exception>
    /// <exception cref="DllNotFoundException">The native library is missing or outdated.</exception>
    public static O5ScriptProgram Compile(string source, Func<string, O5StaticType> hostType) {
        if (source == null) throw new ArgumentNullException(nameof(source));
        if (hostType == null) throw new ArgumentNullException(nameof(hostType));
        ReadOnlySpan<byte> utf8 = Encoding.UTF8.GetBytes(source);
        Span<O5StaticType> any = stackalloc O5StaticType[MaxHostTags];
        any.Fill(O5StaticType.Dynamic);
        // Tag names are only known after a compile; untyped tags accept any use.
        var draft = Compile(utf8, any);
        if (draft.HostTags.Count == 0) return draft;
        var types = new O5StaticType[draft.HostTags.Count];
        using (draft) {
            for (int i = 0; i < types.Length; i++) types[i] = hostType(draft.HostTags[i]);
        }
        return Compile(utf8, types);
    }

    // max_host_tags in native/src/types.zig.
    private const int MaxHostTags = 128;

    private static unsafe O5ScriptProgram Compile(ReadOnlySpan<byte> utf8Source, ReadOnlySpan<O5StaticType> hostTypes) {
        if (!IsAvailable) throw new DllNotFoundException("The o5script native library is missing or outdated.");
        byte empty = 0;
        fixed (byte* p = utf8Source)
        fixed (O5StaticType* t = hostTypes) {
            long handle = NativeO5Script.o5s_compile(p != null ? p : &empty, (nuint)utf8Source.Length, (byte*)t, (nuint)hostTypes.Length);
            if (handle != 0) return new O5ScriptProgram(handle, hostTypes);
        }
        byte* name = stackalloc byte[64];
        int length = (int)NativeO5Script.o5s_last_error(name, 64, out uint line);
        throw new O5CompileException(length > 0 ? Encoding.UTF8.GetString(name, length) : "Unknown", (int)line);
    }

    public static double EvalNum(string source, ReadOnlySpan<double> hostVars = default) {
        using var prog = Compile(source);
        return prog.ExecuteNum(hostVars);
    }

    public static string EvalString(string source, ReadOnlySpan<double> hostVars = default) {
        using var prog = Compile(source);
        return prog.ExecuteString(hostVars);
    }

    public static O5Value Eval(string source, ReadOnlySpan<double> hostVars = default) {
        using var prog = Compile(source);
        return prog.Execute(hostVars);
    }

    /// <summary>Drains the Dbg.out buffer accumulated by the last run. VM-side buffer is fixed at 256B.</summary>
    public static unsafe string DrainDebugOutput() {
        // Hosts drain after every run, mostly to find nothing.
        byte* buf = stackalloc byte[256];
        int length = (int)NativeO5Script.o5s_dbg_take(buf, 256);
        return length == 0 ? string.Empty : Encoding.UTF8.GetString(buf, length);
    }

    /// <summary>Feeds one Dbg.in line (truncated to 256B). Returns bytes stored.</summary>
    public static unsafe int FeedDebugInput(string line) {
        if (line == null) return 0;
        byte[] bytes = Encoding.UTF8.GetBytes(line);
        int length = Math.Min(bytes.Length, 256);
        // Do not cut a UTF-8 sequence in half.
        while (length > 0 && length < bytes.Length && (bytes[length] & 0xC0) == 0x80) length--;
        byte empty = 0;
        fixed (byte* p = bytes) {
            return (int)NativeO5Script.o5s_dbg_feed(p != null ? p : &empty, (nuint)length);
        }
    }

    /// <summary>Seeds the Rng state. 0 selects the default seed.</summary>
    public static void SeedRng(ulong seed) {
        NativeO5Script.o5s_rng_seed(seed);
    }
}
