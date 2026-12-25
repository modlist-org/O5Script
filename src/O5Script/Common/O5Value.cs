using System;
using System.Globalization;

namespace O5Script.Common;

/// <summary>A value on its way into or out of a script.</summary>
public readonly struct O5Value : IEquatable<O5Value> {
    private readonly long _bits;
    private readonly string? _str;
    public O5Type Type { get; }

    public O5Value(double num) { _bits = BitConverter.DoubleToInt64Bits(num); _str = null; Type = O5Type.Num; }
    public O5Value(long value) { _bits = value; _str = null; Type = O5Type.Int; }
    public O5Value(int value) : this((long)value) { }
    public O5Value(bool value) { _bits = value ? 1 : 0; _str = null; Type = O5Type.Bool; }
    public O5Value(string? str) { _bits = 0; _str = str ?? string.Empty; Type = O5Type.Str; }

    public static implicit operator O5Value(double num) => new(num);
    public static implicit operator O5Value(long value) => new(value);
    public static implicit operator O5Value(int value) => new(value);
    public static implicit operator O5Value(bool value) => new(value);
    public static implicit operator O5Value(string? str) => new(str);

    /// <summary>As a number; 0 for text and nothing.</summary>
    public double Num => Type == O5Type.Num ? BitConverter.Int64BitsToDouble(_bits) : _bits;
    /// <summary>As a whole number; a fraction is cut off.</summary>
    public long Int => Type == O5Type.Num ? (long)BitConverter.Int64BitsToDouble(_bits) : _bits;
    /// <summary>False for 0, NaN, an empty text and nothing.</summary>
    public bool Bool => Type switch {
        O5Type.Num => Num != 0.0 && !double.IsNaN(Num),
        O5Type.Str => _str!.Length > 0,
        _ => _bits != 0
    };
    /// <summary>The text, or null for every other type; <see cref="ToString"/> shows any value.</summary>
    public string? Str => _str;

    public bool Equals(O5Value other) => Type == other.Type && _str == other._str
        && (Type == O5Type.Num ? Num.Equals(other.Num) : _bits == other._bits);
    public override bool Equals(object? obj) => obj is O5Value other && Equals(other);
    public override int GetHashCode() => (Type == O5Type.Num ? Num.GetHashCode() : _bits.GetHashCode()) ^ (_str?.GetHashCode() ?? 0) ^ (int)Type;
    public static bool operator ==(O5Value left, O5Value right) => left.Equals(right);
    public static bool operator !=(O5Value left, O5Value right) => !left.Equals(right);

    public override string ToString() => Type switch {
        O5Type.Num => Num.ToString(CultureInfo.InvariantCulture),
        O5Type.Int => _bits.ToString(CultureInfo.InvariantCulture),
        O5Type.Bool => _bits != 0 ? "true" : "false",
        O5Type.Str => _str!,
        _ => string.Empty
    };
}
