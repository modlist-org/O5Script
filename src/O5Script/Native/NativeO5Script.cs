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
    private static readonly bool Available;

    public static bool IsAvailable => Available;

    static NativeO5Script() {
#if NETCOREAPP || NET5_0_OR_GREATER || NET6_0_OR_GREATER
        try {
            NativeLibrary.SetDllImportResolver(typeof(NativeO5Script).Assembly, (name, asm, path) => {
                if (name == LibName) {
                    foreach (string candidate in CandidatePaths()) {
                        if (File.Exists(candidate) && NativeLibrary.TryLoad(candidate, out var handle)) {
                            return handle;
                        }
                    }
                }
                return IntPtr.Zero;
            });
        } catch {
        }
#endif
        Available = TryLoad() && HasExpectedAbi();
    }

    // A preloaded file proves nothing on Mono, which resolves DllImport by name,
    // and an old binary lacks newer exports. Probe a real call instead.
    private static bool HasExpectedAbi() {
        try {
            return o5s_abi() == AbiVersion;
        } catch (Exception e) when (e is DllNotFoundException or EntryPointNotFoundException or BadImageFormatException) {
            return false;
        }
    }

    private static bool TryLoad() {
        try {
            foreach (string path in CandidatePaths()) {
                if (string.IsNullOrEmpty(path) || !File.Exists(path)) continue;
                if (Preload(path)) return true;
            }
        } catch {
        }
        return false;
    }

    private static IEnumerable<string> CandidatePaths() {
        var paths = new List<string>();
        void Add(string? p) {
            if (!string.IsNullOrEmpty(p) && !paths.Contains(p!)) paths.Add(p!);
        }

        string[] names = FileNames();

        try {
            Add(Environment.GetEnvironmentVariable("O5SCRIPT_PATH"));
            string? dir = Environment.GetEnvironmentVariable("O5SCRIPT_DIR");
            if (!string.IsNullOrEmpty(dir)) {
                foreach (string n in names) Add(Path.Combine(dir, n));
            }
        } catch {
        }

        try {
            string? self = typeof(NativeO5Script).Assembly.Location;
            if (!string.IsNullOrEmpty(self)) {
                string? selfDir = Path.GetDirectoryName(self);
                if (!string.IsNullOrEmpty(selfDir)) {
                    foreach (string n in names) {
                        Add(Path.Combine(selfDir, n));
                        Add(Path.Combine(selfDir, "runtimes", n));
                        Add(Path.Combine(selfDir, "UserLibs", n));
                    }
                }
            }
        } catch {
        }

        try {
            string cwd = Directory.GetCurrentDirectory();
            if (!string.IsNullOrEmpty(cwd)) {
                foreach (string n in names) {
                    Add(Path.Combine(cwd, n));
                    Add(Path.Combine(cwd, "UserLibs", n));
                }
            }
        } catch {
        }

        try {
            string? baseDir = AppDomain.CurrentDomain.BaseDirectory;
            if (!string.IsNullOrEmpty(baseDir)) {
                foreach (string n in names) {
                    Add(Path.Combine(baseDir, n));
                    Add(Path.Combine(baseDir, "runtimes", n));
                    Add(Path.Combine(baseDir, "UserLibs", n));
                }
            }
        } catch {
        }

        return paths;
    }

    private static string[] FileNames() =>
        new[] { Path.DirectorySeparatorChar == '\\' ? "libo5script.dll" : IsMac() ? "libo5script.dylib" : "libo5script.so" };

    private static bool IsMac() => File.Exists("/System/Library/CoreServices/SystemVersion.plist");

    private static bool Preload(string fullPath) {
        try {
            if (Path.DirectorySeparatorChar == '\\') {
                return LoadLibraryW(fullPath) != IntPtr.Zero;
            }
            const int RtldNow = 2;
            int RtldGlobal = IsMac() ? 8 : 0x100;
            try {
                if (DlopenLibDl2(fullPath, RtldNow | RtldGlobal) != IntPtr.Zero) return true;
            } catch {
            }
            try {
                if (DlopenLibDl(fullPath, RtldNow | RtldGlobal) != IntPtr.Zero) return true;
            } catch {
            }
        } catch {
        }
        return false;
    }

    [DllImport("libdl.so.2", EntryPoint = "dlopen", CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    private static extern IntPtr DlopenLibDl2(string fileName, int flags);

    [DllImport("libdl", EntryPoint = "dlopen", CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    private static extern IntPtr DlopenLibDl(string fileName, int flags);

    [DllImport("kernel32", EntryPoint = "LoadLibraryW", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern IntPtr LoadLibraryW(string lpFileName);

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
