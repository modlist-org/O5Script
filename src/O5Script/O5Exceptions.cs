using System;
using System.Collections.Generic;
using System.Linq;
using O5Script.Common;

namespace O5Script;

/// <summary>A script does not compile. The message has everything that is wrong, <see cref="Errors"/> the same one by one.</summary>
public sealed class O5CompileException : InvalidOperationException {
    /// <summary>All errors in the order of the script, at least one.</summary>
    public IReadOnlyList<O5Note> Errors { get; }
    /// <summary>The line of the first error, or 0 when unknown.</summary>
    public int Line => Errors[0].Line;
    /// <summary>The column of the first error, or 0 when unknown.</summary>
    public int Column => Errors[0].Column;

    internal O5CompileException(string name, IReadOnlyList<O5Note> errors)
        : base(string.Join("\n", errors.Select(e => $"{name}:{e}"))) => Errors = errors;
}

/// <summary>A script failed while running. What a host function threw is the <see cref="Exception.InnerException"/>.</summary>
public sealed class O5RunException : InvalidOperationException {
    /// <summary>How the call ended.</summary>
    public O5RunStatus Status { get; }
    /// <summary>What went wrong, without the place.</summary>
    public string Error { get; }
    /// <summary>The line in the script, or 0 when unknown.</summary>
    public int Line { get; }
    /// <summary>The column in that line, or 0 when unknown.</summary>
    public int Column { get; }

    internal O5RunException(string name, O5RunStatus status, string error, int line, int column, Exception? inner)
        : base(line == 0 ? $"{name}: {error}" : $"{name}:{line}:{column}: {error}", inner) {
        Status = status;
        Error = error;
        Line = line;
        Column = column;
    }
}
