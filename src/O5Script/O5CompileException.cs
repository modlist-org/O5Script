using System;

namespace O5Script;

/// <summary>A script failed to compile. <see cref="Error"/> is the compiler's error name.</summary>
public sealed class O5CompileException(string error, int line)
    : InvalidOperationException($"O5Script compile error at line {line}: {error}") {
    public string Error { get; } = error;
    /// <summary>1-based source line, or 0 when the error has no position.</summary>
    public int Line { get; } = line;
}
