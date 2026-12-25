using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using O5Script.Common;
using O5Script.Native;

namespace O5Script;

/// <summary>What an `ext fun` of a script does. An exception fails the script.</summary>
public delegate O5Value O5HostFunction(ReadOnlySpan<O5Value> args);

/// <summary>
/// A compiled script with its globals. Every member is safe to use from any
/// thread. Inputs belong to the program: threads that set different ones have
/// to hold a lock from the first <see cref="SetInput(int, O5Value)"/> to the end of the call.
/// </summary>
public sealed unsafe class O5ScriptProgram : IDisposable {
    // 1 while a thread is inside, and which. See Enter.
    private int _busy;
    private int _owner;
    private IntPtr _handle;
    private readonly string _name;
    private readonly O5Function[] _functions;
    private readonly O5Input[] _inputs;
    private readonly O5Function[] _hosts;
    private readonly Dictionary<string, int> _byName = new(StringComparer.Ordinal);
    private readonly bool[] _uses;
    // Scripts mostly return the same value every frame, so its text is kept.
    private readonly Memo[] _memos;
    private readonly O5NativeValue* _values;
    private readonly string?[] _inputTexts;
    private readonly Buffer[] _inputBytes;
    private Buffer _argBytes, _resultBytes;
    // Keeps what native code points to alive.
    private readonly O5NativeHostFunction?[] _bound;
    private Exception? _hostError;
    private string _error = string.Empty;
    private int _line, _column;

    private struct Memo {
        public string? Text;
        // The UTF-8 form of Text, or null when it came from Bits.
        public byte[]? Bytes;
        public int Length;
        public long Bits;
    }
    // Memory that native code may read: nothing has to be pinned.
    private struct Buffer {
        public byte* At;
        public int Size;
        public void Reserve(int size) {
            if (size <= Size) return;
            At = (byte*)(At == null ? Marshal.AllocHGlobal((IntPtr)(size * 2L)) : Marshal.ReAllocHGlobal((IntPtr)At, (IntPtr)(size * 2L)));
            Size = size * 2;
        }
        public void Free() {
            Marshal.FreeHGlobal((IntPtr)At);
            At = null;
            Size = 0;
        }
    }

    /// <summary>The main program: what stands outside of functions. Its value is the last expression.</summary>
    public O5Function Main => _functions[0];
    /// <summary>The main program at 0, then every `pub fun` in the order of the script.</summary>
    public IReadOnlyList<O5Function> Functions => _functions;
    public IReadOnlyList<O5Input> Inputs => _inputs;
    /// <summary>What <see cref="Bind"/> has to provide before the script calls it.</summary>
    public IReadOnlyList<O5Function> HostFunctions => _hosts;
    public IReadOnlyList<O5Note> Warnings { get; }
    public bool IsValid => _handle != IntPtr.Zero;
    /// <summary>How the last call ended.</summary>
    public O5RunStatus LastStatus { get; private set; }
    /// <summary>Why the last failed call failed, with the place in the script.</summary>
    public O5RunException LastError => new(_name, LastStatus, _error, _line, _column, _hostError);

    internal O5ScriptProgram(IntPtr handle, string name, IReadOnlyList<O5Note> warnings) {
        _handle = handle;
        _name = name;
        Warnings = warnings;
        _functions = new O5Function[NativeO5Script.o5s_functions(handle)];
        for (int i = 0; i < _functions.Length; i++) {
            string n = NativeO5Script.Text(NativeO5Script.o5s_function(handle, i, out var type, out int count));
            var types = new O5Type[count];
            for (int k = 0; k < count; k++) types[k] = NativeO5Script.o5s_param(handle, i, k);
            _functions[i] = new O5Function(n, type, types);
            _byName[n] = i;
        }
        _hosts = new O5Function[NativeO5Script.o5s_hosts(handle)];
        for (int i = 0; i < _hosts.Length; i++) {
            string n = NativeO5Script.Text(NativeO5Script.o5s_host(handle, i, out var type, out int count));
            var types = new O5Type[count];
            for (int k = 0; k < count; k++) types[k] = NativeO5Script.o5s_host_param(handle, i, k);
            _hosts[i] = new O5Function(n, type, types);
        }
        _bound = new O5NativeHostFunction?[_hosts.Length];
        _inputs = new O5Input[NativeO5Script.o5s_inputs(handle)];
        for (int i = 0; i < _inputs.Length; i++) {
            string n = NativeO5Script.Text(NativeO5Script.o5s_input(handle, i, out var type));
            _inputs[i] = new O5Input(n, type);
        }
        _uses = new bool[_functions.Length * _inputs.Length];
        for (int i = 0; i < _uses.Length; i++) _uses[i] = NativeO5Script.o5s_uses(handle, i / _inputs.Length, i % _inputs.Length) != 0;
        _values = NativeO5Script.o5s_input_values(handle);
        _inputTexts = new string?[_inputs.Length];
        _inputBytes = new Buffer[_inputs.Length];
        _memos = new Memo[_functions.Length];
    }

