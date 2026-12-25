using System.Collections.Generic;

namespace O5Script.Common;

/// <summary>`ext Name: num;` in a script: a value that the host sets.</summary>
public sealed class O5Input(string name, O5Type type) {
    public string Name { get; } = name;
    public O5Type Type { get; } = type;
}

/// <summary>A `pub fun` that the host can call, or an `ext fun` that it provides.</summary>
public sealed class O5Function(string name, O5Type result, O5Type[] parameters) {
    /// <summary>Empty for the main program.</summary>
    public string Name { get; } = name;
    public O5Type Result { get; } = result;
    public IReadOnlyList<O5Type> Parameters { get; } = parameters;
}

/// <summary>An error or a warning about a source. Lines and columns count from 1; 0 means unknown.</summary>
public sealed class O5Note(string text, int line, int column, bool isError) {
    public string Text { get; } = text;
    public int Line { get; } = line;
    public int Column { get; } = column;
    public bool IsError { get; } = isError;
    public override string ToString() => $"{Line}:{Column}: {(IsError ? "error" : "warning")}: {Text}";
}
