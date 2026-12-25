using System.Collections.Generic;

namespace O5Script.Common;

/// <summary>`ext Name: num;` in a script: a value that the host sets.</summary>
public sealed class O5Input {
    /// <summary>As the script spells it.</summary>
    public string Name { get; }
    /// <summary>What it takes.</summary>
    public O5Type Type { get; }

    internal O5Input(string name, O5Type type) {
        Name = name;
        Type = type;
    }
}

/// <summary>A `pub fun` that the host can call, or an `ext fun` that it provides.</summary>
public sealed class O5Function {
    // Reading an array is far cheaper than asking an interface.
    internal readonly O5Type[] Types;
    /// <summary>Empty for the main program.</summary>
    public string Name { get; }
    /// <summary>What it returns.</summary>
    public O5Type Result { get; }
    /// <summary>What it takes, in order.</summary>
    public IReadOnlyList<O5Type> Parameters => Types;

    internal O5Function(string name, O5Type result, O5Type[] parameters) {
        Name = name;
        Result = result;
        Types = parameters;
    }
}

/// <summary>An error or a warning about a source. Lines and columns count from 1; 0 means unknown.</summary>
public sealed class O5Note {
    /// <summary>What is wrong, without the place.</summary>
    public string Text { get; }
    /// <summary>The line in the source.</summary>
    public int Line { get; }
    /// <summary>The column in that line.</summary>
    public int Column { get; }
    /// <summary>False for a warning.</summary>
    public bool IsError { get; }

    internal O5Note(string text, int line, int column, bool isError) {
        Text = text;
        Line = line;
        Column = column;
        IsError = isError;
    }
    /// <summary>The place, if it is known, and the text.</summary>
    public override string ToString() => $"{(Line == 0 ? "" : $"{Line}:{Column}: ")}{(IsError ? "error" : "warning")}: {Text}";
}