    // ---- What there is ----

    /// <summary>The index of a `pub fun`, or -1.</summary>
    public int FindFunction(string name) => _byName.TryGetValue(name, out int i) ? i : -1;
    /// <summary>The index of an input, or -1.</summary>
    public int FindInput(string name) => Array.FindIndex(_inputs, x => x.Name == name);
    /// <summary>Whether calling the function may read the input. If not, there is no need to work it out.</summary>
    public bool UsesInput(int function, int input) =>
        (uint)function < (uint)_functions.Length && (uint)input < (uint)_inputs.Length && _uses[function * _inputs.Length + input];

    // ---- One at a time ----

    // A run takes nanoseconds, so this costs half of what Monitor does and never
    // waits long.
    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    private void Enter() {
        if (Interlocked.CompareExchange(ref _busy, 1, 0) != 0) EnterContended();
        _owner = Environment.CurrentManagedThreadId;
    }
    private void EnterContended() {
        // Only this thread itself could have written its own number.
        if (Volatile.Read(ref _owner) == Environment.CurrentManagedThreadId)
            throw new InvalidOperationException("A host function cannot use the program that called it.");
        var wait = new SpinWait();
        do wait.SpinOnce(); while (Interlocked.CompareExchange(ref _busy, 1, 0) != 0);
    }
    // Reads `this` after the native call, which also holds off the finalizer: it
    // would free the program under a running call.
    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    private void Exit() {
        _owner = 0;
        Volatile.Write(ref _busy, 0);
    }

    // ---- Values ----

    private static void Convert(O5Type type, in O5Value value, O5NativeValue* to, string what) {
        switch (type) {
            case O5Type.Num when value.Type is O5Type.Num or O5Type.Int or O5Type.Bool: to->Num = value.Num; return;
            case O5Type.Int when value.Type is O5Type.Int or O5Type.Bool: to->Int = value.Int; return;
            // Hosts often have nothing but doubles.
            case O5Type.Int when value.Type == O5Type.Num && value.Num == Math.Floor(value.Num) && Math.Abs(value.Num) < 9.2e18: to->Int = value.Int; return;
            case O5Type.Bool when value.Type != O5Type.Str && value.Type != O5Type.None: to->Int = value.Bool ? 1 : 0; return;
        }
        throw new ArgumentException($"`{what}` is {type}, but the value is {value.Type}{(value.Type == O5Type.Num ? " " + value : "")}.");
    }
    private static void Encode(string text, ref Buffer buffer, int at, O5NativeValue* to) {
        int most = text.Length * 3 + 1;
        buffer.Reserve(at + most);
        fixed (char* p = text) to->Length = text.Length == 0 ? 0 : Encoding.UTF8.GetBytes(p, text.Length, buffer.At + at, most);
        to->Str = buffer.At + at;
    }

    /// <summary>Sets an input. It keeps the value until it is set again; before that it is 0, false or empty.</summary>
    /// <exception cref="ArgumentException">The value has the wrong type.</exception>
    public void SetInput(int index, O5Value value) {
        if ((uint)index >= (uint)_inputs.Length) throw new ArgumentOutOfRangeException(nameof(index));
        var input = _inputs[index];
        Enter();
        try {
            if (_handle == IntPtr.Zero) return;
            if (input.Type == O5Type.Str && value.Str is { } text) {
                // Most texts stay the same between frames.
                if (_inputTexts[index] == text) return;
                Encode(text, ref _inputBytes[index], 0, _values + index);
                _inputTexts[index] = text;
            } else Convert(input.Type, value, _values + index, input.Name);
        } finally {
            Exit();
        }
    }
    /// <summary>Sets an input by its name. Returns false when the script has none like that.</summary>
    public bool SetInput(string name, O5Value value) {
        int i = FindInput(name);
        if (i < 0) return false;
        SetInput(i, value);
        return true;
    }

