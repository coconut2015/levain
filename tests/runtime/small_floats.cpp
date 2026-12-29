// float16 and bfloat16 have to give the exact result, rounded once. This compares them with a
// calculation in whole numbers, and with _Float16 where the C++ compiler has it.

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

    /** value * 2^exponent, rounded to the nearest number with so many digits. It is a normal one.
     */
    double
    nearest (Whole value, int exponent, int digits, bool isMore = false)
    {
        bool isNegative = value < 0;
        Whole size = isNegative ? -value : value;
        int shift = 0;
        while ((size >> shift) >> digits != 0)
        {
            ++shift;
        }
        Whole kept = size >> shift;
        Whole rest = size - (kept << shift);
        Whole half = shift == 0 ? 0 : Whole (1) << (shift - 1);
        if (shift != 0 && (rest > half || (rest == half && (isMore || (kept & 1) != 0))))
        {
            ++kept;
        }
        double result = std::ldexp (double (kept), shift + exponent);
        return isNegative ? -result : result;
    }

    template <class Small>
    void
    checkAll (int fraction, int lowest)
    {
        int digits = fraction + 1;
        // each number is itself again, and what is between two goes to the nearest
        for (unsigned bits = 0; bits < 0x7fff; ++bits)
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
        auto pick = [&] (int range, Whole& whole)
        {
            int size = int (random () % (1u << digits));
            int exponent = int (random () % unsigned (range));
            whole = (random () & 1) != 0 ? -(Whole (size) << exponent) : Whole (size) << exponent;
            return Small (std::ldexp (double (whole), -8));
        };
        auto isExact = [&] (const char* what, Small result, Whole value, int exponent, Small a,
                            Small b, Small c)
        {
            double wanted = nearest (value, exponent, digits);
            double most = std::ldexp (2.0, -lowest + 1) / 2;
            bool isNormal =
                std::fabs (wanted) >= std::ldexp (1.0, lowest) && std::fabs (wanted) < most;
            if (isNormal)
            {
                expect (double (result) == wanted, what, double (a), double (b), double (c));
            }
        };
        for (int i = 0; i < 3000000; ++i)
        {
            Whole wholeA, wholeB, wholeC;
            Small a = pick (i % 2 == 0 ? 4 : 12, wholeA);
            Small b = pick (i % 2 == 0 ? 4 : 12, wholeB);
            Small c = pick (i % 2 == 0 ? 6 : 12, wholeC);
            isExact ("+", a + b, wholeA + wholeB, -8, a, b, c);
            isExact ("-", a - b, wholeA - wholeB, -8, a, b, c);
            isExact ("*", a * b, wholeA * wholeB, -16, a, b, c);
            isExact ("multiplyAdd", multiplyAdd (a, b, c), wholeA * wholeB + (wholeC << 8), -16, a,
                     b, c);
            if (wholeB != 0)
            {
                // 40 more digits than needed, and one that tells if there is a rest
                Whole left = wholeA << 60;
                Whole result = left / wholeB * 2;
                result += left % wholeB == 0 ? 0 : (wholeA < 0) == (wholeB < 0) ? 1 : -1;
                isExact ("/", a / b, result, -61, a, b, c);
            }
            // a sum where the smaller part is far below what a 'double' keeps
            if (fraction == 7)
            {
                Small tiny (std::ldexp (double (c), -90));
                double product = double (a) * double (b);
                double wanted = nearest (wholeA * wholeB, -16, digits);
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
            isExact ("int64", Small (large), Whole (large), 0, a, b, c);
            std::uint64_t positive = random () >> (random () % 63);
            isExact ("uint64", Small (positive), Whole (positive), 0, a, b, c);
        }
        // numbers that are the middle of two, but for the last bit
        for (int i = digits + 1; i < 64; ++i)
        {
            for (std::uint64_t more : {0, 1})
            {
                std::uint64_t value = ((std::uint64_t (1) << digits) + 1) << (i - digits - 1);
                value += i > digits + 1 ? more : 0;
                isExact ("the middle as uint64", Small (value), Whole (value), 0, Small (0),
                         Small (0), Small (0));
            }
        }
    }

#ifdef __FLT16_MANT_DIG__
    void
    checkProcessor ()
    {
        std::mt19937_64 random (2);
        auto isSame = [] (lv::Float16 result, _Float16 wanted)
        {
            return double (result) == double (wanted) || (wanted != wanted && result != result);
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
#ifdef __FLT16_MANT_DIG__
    checkProcessor ();
#endif
    std::printf ("%d mistakes\n", s_mistakes);
    return s_mistakes == 0 ? 0 : 1;
}
