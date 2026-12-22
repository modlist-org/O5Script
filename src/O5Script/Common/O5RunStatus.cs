namespace O5Script.Common;

/// <summary>Outcome of a run. Negative values mirror errorCode in native/src/root.zig.</summary>
public enum O5RunStatus {
    Ok = 0,
    /// <summary>The program is disposed or the tag does not exist.</summary>
    Invalid = -1,
    StackOverflow = -2,
    StackUnderflow = -3,
    /// <summary>The script ran more than 1,000,000 instructions.</summary>
    StepLimitExceeded = -4,
    InvalidType = -5,
    OutOfBounds = -6,
    /// <summary>A string, or the undrained debug output, exceeded 256 bytes.</summary>
    StringTooLong = -7,
    InputEmpty = -8,
    AssertionFailed = -9,
    /// <summary>One run built more than 64 KB of strings.</summary>
    OutOfStringMemory = -10
}
