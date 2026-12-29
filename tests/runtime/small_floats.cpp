// float16 and bfloat16 have to give the exact result, rounded once. This compares them with a
// calculation in whole numbers, and with _Float16 where the C++ compiler has it.

#include <algorithm>
#include <cstdio>
#include <levain_float.hpp>
#include <random>

namespace
{
    typedef __int128 Whole;

    int s_mistakes = 0;

    void
    expect (bool holds, const char* what, double a, double b, double c)
    {
        if (!holds && ++s_mistakes < 20)
        {
            std::printf ("wrong: %s for %a %a %a\n", what, a, b, c);
        }
    }

    /**
     * The bits of value * 2^exponent, rounded to the nearest number of a type. 'lowest' is the
     * exponent of the first number that has all digits; below it, the steps do not get smaller.
     */
    unsigned
    nearest (Whole value, int exponent, int fraction, int lowest, bool isNegative)
    {
        Whole size = value < 0 ? -value : value;
        int top = 0; // the place of the first digit
        while (size >> top > 1)
        {
            ++top;
        }
        // the distance between two numbers of the type is 2 to the power of this
        int step = std::max (top + exponent, lowest) - fraction;
        int shift = step - exponent;
        if (size == 0 || shift > top + 1)
        {
            return isNegative ? 0x8000 : 0; // less than half of the smallest number
        }
        Whole kept = shift > 0 ? size >> shift : size << -shift;
        if (shift > 0)
        {
            Whole rest = size - (kept << shift);
            Whole half = Whole (1) << (shift - 1);
            kept += rest > half || (rest == half && (kept & 1) != 0) ? 1 : 0;
        }
        unsigned infinite = 0x7fffu >> fraction << fraction;
        // the first digit is not stored, so it adds 1 to the exponent
        unsigned bits = (unsigned (step - lowest + fraction) << fraction) + unsigned (kept);
        return std::min (bits, infinite) | (isNegative ? 0x8000 : 0);
    }