    // ---- Calls ----

    // Callers stay inside until they have decoded the result: its text is gone
    // with the next run.
    private bool Go(int function, ReadOnlySpan<O5Value> args, O5NativeValue* result) {
        _hostError = null;
        if (_handle == IntPtr.Zero || (uint)function >= (uint)_functions.Length) {
            LastStatus = O5RunStatus.Invalid;
            _error = _handle == IntPtr.Zero ? "the program is disposed" : "there is no such function";
            _line = _column = 0;
            return false;
        }
        var types = _functions[function].Parameters;
        int count = types.Count;
        if (args.Length != count) throw new ArgumentException($"`{_functions[function].Name}` takes {count} arguments, but there are {args.Length}.");
        O5NativeValue* native = stackalloc O5NativeValue[count];
        if (count > 0) Pass(function, args, native);
        LastStatus = NativeO5Script.o5s_call(_handle, function, native, count, result);
        if (LastStatus == O5RunStatus.Ok) return true;
        _error = NativeO5Script.Text(NativeO5Script.o5s_failure(_handle, out _line, out _column));
        return false;
    }
    private void Pass(int function, ReadOnlySpan<O5Value> args, O5NativeValue* native) {
        var types = _functions[function].Parameters;
        // First all the room, so that no text moves afterwards.
        int size = 0;
        foreach (ref readonly var a in args) if (a.Str is { } s) size += s.Length * 3 + 1;
        _argBytes.Reserve(size);
        int at = 0;
        for (int i = 0; i < args.Length; i++) {
            if (types[i] == O5Type.Str && args[i].Str is { } text) {
                Encode(text, ref _argBytes, at, native + i);
                at += text.Length * 3 + 1;
            } else Convert(types[i], args[i], native + i, $"{_functions[function].Name}, argument {i + 1}");
        }
    }

    private O5Value Decode(int function, in O5NativeValue v) => _functions[function].Result switch {
        O5Type.Int => new O5Value(v.Int),
        O5Type.Num => new O5Value(v.Num),
        O5Type.Bool => new O5Value(v.Int != 0),
        O5Type.Str => new O5Value(TextOf(function, v)),
        _ => default
    };
    private string TextOf(int function, in O5NativeValue v) {
        ref var memo = ref _memos[function];
        var type = _functions[function].Result;
        if (type != O5Type.Str) {
            if (memo.Text != null && memo.Bits == v.Int) return memo.Text;
            memo.Bits = v.Int;
            return memo.Text = (type == O5Type.Num ? new O5Value(v.Num) : type == O5Type.Int ? new O5Value(v.Int) : type == O5Type.Bool ? new O5Value(v.Int != 0) : default).ToString();
        }
        int length = checked((int)v.Length);
        if (length == 0) return string.Empty;
        var bytes = new ReadOnlySpan<byte>(v.Str, length);
        if (memo.Bytes != null && memo.Length == length && bytes.SequenceEqual(memo.Bytes.AsSpan(0, length))) return memo.Text!;
        if (memo.Bytes == null || memo.Bytes.Length < length) memo.Bytes = new byte[length * 2];
        bytes.CopyTo(memo.Bytes);
        memo.Length = length;
        return memo.Text = Encoding.UTF8.GetString(v.Str, length);
    }

    /// <summary>Calls a function. Returns false when it failed; then <see cref="LastError"/> says why.</summary>
    /// <exception cref="ArgumentException">The arguments do not fit the function.</exception>
    public bool TryCall(int function, ReadOnlySpan<O5Value> args, out O5Value result) {
        O5NativeValue native;
        Enter();
        try {
            bool ok = Go(function, args, &native);
            result = ok ? Decode(function, native) : default;
            return ok;
        } finally {
            Exit();
        }
    }
    /// <summary>The same for a function without parameters.</summary>
    public bool TryCall(int function, out O5Value result) => TryCall(function, default, out result);
    /// <summary>Calls a function and gives its result as text, whatever its type. Does not allocate while the result stays the same.</summary>
    public bool TryCallText(int function, ReadOnlySpan<O5Value> args, out string text) {
        O5NativeValue native;
        Enter();
        try {
            bool ok = Go(function, args, &native);
            text = ok ? TextOf(function, native) : string.Empty;
            return ok;
        } finally {
            Exit();
        }
    }
    public bool TryCallText(int function, out string text) => TryCallText(function, default, out text);

