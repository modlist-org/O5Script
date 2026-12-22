using System;
using System.Collections.Generic;
using System.Globalization;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using O5Script.Common;
using O5Script.Native;

namespace O5Script;

/// <summary>
/// A compiled script and its persistent state. Runs are serialized per program,
/// so it is safe to share between threads.
/// </summary>
public sealed unsafe class O5ScriptProgram : IDisposable {
    // 1 while a thread is inside. See Enter.
    private int _busy;
    private long _handle;
    private readonly string[] _hostTags;
    private readonly string[] _tags;
    private readonly Dictionary<string, int> _tagLookup;
    // Last result per entry point (tags, then the main program). HUD scripts
    // mostly return the same value every frame, so reuse its decoded text.
    private readonly ResultMemo[] _memos;
    private readonly O5StaticType[] _hostTypes;
    private readonly O5StaticType[] _tagTypes;
    // Per entry point (tags, then the main program), then per host tag.
    private readonly bool[] _hostUse;
    // Per entry point: the host tags a run may read. Only those are passed on.
    private readonly int[][] _reads;
    // Host values as the native side reads them, then 256 bytes of text per tag.
    // Unmanaged, so nothing is pinned or copied again for an unchanged string.
    // Allocated by the first run that needs them.
    private O5NativeResult* _hostValues;
    private byte* _hostText;
    private string?[]? _hostTexts;

    private const int MaxStringBytes = 256;

    private struct ResultMemo {
        public string? Text;
        // The UTF-8 form of Text, or null when it came from NumBits.
        public byte[]? Bytes;
        public int Length;
        public long NumBits;
    }

    public IReadOnlyList<string> HostTags => _hostTags;
    public IReadOnlyList<string> Tags => _tags;
    /// <summary>Declared type of each host tag, by index.</summary>
    public IReadOnlyList<O5StaticType> HostTagTypes => _hostTypes;
    /// <summary>Result type of each tag, by index. A run that breaks it fails with <see cref="O5RunStatus.InvalidType"/>.</summary>
    public IReadOnlyList<O5StaticType> TagTypes => _tagTypes;
    public bool IsValid => _handle != 0;
    /// <summary>
    /// Outcome of the most recent run. A failed run returns NaN, "" or
    /// <see cref="O5Value.Zero"/>, which a script can also return on success.
    /// </summary>
    public O5RunStatus LastStatus { get; private set; }

    internal O5ScriptProgram(long handle, ReadOnlySpan<O5StaticType> hostTypes) {
        _handle = handle;

        nuint hostCount = NativeO5Script.o5s_host_tag_count(handle);
        _hostTags = new string[hostCount];
        byte[] buf = new byte[256];
        fixed (byte* pBuf = buf) {
            for (nuint i = 0; i < hostCount; i++) {
                nuint len = NativeO5Script.o5s_host_tag_name(handle, i, pBuf, (nuint)buf.Length);
                _hostTags[i] = Encoding.UTF8.GetString(pBuf, (int)len);
            }
        }

        nuint tagCount = NativeO5Script.o5s_tag_count(handle);
        _tags = new string[tagCount];
        _tagLookup = new Dictionary<string, int>((int)tagCount, StringComparer.Ordinal);
        fixed (byte* pBuf = buf) {
            for (nuint i = 0; i < tagCount; i++) {
                nuint len = NativeO5Script.o5s_tag_name(handle, i, pBuf, (nuint)buf.Length);
                string name = Encoding.UTF8.GetString(pBuf, (int)len);
                _tags[i] = name;
                _tagLookup[name] = (int)i;
            }
        }
        _memos = new ResultMemo[tagCount + 1];

        // Tags without a declared type are numbers.
        _hostTypes = new O5StaticType[hostCount];
        hostTypes.Slice(0, Math.Min(hostTypes.Length, _hostTypes.Length)).CopyTo(_hostTypes);
        _tagTypes = new O5StaticType[tagCount];
        for (int i = 0; i < _tagTypes.Length; i++) {
            _tagTypes[i] = (O5StaticType)NativeO5Script.o5s_tag_type(handle, (nuint)i);
        }
        _hostUse = new bool[(_tags.Length + 1) * _hostTags.Length];
        for (int i = 0; i < _hostUse.Length; i++) {
            _hostUse[i] = NativeO5Script.o5s_tag_uses_host(handle, (nuint)(i / _hostTags.Length), (nuint)(i % _hostTags.Length)) != 0;
        }
        _reads = new int[_tags.Length + 1][];
        var reads = new List<int>();
        for (int slot = 0; slot < _reads.Length; slot++) {
            reads.Clear();
            for (int i = 0; i < _hostTags.Length; i++) {
                if (UsesHost(slot, i)) reads.Add(i);
            }
            _reads[slot] = reads.ToArray();
        }
    }

