using System;
using System.Collections.Generic;
using System.Text;
using O5Script.Common;
using O5Script.Native;

namespace O5Script;

/// <summary>Compiles scripts. Any thread may do so.</summary>
public static class O5ScriptEngine {
    /// <summary>Whether the native library was found and fits this assembly. If not, <see cref="Compile"/> says why.</summary>
    public static bool IsAvailable => NativeO5Script.Problem == null;

    /// <summary>Compiles a script to machine code. <paramref name="name"/> is what messages call it.</summary>
    /// <exception cref="O5CompileException">The source does not compile.</exception>
    /// <exception cref="DllNotFoundException">The native library is missing or has another version.</exception>
    public static unsafe O5ScriptProgram Compile(string source, string name = "script") {
        if (source == null) throw new ArgumentNullException(nameof(source));
        if (name == null) throw new ArgumentNullException(nameof(name));
        if (NativeO5Script.Problem is { } problem) throw new DllNotFoundException(problem);
        byte[] text = Encoding.UTF8.GetBytes(source);
        byte[] label = Encoding.UTF8.GetBytes(name + "\0");
        IntPtr p;
        fixed (byte* t = text)
        fixed (byte* n = label) p = NativeO5Script.o5s_compile(t, text.Length, n);
        if (p == IntPtr.Zero) throw new OutOfMemoryException();
        var errors = new List<O5Note>();
        var warnings = new List<O5Note>();
        int count = NativeO5Script.o5s_notes(p);
        for (int i = 0; i < count; i++) {
            string what = NativeO5Script.Text(NativeO5Script.o5s_note(p, i, out int line, out int column, out int isError));
            (isError != 0 ? errors : warnings).Add(new O5Note(what, line, column, isError != 0));
        }
        if (errors.Count == 0) return new O5ScriptProgram(p, name, warnings);
        NativeO5Script.o5s_free(p);
        throw new O5CompileException(name, errors);
    }

    /// <summary>Compiles a script and returns the value of its main program.</summary>
    /// <exception cref="O5CompileException">The source does not compile.</exception>
    /// <exception cref="O5RunException">The script failed.</exception>
    public static O5Value Eval(string source) {
        using var program = Compile(source);
        return program.Run();
    }
}
