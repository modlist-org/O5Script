namespace O5Script.Common;

/// <summary>What a host tag or a script tag is known to hold before it runs. Mirrors StaticType in native/src/types.zig.</summary>
public enum O5StaticType : byte {
    Num = 0,
    Str = 1,
    /// <summary>A number or a string, decided per run.</summary>
    Dynamic = 2
}
