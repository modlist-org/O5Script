using System;
using System.Globalization;

namespace O5Script.Common;

/// <summary>A value on its way into or out of a script. `default` is nothing: what a function without a result gives.</summary>
public readonly struct O5Value : IEquatable<O5Value> {
    private readonly long _bits;
    private readonly string? _str;
    /// <summary>What it is.</summary>
    public O5Type Type { get; }

    /// <summary>An `f64`.</summary>
    public O5Value(double num) { _bits = BitConverter.DoubleToInt64Bits(num); _str = null; Type = O5Type.Num; }
    /// <summary>An `i64`.</summary>
    public O5Value(long value) { _bits = value; _str = null; Type = O5Type.Int; }
    /// <summary>An `i64`.</summary>
    public O5Value(int value) : this((long)value) { }
    /// <summary>A `bool`.</summary>
    public O5Value(bool value) { _bits = value ? 1 : 0; _str = null; Type = O5Type.Bool; }
    /// <summary>A `str`. Null is the empty text.</summary>
    public O5Value(string? str) { _bits = 0; _str = str ?? string.Empty; Type = O5Type.Str; }

    /// <summary>An `f64`.</summary>
    public static implicit operator O5Value(double num) => new(num);
    /// <summary>An `i64`.</summary>
    public static implicit operator O5Value(long value) => new(value);
    /// <summary>An `i64`.</summary>
    public static implicit operator O5Value(int value) => new(value);
    /// <summary>A `bool`.</summary>
    public static implicit operator O5Value(bool value) => new(value);
    /// <summary>A `str`. Null is the empty text.</summary>
    public static implicit operator O5Value(string? str) => new(str);

    /// <summary>As a number; 0 for text and nothing.</summary>
    public double Num => Type == O5Type.Num ? BitConverter.Int64BitsToDouble(_bits) : _bits;
    /// <summary>As a whole number; a fraction is cut off. 0 for text and nothing. Only good for an `f64` that fits a <see cref="long"/>.</summary>
    public long Int => Type == O5Type.Num ? (long)BitConverter.Int64BitsToDouble(_bits) : _bits;
    /// <summary>False for 0, NaN, an empty text and nothing.</summary>
    public bool Bool => Type switch {
        O5Type.Num => Num != 0.0 && !double.IsNaN(Num),
        O5Type.Str => _str!.Length > 0,
        _ => _bits != 0
    };
    /// <summary>The text, or null for every other type; <see cref="ToString"/> shows any value.</summary>
    public string? Str => _str;

    /// <summary>The same type and value. Unlike in a script, NaN equals itself.</summary>
    public bool Equals(O5Value other) => Type == other.Type && _str == other._str
        && (Type == O5Type.Num ? Num.Equals(other.Num) : _bits == other._bits);
    /// <inheritdoc/>
    public override bool Equals(object? obj) => obj is O5Value other && Equals(other);
    /// <inheritdoc/>
    public override int GetHashCode() => (Type == O5Type.Num ? Num.GetHashCode() : _bits.GetHashCode()) ^ (_str?.GetHashCode() ?? 0) ^ (int)Type;
    /// <summary>See <see cref="Equals(O5Value)"/>.</summary>
    public static bool operator ==(O5Value left, O5Value right) => left.Equals(right);
    /// <summary>See <see cref="Equals(O5Value)"/>.</summary>
    public static bool operator !=(O5Value left, O5Value right) => !left.Equals(right);

    /// <summary>Any value as text, the same in every culture. Nothing is an empty text.</summary>
    public override string ToString() => Type switch {
        O5Type.Num => Num.ToString(CultureInfo.InvariantCulture),
        O5Type.Int => _bits.ToString(CultureInfo.InvariantCulture),
        O5Type.Bool => _bits != 0 ? "true" : "false",
        O5Type.Str => _str!,
        _ => string.Empty
    };
}