    /// <summary>Whether running the tag may read the host tag. Values of the others can be left at their default.</summary>
    public bool TagUsesHost(int tagIndex, int hostIndex) =>
        (uint)tagIndex < (uint)_tags.Length && UsesHost(tagIndex, hostIndex);

    /// <summary>Whether running the main program may read the host tag.</summary>
    public bool MainUsesHost(int hostIndex) => UsesHost(MainSlot, hostIndex);

    private bool UsesHost(int slot, int hostIndex) =>
        (uint)hostIndex < (uint)_hostTags.Length && _hostUse[slot * _hostTags.Length + hostIndex];

    /// <summary>Instructions each later run may execute. 0 selects the built-in limit of 1,000,000, which is also the maximum.</summary>
    public void SetStepLimit(int limit) {
        Enter();
        try {
            if (_handle != 0) NativeO5Script.o5s_set_step_limit(_handle, (uint)Math.Max(0, limit));
        } finally {
            Exit();
        }
    }

    // A run takes nanoseconds and never calls back into managed code, so this
    // costs half of what Monitor does and never waits long.
    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    private void Enter() {
        if (Interlocked.CompareExchange(ref _busy, 1, 0) != 0) EnterContended();
    }

    private void EnterContended() {
        var wait = new SpinWait();
        do wait.SpinOnce(); while (Interlocked.CompareExchange(ref _busy, 1, 0) != 0);
    }

    // Reads `this` after the native call, which also holds off the finalizer: it
    // would free the program under a running call.
    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    private void Exit() => Volatile.Write(ref _busy, 0);

    private int MainSlot => _tags.Length;

    private static bool IsString(in O5NativeResult res) => res.ValType == (byte)O5Type.Str;

    private string StringOf(int slot, in O5NativeResult res) {
        int length = (int)res.StrLen;
        if (length == 0) return string.Empty;
        var bytes = new ReadOnlySpan<byte>(res.StrPtr, length);
        ref var memo = ref _memos[slot];
        if (memo.Bytes != null && memo.Length == length && bytes.SequenceEqual(memo.Bytes.AsSpan(0, length))) return memo.Text!;
        if (memo.Bytes == null || memo.Bytes.Length < length) memo.Bytes = new byte[Math.Min(MaxStringBytes, length * 2)];
        bytes.CopyTo(memo.Bytes);
        memo.Length = length;
        return memo.Text = Encoding.UTF8.GetString(res.StrPtr, length);
    }

    private string TextOf(int slot, in O5NativeResult res) {
        if (IsString(res)) return StringOf(slot, res);
        long bits = BitConverter.DoubleToInt64Bits(res.Num);
        ref var memo = ref _memos[slot];
        if (memo.Text != null && memo.Bytes == null && memo.NumBits == bits) return memo.Text;
        memo.Bytes = null;
        memo.NumBits = bits;
        return memo.Text = res.Num.ToString(CultureInfo.InvariantCulture);
    }

    // Callers stay inside the gate until they have decoded the result: its
    // string points into native memory that the next run overwrites.
    private bool Run(int slot, ReadOnlySpan<double> hostVars, O5NativeResult* res) {
        if (!CanRun(slot)) return false;
        fixed (double* p = hostVars) {
            return Done(slot == _tags.Length
                ? NativeO5Script.o5s_run(_handle, p, (nuint)hostVars.Length, res)
                : NativeO5Script.o5s_run_tag(_handle, (nuint)slot, p, (nuint)hostVars.Length, res));
        }
    }

