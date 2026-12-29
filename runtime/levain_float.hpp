// The small floating point types of Levain. C++ has none of them everywhere: '_Float16' depends on
// the compiler and the processor. The compiler of Levain uses this header too, for literals.

#ifndef LEVAIN_FLOAT_HPP
#define LEVAIN_FLOAT_HPP

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>

namespace lv
{
    /**
     * A number of 16 bits, where FRACTION of them are the fraction. All results are as if they were
     * exact and then rounded once, to the nearest number, or to the even one of two.
     *
     * A 'double' has more than twice as many digits as these types. So '+', '-', '*' and '/' can
     * round to a 'double' first, without another result than from rounding once.
     */
    template <int FRACTION> class SmallFloat
    {
    public:
        SmallFloat () = default;

        explicit SmallFloat (float value)
            : SmallFloat (double (value))
        {
        }

        explicit SmallFloat (double value)
            : m_bits (round (value))
        {
        }

        template <class Int, class = std::enable_if_t<std::is_integral<Int>::value>>
        explicit SmallFloat (Int value)
            : SmallFloat (fromInteger (value))
        {
        }

        template <int OTHER, class = std::enable_if_t<OTHER != FRACTION>>
        explicit SmallFloat (SmallFloat<OTHER> value)
            : SmallFloat (double (value))
        {
        }

        static constexpr SmallFloat
        ofBits (std::uint16_t bits)
        {
            SmallFloat result{};
            result.m_bits = bits;
            return result;
        }

        std::uint16_t
        getBits () const
        {
            return m_bits;
        }

        bool
        isInfinite () const
        {
            return (m_bits & 0x7fff) == INFINITE;
        }

        // every number of these types is also a 'float'
        explicit
        operator float () const
        {
            std::uint32_t sign = std::uint32_t (m_bits & 0x8000) << 16;
            std::uint32_t rest = m_bits & 0x7fff;
            std::uint32_t bits = 0;
            if constexpr (EXPONENT == 8)
            {
                bits = rest << 16;
            }
            else if (rest >= INFINITE)
            {
                bits = 0x7f800000 | (rest - INFINITE) << (23 - FRACTION);
            }
            else if (rest < 1u << FRACTION)
            {
                // so small that it has fewer digits; a 'float' has all of them
                float value = float (rest) / float (1u << (FRACTION - LOWEST));
                std::memcpy (&bits, &value, sizeof (bits));
            }
            else
            {
                bits = (rest << (23 - FRACTION)) + (std::uint32_t (127 - 1 + LOWEST) << 23);
            }
            bits |= sign;
            float result;
            std::memcpy (&result, &bits, sizeof (result));
            return result;
        }

        explicit
        operator double () const
        {
            return double (float (*this));
        }

        template <class Int, class = std::enable_if_t<std::is_integral<Int>::value>, class = void>
        explicit
        operator Int () const
        {
            return static_cast<Int> (float (*this));
        }

        friend SmallFloat
        operator+ (SmallFloat left, SmallFloat right)
        {
            return SmallFloat (double (left) + double (right));
        }

        friend SmallFloat
        operator- (SmallFloat left, SmallFloat right)
        {
            return SmallFloat (double (left) - double (right));
        }

        friend SmallFloat
        operator* (SmallFloat left, SmallFloat right)
        {
            return SmallFloat (double (left) * double (right));
        }

        friend SmallFloat
        operator/ (SmallFloat left, SmallFloat right)
        {
            return SmallFloat (double (left) / double (right));
        }

        SmallFloat
        operator- () const
        {
            return ofBits (m_bits ^ 0x8000);
        }

        friend bool
        operator== (SmallFloat left, SmallFloat right)
        {
            return float (left) == float (right);
        }

        friend bool
        operator!= (SmallFloat left, SmallFloat right)
        {
            return float (left) != float (right);
        }

        friend bool
        operator< (SmallFloat left, SmallFloat right)
        {
            return float (left) < float (right);
        }

        friend bool
        operator<= (SmallFloat left, SmallFloat right)
        {
            return float (left) <= float (right);
        }

        friend bool
        operator> (SmallFloat left, SmallFloat right)
        {
            return float (left) > float (right);
        }

        friend bool
        operator>= (SmallFloat left, SmallFloat right)
        {
            return float (left) >= float (right);
        }

        /**
         * A 'double' for a number that is not one itself. 'lost' is what rounding took away. If it
         * is not 0, the last bit is set, so that the next rounding knows that there was more.
         */
        static double
        makeOdd (double value, double lost)
        {
            std::uint64_t bits;
            std::memcpy (&bits, &value, sizeof (bits));
            if (!std::isfinite (value) || value == 0 || !(lost < 0 || lost > 0) || (bits & 1) != 0)
            {
                return value;
            }
            bits = (lost > 0) == (value > 0) ? bits + 1 : bits - 1;
            std::memcpy (&value, &bits, sizeof (value));
            return value;
        }

    private:
        static constexpr int EXPONENT = 15 - FRACTION;
        static constexpr int LOWEST = 2 - (1 << (EXPONENT - 1)); // the exponent of the first number
                                                                 // that has all digits
        static constexpr std::uint16_t INFINITE = ((1 << EXPONENT) - 1) << FRACTION;

        std::uint16_t m_bits;

        static std::uint16_t
        round (double value)
        {
            std::uint64_t bits;
            std::memcpy (&bits, &value, sizeof (bits));
            std::uint16_t sign = std::uint16_t (bits >> 48 & 0x8000);
            int exponent = int (bits >> 52 & 0x7ff) - 1023;
            std::uint64_t digits = bits & ((std::uint64_t (1) << 52) - 1);
            if (exponent == 1024)
            {
                return sign | INFINITE | (digits != 0 ? 1 << (FRACTION - 1) : 0);
            }
            if (exponent > 1 - LOWEST)
            {
                return sign | INFINITE;
            }
            digits |= std::uint64_t (1) << 52;
            int above = exponent > LOWEST ? exponent - LOWEST : 0;
            int shift = 52 - FRACTION + (exponent < LOWEST ? LOWEST - exponent : 0);
            if (shift > 53)
            {
                return sign; // less than half of the smallest number
            }
            std::uint64_t half = std::uint64_t (1) << (shift - 1);
            std::uint64_t rest = digits & (2 * half - 1);
            std::uint64_t kept = digits >> shift;
            kept += rest > half || (rest == half && (kept & 1) != 0);
            // the first digit is not stored, so it adds 1 to the exponent, as a carry does
            return std::uint16_t (sign | ((std::uint64_t (above) << FRACTION) + kept));
        }

        /** Large integers have more digits than a 'double'. */
        template <class Int>
        static double
        fromInteger (Int value)
        {
            if constexpr (sizeof (Int) < 8)
            {
                return double (value);
            }
            else
            {
                bool isNegative = value < Int (0);
                std::uint64_t size = isNegative ? 0 - std::uint64_t (value) : std::uint64_t (value);
                if (size >> 53 != 0)
                {
                    size = (size >> 11 | ((size & 0x7ff) != 0)) << 11;
                }
                return isNegative ? -double (size) : double (size);
            }
        }
    };

    using Float16 = SmallFloat<10>;
    using BFloat16 = SmallFloat<7>;

    /** a * b + c, rounded once. */
    template <int FRACTION>
    SmallFloat<FRACTION>
    multiplyAdd (SmallFloat<FRACTION> a, SmallFloat<FRACTION> b, SmallFloat<FRACTION> c)
    {
        double product = double (a) * double (b); // exact
        double added = double (c);
        double sum = product + added;
        double part = sum - product;
        double lost = (product - (sum - part)) + (added - part);
        return SmallFloat<FRACTION> (SmallFloat<FRACTION>::makeOdd (sum, lost));
    }

    inline float
    multiplyAdd (float a, float b, float c)
    {
        return std::fma (a, b, c);
    }

    inline double
    multiplyAdd (double a, double b, double c)
    {
        return std::fma (a, b, c);
    }

    template <class T> struct IsFloat : std::is_floating_point<T>
    {
    };

    template <int FRACTION> struct IsFloat<SmallFloat<FRACTION>> : std::true_type
    {
    };
}

#endif
