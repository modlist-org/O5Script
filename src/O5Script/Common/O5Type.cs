namespace O5Script.Common;

/// <summary>What a script gives and takes. Mirrors o5s_type in include/o5script.h.</summary>
public enum O5Type {
    /// <summary>Nothing: the result of a function without one.</summary>
    None = 0,
    Int = 1,
    Num = 2,
    Bool = 3,
    Str = 4
}