    template <class Small>
    void
    checkAll (int fraction, int lowest)
    {
        int digits = fraction + 1;
        // each number is itself again, and what is between two goes to the nearest
        for (unsigned bits = 0; bits <= 0x7fff; ++bits)
        {
            Small small = Small::ofBits (std::uint16_t (bits));
            double value = double (small);
            if (value != value)
            {
                Small same (value);
                expect (double (same) != double (same), "nan", value, 0, 0);
                continue;
            }
            expect (Small (value).getBits () == bits, "the same number", value, 0, 0);
            expect (Small (-value).getBits () == (bits | 0x8000), "the negative", value, 0, 0);
            Small next = Small::ofBits (std::uint16_t (bits + 1));
            if (small.isInfinite () || next.isInfinite ())
            {
                continue;
            }
            double middle = (value + double (next)) / 2;
            unsigned even = (bits & 1) == 0 ? bits : bits + 1;
            expect (Small (middle).getBits () == even, "the middle", middle, 0, 0);
            expect (Small (std::nextafter (middle, 0.0)).getBits () == bits, "below", middle, 0, 0);
            expect (Small (std::nextafter (middle, 1e300)).getBits () == bits + 1, "above", middle,
                    0, 0);
        }
        double most =
            double (Small::ofBits (std::uint16_t (((1 << (15 - fraction)) - 1) << fraction) - 1));
        double end = most + std::ldexp (1.0, -lowest + 1 - fraction) / 2;
        expect (Small (end).isInfinite (), "too large", end, 0, 0);
        expect (double (Small (std::nextafter (end, 0.0))) == most, "the largest", end, 0, 0);

        std::mt19937_64 random (1);
        int range = 12;
        int scale = 0;
        auto pick = [&] (Whole& whole, int exponent)
        {
            whole = Whole (random () % (1u << (fraction + 1))) << (random () % unsigned (range));
            whole = (random () & 1) != 0 ? -whole : whole;
            return Small (std::ldexp (double (whole), exponent));
        };
        auto isExact = [&] (const char* what, Small result, Whole value, int exponent,
                            bool isNegative, Small a, Small b, Small c)
        {
            unsigned wanted = nearest (value, exponent, fraction, lowest, isNegative);
            expect (result.getBits () == wanted, what, double (a), double (b), double (c));
        };
        // from the smallest numbers, which have fewer digits, to those that are too large
        const int scales[] = {lowest - fraction, (lowest - fraction) / 2, -8, -lowest - 10};
        for (int i = 0; i < 3000000; ++i)
        {
            range = i % 2 == 0 ? 4 : 11;
            scale = scales[i / 2 % 4];
            Whole wholeA, wholeB, wholeC, wholeD;
            Small a = pick (wholeA, scale);
            Small b = pick (wholeB, scale);
            Small c = pick (wholeC, scale);
            int other = fraction == 7 && i % 3 == 0 ? -30 : -8;
            Small d = pick (wholeD, other);
            if (a.isInfinite () || b.isInfinite () || c.isInfinite ())
            {
                continue;
            }
            isExact ("+", a + b, wholeA + wholeB, scale, wholeA + wholeB < 0, a, b, c);
            isExact ("-", a - b, wholeA - wholeB, scale, wholeA - wholeB < 0, a, b, c);
            bool isNegative = std::signbit (double (a)) != std::signbit (double (b));
            isExact ("*", a * b, wholeA * wholeB, 2 * scale, isNegative, a, b, c);
            isExact ("*", a * d, wholeA * wholeD, scale + other,
                     std::signbit (double (a)) != std::signbit (double (d)), a, d, c);
            if (scale > -80 && scale < 80)
            {
                Whole sum = scale < 0 ? wholeA * wholeB + wholeC * (Whole (1) << -scale)
                                      : wholeA * wholeB * (Whole (1) << scale) + wholeC;
                isExact ("multiplyAdd", multiplyAdd (a, b, c), sum, scale < 0 ? 2 * scale : scale,
                         sum < 0, a, b, c);
            }
            if (wholeD != 0)
            {
                // many more digits than needed, and one that tells if there is a rest
                Whole left = wholeA * (Whole (1) << 60);
                Whole result = left / wholeD * 2;
                bool isOther = (wholeA < 0) != (wholeD < 0);
                result += left % wholeD == 0 ? 0 : isOther ? -1 : 1;
                isExact ("/", a / d, result, scale - other - 61,
                         std::signbit (double (a)) != std::signbit (double (d)), a, d, c);
            }
            // a sum where the smaller part is far below what a 'double' keeps
            if (fraction == 7 && scale == -8)
            {
                Small tiny (std::ldexp (double (c), -90));
                double product = double (a) * double (b);
                double wanted = double (Small (product));
                double rest = product - wanted;
                double step = std::fabs (wanted) * std::ldexp (1.0, -digits);
                Small sum = multiplyAdd (a, b, tiny);
                if (double (sum) != wanted && double (tiny) != 0 && rest == 0 && product != 0)
                {
                    expect (false, "a tiny part", double (a), double (b), double (tiny));
                }
                if (double (tiny) != 0 && rest != 0)
                {
                    // from the middle, it goes to the side of the tiny part
                    double up = double (Small (product + step / 8));
                    double down = double (Small (product - step / 8));
                    if (up != down)
                    {
                        double side = double (tiny) > 0 ? up : down;
                        bool isMiddle = product - down == up - product;
                        expect (!isMiddle || double (sum) == side, "the middle and a tiny part",
                                double (a), double (b), double (tiny));
                    }
                }
            }
            std::int64_t large = std::int64_t (random ()) >> (random () % 63);
            isExact ("int64", Small (large), Whole (large), 0, large < 0, a, b, c);
            std::uint64_t positive = random () >> (random () % 63);
            isExact ("uint64", Small (positive), Whole (positive), 0, false, a, b, c);
        }
        Small zero (0.0);
        expect (std::signbit (double (-zero + -zero)), "-0 + -0", 0, 0, 0);
        expect (!std::signbit (double (zero - zero)), "0 - 0", 0, 0, 0);
        expect (std::signbit (double (multiplyAdd (-zero, Small (1), -zero))), "-0 * 1 + -0", 0, 0,
                0);
        // numbers that are the middle of two, but for the last bit
        for (int i = digits + 1; i <= 64; ++i)
        {
            for (std::uint64_t more : {0, 1})
            {
                std::uint64_t value = ((std::uint64_t (1) << digits) + 1) << (i - digits - 1);
                value += i > digits + 1 ? more : 0;
                isExact ("the middle as uint64", Small (value), Whole (value), 0, false, Small (0),
                         Small (0), Small (0));
                if (i < 64)
                {
                    std::int64_t negative = -std::int64_t (value);
                    isExact ("the middle as int64", Small (negative), Whole (negative), 0, true,
                             Small (0), Small (0), Small (0));
                }
            }
        }
    }