    /// <exception cref="O5RunException">The script failed, or there is no such function.</exception>
    /// <exception cref="ArgumentException">The arguments do not fit the function.</exception>
    public O5Value Call(int function, ReadOnlySpan<O5Value> args = default) {
        O5NativeValue native;
        Enter();
        try {
            return Go(function, args, &native) ? Decode(function, native) : throw LastError;
        } finally {
            Exit();
        }
    }
    /// <inheritdoc cref="Call(int, ReadOnlySpan{O5Value})"/>
    public O5Value Call(string function, params O5Value[] args) {
        int i = FindFunction(function);
        return i >= 0 ? Call(i, args) : throw new ArgumentException($"The script has no `pub fun {function}`.");
    }
    /// <summary>Runs the main program.</summary>
    /// <exception cref="O5RunException">The script failed.</exception>
    public O5Value Run() => Call(0);

    // ---- Around it ----

    /// <summary>Provides an `ext fun`. Returns false when the script has none like that.</summary>
    public bool Bind(string name, O5HostFunction function) {
        if (function == null) throw new ArgumentNullException(nameof(function));
        int i = Array.FindIndex(_hosts, x => x.Name == name);
        if (i < 0) return false;
        O5NativeHostFunction native = (_, args, result) => CallHost(_hosts[i], function, args, result);
        Enter();
        try {
            if (_handle == IntPtr.Zero) return false;
            NativeO5Script.o5s_bind(_handle, i, Marshal.GetFunctionPointerForDelegate(native), IntPtr.Zero);
            _bound[i] = native;
        } finally {
            Exit();
        }
        return true;
    }
    // No exception may leave this: there is native code around it.
    private int CallHost(O5Function f, O5HostFunction function, O5NativeValue* args, O5NativeValue* result) {
        try {
            var values = new O5Value[f.Parameters.Count];
            for (int i = 0; i < values.Length; i++) {
                values[i] = f.Parameters[i] switch {
                    O5Type.Int => new O5Value(args[i].Int),
                    O5Type.Num => new O5Value(args[i].Num),
                    O5Type.Bool => new O5Value(args[i].Int != 0),
                    _ => new O5Value(Encoding.UTF8.GetString(args[i].Str, checked((int)args[i].Length)))
                };
            }
            var value = function(values);
            if (f.Result == O5Type.Str && value.Str is { } text) Encode(text, ref _resultBytes, 0, result);
            else if (f.Result != O5Type.None) Convert(f.Result, value, result, f.Name);
            return 0;
        } catch (Exception e) {
            _hostError = e;
            return 1;
        }
    }

    /// <summary>How many loop rounds and calls one call may take. 100 million unless set, 0 for no limit.</summary>
    public void SetLimit(long steps) {
        Enter();
        try {
            if (_handle != IntPtr.Zero) NativeO5Script.o5s_limit(_handle, steps);
        } finally {
            Exit();
        }
    }
    /// <summary>The globals start over with the next call.</summary>
    public void Reset() {
        Enter();
        try {
            if (_handle != IntPtr.Zero) NativeO5Script.o5s_reset(_handle);
        } finally {
            Exit();
        }
    }
    /// <summary>What the script printed since the last time, up to 64 KB.</summary>
    public string TakeOutput() {
        Enter();
        try {
            if (_handle == IntPtr.Zero) return string.Empty;
            byte* text = NativeO5Script.o5s_output(_handle, out long length);
            return length == 0 ? string.Empty : Encoding.UTF8.GetString(text, (int)length);
        } finally {
            Exit();
        }
    }

    public void Dispose() {
        Enter();
        try {
            Free();
        } finally {
            Exit();
        }
        GC.SuppressFinalize(this);
    }
    ~O5ScriptProgram() => Free();
    private void Free() {
        if (_handle == IntPtr.Zero) return;
        NativeO5Script.o5s_free(_handle);
        _handle = IntPtr.Zero;
        // Null when the constructor did not get that far.
        if (_inputBytes != null) for (int i = 0; i < _inputBytes.Length; i++) _inputBytes[i].Free();
        _argBytes.Free();
        _resultBytes.Free();
    }
}
