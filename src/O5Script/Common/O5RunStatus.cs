namespace O5Script.Common;

/// <summary>How a call ended. Mirrors o5s_status in include/o5script.h.</summary>
public enum O5RunStatus {
    /// <summary>It came to its end.</summary>
    Ok = 0,
    /// <summary>The script failed: an index out of range, a panic, no memory left, ...</summary>
    Failed = 1,
    /// <summary>It was stopped at the limit, see <see cref="O5ScriptProgram.SetLimit"/>.</summary>
    TooLong = 2,
    /// <summary>The program is disposed or already running, or there is no such function.</summary>
    Invalid = 3
}