    /** Every number of one type as the other one, and what is near the largest bfloat16. */
    void
    checkBoth ()
    {
        for (unsigned bits = 0; bits <= 0xffff; ++bits)
        {
            lv::Float16 a = lv::Float16::ofBits (std::uint16_t (bits));
            lv::BFloat16 b = lv::BFloat16::ofBits (std::uint16_t (bits));
            double first = double (a);
            double second = double (b);
            bool isNan = first != first;
            expect (isNan || lv::BFloat16 (a).getBits () == lv::BFloat16 (first).getBits (),
                    "float16 as bfloat16", first, 0, 0);
            expect (isNan || lv::Float16 (float (a)).getBits () == bits, "from float32", first, 0,
                    0);
            if (!isNan)
            {
                // a float16 is a whole number of steps of 2^-24
                Whole whole = a.isInfinite () ? 0 : Whole (std::ldexp (first, 24));
                expect (a.isInfinite () || lv::BFloat16 (a).getBits () ==
                                               nearest (whole, -24, 7, -126, std::signbit (first)),
                        "float16 as bfloat16, exactly", first, 0, 0);
            }
            isNan = second != second;
            expect (isNan || lv::Float16 (b).getBits () == lv::Float16 (second).getBits (),
                    "bfloat16 as float16", second, 0, 0);
        }
        lv::BFloat16 a (std::ldexp (73.0, 60));
        lv::BFloat16 b (std::ldexp (7.0, 59)); // a * b is the middle of the largest and 2^128
        lv::BFloat16 tiny = lv::BFloat16::ofBits (1);
        lv::BFloat16 most = lv::BFloat16::ofBits (0x7f7f);
        expect (multiplyAdd (a, b, -tiny).getBits () == 0x7f7f, "below the end", 0, 0, 0);
        expect (multiplyAdd (a, b, tiny).getBits () == 0x7f80, "above the end", 0, 0, 0);
        expect (multiplyAdd (a, b, lv::BFloat16 (0)).getBits () == 0x7f80, "the end", 0, 0, 0);
        expect (multiplyAdd (most, lv::BFloat16 (2), -most).getBits () == 0x7f7f, "2 * most - most",
                0, 0, 0);
    }

#ifdef __FLT16_MANT_DIG__
    void
    checkProcessor ()
    {
        std::mt19937_64 random (2);
        auto isSame = [] (lv::Float16 result, _Float16 wanted)
        {
            return (double (result) == double (wanted) &&
                    std::signbit (double (result)) == std::signbit (double (wanted))) ||
                   (wanted != wanted && result != result);
        };
        for (int i = 0; i < 10000000; ++i)
        {
            std::uint64_t bits = random ();
            lv::Float16 a = lv::Float16::ofBits (std::uint16_t (bits));
            lv::Float16 b = lv::Float16::ofBits (std::uint16_t (bits >> 16));
            _Float16 x = _Float16 (float (a));
            _Float16 y = _Float16 (float (b));
            double first = double (a);
            double second = double (b);
            expect (isSame (a + b, x + y), "+ of _Float16", first, second, 0);
            expect (isSame (a - b, x - y), "- of _Float16", first, second, 0);
            expect (isSame (a * b, x * y), "* of _Float16", first, second, 0);
            expect (isSame (a / b, x / y), "/ of _Float16", first, second, 0);
            expect ((a < b) == (x < y) && (a == b) == (x == y), "comparing", first, second, 0);
        }
    }
#endif
}

int
main ()
{
    checkAll<lv::Float16> (10, -14);
    checkAll<lv::BFloat16> (7, -126);
    checkBoth ();
#ifdef __FLT16_MANT_DIG__
    checkProcessor ();
#endif
    std::printf ("%d mistakes\n", s_mistakes);
    return s_mistakes == 0 ? 0 : 1;
}