    private bool Run(int slot, ReadOnlySpan<O5Value> hostValues, O5NativeResult* res) {
        if (!CanRun(slot)) return false;
        int count = Math.Min(hostValues.Length, _hostTags.Length);
        if (_hostValues == null) _hostValues = (O5NativeResult*)Allocate(_hostTags.Length * sizeof(O5NativeResult));
        foreach (int i in _reads[slot]) {
            if (i >= count) break;
            ref readonly var value = ref hostValues[i];
            if (value.Type == O5Type.Str) {
                SetHostText(i, value.Str ?? string.Empty);
            } else {
                _hostValues[i].Num = value.Num;
                _hostValues[i].ValType = (byte)O5Type.Num;
            }
        }
        return Done(slot == _tags.Length
            ? NativeO5Script.o5s_run_values(_handle, _hostValues, (nuint)count, res)
            : NativeO5Script.o5s_run_tag_values(_handle, (nuint)slot, _hostValues, (nuint)count, res));
    }

    private bool CanRun(int slot) {
        if (_handle != 0 && (uint)slot < (uint)_memos.Length) return true;
        LastStatus = O5RunStatus.Invalid;
        return false;
    }

    private bool Done(int status) {
        LastStatus = (O5RunStatus)status;
        return status == 0;
    }

    private static void* Allocate(int bytes) {
        // At least one byte: the pointer doubles as "allocated".
        void* p = (void*)Marshal.AllocHGlobal(Math.Max(1, bytes));
        new Span<byte>(p, bytes).Clear();
        return p;
    }

    // HUD text rarely changes between frames, so an unchanged string keeps its bytes.
    private void SetHostText(int index, string text) {
        ref var native = ref _hostValues[index];
        _hostTexts ??= new string?[_hostTags.Length];
        if (!string.Equals(_hostTexts[index], text)) {
            if (_hostText == null) _hostText = (byte*)Allocate(_hostTags.Length * MaxStringBytes);
            byte* bytes = _hostText + index * MaxStringBytes;
            int chars = text.Length;
            // At least one byte per char: anything past that cannot fit.
            if (chars > MaxStringBytes) chars = CharBoundary(text, MaxStringBytes);
            while (Utf8Length(text, chars) > MaxStringBytes) chars = CharBoundary(text, chars - 1);
            fixed (char* p = text) native.StrLen = chars == 0 ? 0 : (uint)Encoding.UTF8.GetBytes(p, chars, bytes, MaxStringBytes);
            native.StrPtr = bytes;
            _hostTexts[index] = text;
        }
        native.ValType = (byte)O5Type.Str;
    }

    private static int CharBoundary(string text, int chars) =>
        chars > 0 && char.IsHighSurrogate(text[chars - 1]) ? chars - 1 : chars;

    private static int Utf8Length(string text, int chars) {
        fixed (char* p = text) return Encoding.UTF8.GetByteCount(p, chars);
    }

    private double NumAt(int slot, ReadOnlySpan<double> hostVars) {
        O5NativeResult res;
        Enter();
        try {
            return Run(slot, hostVars, &res) ? res.Num : double.NaN;
        } finally {
            Exit();
        }
    }

    private string TextAt(int slot, ReadOnlySpan<double> hostVars) {
        O5NativeResult res;
        Enter();
        try {
            return Run(slot, hostVars, &res) ? TextOf(slot, res) : string.Empty;
        } finally {
            Exit();
        }
    }

    private O5Value ValueAt(int slot, ReadOnlySpan<double> hostVars) {
        O5NativeResult res;
        Enter();
        try {
            return Run(slot, hostVars, &res) ? ToValue(slot, res) : O5Value.Zero;
        } finally {
            Exit();
        }
    }

    private double NumAt(int slot, ReadOnlySpan<O5Value> hostValues) {
        O5NativeResult res;
        Enter();
        try {
            return Run(slot, hostValues, &res) ? res.Num : double.NaN;
        } finally {
            Exit();
        }
    }

    private string TextAt(int slot, ReadOnlySpan<O5Value> hostValues) {
        O5NativeResult res;
        Enter();
        try {
            return Run(slot, hostValues, &res) ? TextOf(slot, res) : string.Empty;
        } finally {
            Exit();
        }
    }

