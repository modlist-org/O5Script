namespace O5Script.Common;

/// <summary>What a script gives and takes. Mirrors o5s_type in include/o5script.h.</summary>
public enum O5Type {
    /// <summary>Nothing: the result of a function without one.</summary>
    None = 0,
    /// <summary>`int`: a <see cref="long"/>.</summary>
    Int = 1,
    /// <summary>`num`: a <see cref="double"/>.</summary>
    Num = 2,
    /// <summary>`bool`.</summary>
    Bool = 3,
    /// <summary>`str`: UTF-8 in the script. Half of a surrogate pair becomes U+FFFD on the way.</summary>
    Str = 4
}
