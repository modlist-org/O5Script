using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using O5Script.Common;

namespace O5Script.Native;

/// <summary>o5s_value in include/o5script.h: 8 bytes that the type gives a meaning, and the length of a text.</summary>
[StructLayout(LayoutKind.Explicit, Size = 16)]
internal unsafe struct O5NativeValue {
    [FieldOffset(0)] public long Int;
    [FieldOffset(0)] public double Num;
    [FieldOffset(0)] public byte* Str;
    [FieldOffset(8)] public long Length;
}

[UnmanagedFunctionPointer(CallingConvention.Cdecl)]
internal unsafe delegate int O5NativeHostFunction(IntPtr user, O5NativeValue* args, O5NativeValue* result);

internal static unsafe class NativeO5Script {
    // The "lib" prefix is for Windows too: o5script.dll and the managed
    // O5Script.dll are one file on a case-insensitive disk.
    private const string LibName = "libo5script";
    private const uint AbiVersion = 4;

    /// <summary>Why the library cannot be used, or null when it can.</summary>
    public static string? Problem { get; }

    static NativeO5Script() {
        var notes = new List<string>();
        try {
#if NETCOREAPP
            NativeLibrary.SetDllImportResolver(typeof(NativeO5Script).Assembly, (name, _, _) => name == LibName ? Load(notes) : IntPtr.Zero);
#else
            foreach (string path in CandidatePaths()) if (File.Exists(path) && Preload(path, notes)) break;
#endif
        } catch (Exception e) {
            notes.Add(e.Message);
        }
        string? problem = Probe();
        if (problem == null) return;
        if (RuntimeInformation.ProcessArchitecture != Architecture.X64) notes.Add($"it needs an x86-64 process, and this one is {RuntimeInformation.ProcessArchitecture}");
        if (notes.Count == 0) notes.Add("looked for " + string.Join(", ", CandidatePaths()));
        Problem = problem + ": " + string.Join("; ", notes);
    }

    // A file that was found proves nothing: Mono looks for it once more by its
    // name, and an old one lacks newer functions.
    private static string? Probe() {
        try {
            uint version = o5s_abi();
            return version == AbiVersion ? null : $"The native library libo5script has version {version}, but this O5Script.dll needs {AbiVersion}";
        } catch (Exception e) when (e is DllNotFoundException or EntryPointNotFoundException or BadImageFormatException) {
            return "The native library libo5script cannot be loaded";
        }
    }

#if NETCOREAPP
    // The first that works. Without one the runtime looks in its own places,
    // which is where files from a package are.
    private static IntPtr Load(List<string> notes) {
        foreach (string path in CandidatePaths()) {
            if (!File.Exists(path)) continue;
            try {
                IntPtr handle = NativeLibrary.Load(path);
                uint version = NativeLibrary.TryGetExport(handle, nameof(o5s_abi), out IntPtr abi) ? ((delegate* unmanaged[Cdecl]<uint>)abi)() : 0;
                if (version == AbiVersion) return handle;
                notes.Add($"{path} has version {version} and not {AbiVersion}");
                NativeLibrary.Free(handle);
            } catch (Exception e) when (e is DllNotFoundException or BadImageFormatException) {
                notes.Add(e.Message.Trim());
            }
        }
        return IntPtr.Zero;
    }
#endif

    private static List<string> CandidatePaths() {
        bool windows = Path.DirectorySeparatorChar == '\\';
        string file = windows ? "libo5script.dll" : "libo5script.so";
        var paths = new List<string>();
        void Add(string? directory, params string[] below) {
            if (string.IsNullOrEmpty(directory)) return;
            string path = Path.Combine(directory, Path.Combine(below), file);
            if (!paths.Contains(path)) paths.Add(path);
        }
        void AddAll(Func<string?> directory) {
            try {
                string? d = directory();
                Add(d);
                Add(d, "runtimes");
                Add(d, "runtimes", windows ? "win-x64" : "linux-x64", "native");
                Add(d, "UserLibs");
            } catch (Exception e) when (e is IOException or ArgumentException or NotSupportedException or UnauthorizedAccessException) {
                // There is no such directory, or nobody may know it.
            }
        }
        if (Environment.GetEnvironmentVariable("O5SCRIPT_PATH") is { Length: > 0 } exact) paths.Add(exact);
        Add(Environment.GetEnvironmentVariable("O5SCRIPT_DIR"));
        AddAll(() => Path.GetDirectoryName(typeof(NativeO5Script).Assembly.Location));
        AddAll(() => AppDomain.CurrentDomain.BaseDirectory);
        // Last, since anybody may have put something there.
        AddAll(Directory.GetCurrentDirectory);
        return paths;
    }

#if !NETCOREAPP
    // Once a file with this name is loaded, DllImport finds it.
    private static bool Preload(string path, List<string> notes) {
        IntPtr handle = IntPtr.Zero;
        if (Path.DirectorySeparatorChar == '\\') handle = LoadLibraryW(path);
        else {
            const int now = 2, global = 0x100;
            try {
                handle = DlopenLibDl2(path, now | global);
            } catch (DllNotFoundException) {
                handle = DlopenLibDl(path, now | global);
            }
        }
        if (handle == IntPtr.Zero) notes.Add($"{path} cannot be loaded");
        return handle != IntPtr.Zero;
    }

    [DllImport("libdl.so.2", EntryPoint = "dlopen", CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    private static extern IntPtr DlopenLibDl2(string fileName, int flags);

    [DllImport("libdl", EntryPoint = "dlopen", CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    private static extern IntPtr DlopenLibDl(string fileName, int flags);

    [DllImport("kernel32", EntryPoint = "LoadLibraryW", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern IntPtr LoadLibraryW(string lpFileName);
#endif

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    private static extern uint o5s_abi();
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern IntPtr o5s_compile(byte* text, long len, byte* name);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void o5s_free(IntPtr p);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int o5s_errors(IntPtr p);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int o5s_notes(IntPtr p);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern byte* o5s_note(IntPtr p, int note, out int line, out int col, out int isError);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int o5s_functions(IntPtr p);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern byte* o5s_function(IntPtr p, int fun, out O5Type type, out int parameters);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern O5Type o5s_param(IntPtr p, int fun, int param);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int o5s_inputs(IntPtr p);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern byte* o5s_input(IntPtr p, int input, out O5Type type);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern O5NativeValue* o5s_input_values(IntPtr p);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int o5s_uses(IntPtr p, int fun, int input);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int o5s_hosts(IntPtr p);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern byte* o5s_host(IntPtr p, int host, out O5Type type, out int parameters);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern O5Type o5s_host_param(IntPtr p, int host, int param);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void o5s_bind(IntPtr p, int host, IntPtr fun, IntPtr user);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern O5RunStatus o5s_call(IntPtr p, int fun, O5NativeValue* args, int count, O5NativeValue* result);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern byte* o5s_failure(IntPtr p, out int line, out int col);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern byte* o5s_output(IntPtr p, out long len);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void o5s_limit(IntPtr p, long steps);
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void o5s_reset(IntPtr p);

    /// <summary>Decodes a text that ends with a zero byte.</summary>
    public static string Text(byte* p) {
        if (p == null) return string.Empty;
        int n = 0;
        while (p[n] != 0) n++;
        return n == 0 ? string.Empty : Encoding.UTF8.GetString(p, n);
    }
}