    private O5Value ValueAt(int slot, ReadOnlySpan<O5Value> hostValues, out O5RunStatus status) {
        O5NativeResult res;
        Enter();
        try {
            bool ok = Run(slot, hostValues, &res);
            status = LastStatus;
            return ok ? ToValue(slot, res) : O5Value.Zero;
        } finally {
            Exit();
        }
    }

    private O5Value ToValue(int slot, in O5NativeResult res) =>
        IsString(res) ? O5Value.FromStr(StringOf(slot, res)) : O5Value.FromNum(res.Num);

    private int SlotOf(string tagName) => _tagLookup.TryGetValue(tagName, out int idx) ? idx : -1;

    // MainSlot is a valid Run slot but not a valid tag index.
    private int CheckTag(int tagIndex) => tagIndex < _tags.Length ? tagIndex : -1;

    public double ExecuteNum(ReadOnlySpan<double> hostVars = default) => NumAt(MainSlot, hostVars);
    public string ExecuteString(ReadOnlySpan<double> hostVars = default) => TextAt(MainSlot, hostVars);
    public O5Value Execute(ReadOnlySpan<double> hostVars = default) => ValueAt(MainSlot, hostVars);

    public double EvalTagNum(int tagIndex, ReadOnlySpan<double> hostVars = default) => NumAt(CheckTag(tagIndex), hostVars);
    public string EvalTagString(int tagIndex, ReadOnlySpan<double> hostVars = default) => TextAt(CheckTag(tagIndex), hostVars);
    public O5Value EvalTag(int tagIndex, ReadOnlySpan<double> hostVars = default) => ValueAt(CheckTag(tagIndex), hostVars);

    public double EvalTagNum(string tagName, ReadOnlySpan<double> hostVars = default) => NumAt(SlotOf(tagName), hostVars);
    public string EvalTagString(string tagName, ReadOnlySpan<double> hostVars = default) => TextAt(SlotOf(tagName), hostVars);
    public O5Value EvalTag(string tagName, ReadOnlySpan<double> hostVars = default) => ValueAt(SlotOf(tagName), hostVars);

    // Overloads for programs with string host tags. Strings over 256 UTF-8 bytes
    // are cut at a character boundary.
    public double ExecuteNum(ReadOnlySpan<O5Value> hostValues) => NumAt(MainSlot, hostValues);
    public string ExecuteString(ReadOnlySpan<O5Value> hostValues) => TextAt(MainSlot, hostValues);
    public O5Value Execute(ReadOnlySpan<O5Value> hostValues) => ValueAt(MainSlot, hostValues, out _);
    /// <summary>Also returns this run's own status, which <see cref="LastStatus"/> cannot promise when threads share the program.</summary>
    public O5Value Execute(ReadOnlySpan<O5Value> hostValues, out O5RunStatus status) => ValueAt(MainSlot, hostValues, out status);

    public double EvalTagNum(int tagIndex, ReadOnlySpan<O5Value> hostValues) => NumAt(CheckTag(tagIndex), hostValues);
    public string EvalTagString(int tagIndex, ReadOnlySpan<O5Value> hostValues) => TextAt(CheckTag(tagIndex), hostValues);
    public O5Value EvalTag(int tagIndex, ReadOnlySpan<O5Value> hostValues) => ValueAt(CheckTag(tagIndex), hostValues, out _);
    /// <inheritdoc cref="Execute(ReadOnlySpan{O5Value}, out O5RunStatus)"/>
    public O5Value EvalTag(int tagIndex, ReadOnlySpan<O5Value> hostValues, out O5RunStatus status) => ValueAt(CheckTag(tagIndex), hostValues, out status);

    public void ResetState() {
        Enter();
        try {
            if (_handle != 0) NativeO5Script.o5s_reset_state(_handle);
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
        if (_handle == 0) return;
        NativeO5Script.o5s_free(_handle);
        _handle = 0;
        Marshal.FreeHGlobal((IntPtr)_hostValues);
        Marshal.FreeHGlobal((IntPtr)_hostText);
        _hostValues = null;
        _hostText = null;
    }
}
