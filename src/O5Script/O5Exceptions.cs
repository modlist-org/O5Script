using System;
using System.Collections.Generic;
using System.Linq;
using O5Script.Common;

namespace O5Script;

/// <summary>A script does not compile. <see cref="Errors"/> has everything that is wrong, the message the first of it.</summary>
public sealed class O5CompileException : InvalidOperationException {
    public IReadOnlyList<O5Note> Errors { get; }
    public int Line => Errors[0].Line;
    public int Column => Errors[0].Column;

    internal O5CompileException(string name, IReadOnlyList<O5Note> errors)
        : base(string.Join("\n", errors.Select(e => $"{name}:{e}"))) => Errors = errors;
}

/// <summary>A script failed while running. Line and column are 0 when unknown.</summary>
public sealed class O5RunException : InvalidOperationException {
    public O5RunStatus Status { get; }
    public string Error { get; }
    public int Line { get; }
    public int Column { get; }

    internal O5RunException(string name, O5RunStatus status, string error, int line, int column, Exception? inner)
        : base(line == 0 ? $"{name}: {error}" : $"{name}:{line}:{column}: {error}", inner) {
        Status = status;
        Error = error;
        Line = line;
        Column = column;
    }
}
