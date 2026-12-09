/*
 * Copyright (c) 2010-2026 Haifeng Li. All rights reserved.
 *
 * SMILE is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * SMILE is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with SMILE. If not, see <https://www.gnu.org/licenses/>.
 */
package smile.math;

/** Trimmed copy of upstream smile.math.MathEx: only the members used by the hypothesis-test sources in this tree. */
public class MathEx {
    private MathEx() {}

    /**
     * Returns x * x.
     * @param x a real number.
     * @return the square of x.
     */
    public static double pow2(double x) {
        return x * x;
    }

    /** Exact factorial values for n = 0..20. */
    private static final double[] FACTORIALS = {
        1, 1, 2, 6, 24, 120, 720, 5040, 40320, 362880, 3628800,
        39916800, 479001600, 6227020800.0, 87178291200.0, 1307674368000.0,
        20922789888000.0, 355687428096000.0, 6402373705728000.0,
        121645100408832000.0, 2432902008176640000.0
    };

    /**
     * The factorial of n.
     *
     * @param n a non-negative integer.
     * @return the factorial returned as double but is, numerically, an integer.
     * Exact for {@code n <= 20}. Returns {@link Double#POSITIVE_INFINITY}
     * for {@code n > 170} (where the result exceeds {@code Double.MAX_VALUE}).
     */
    public static double factorial(int n) {
        if (n < 0) {
            throw new IllegalArgumentException("n has to be non-negative.");
        }
        if (n < FACTORIALS.length) {
            return FACTORIALS[n];
        }
        if (n > 170) {
            return Double.POSITIVE_INFINITY;
        }

        double f = FACTORIALS[FACTORIALS.length - 1];
        for (int i = FACTORIALS.length; i <= n; i++) {
            f *= i;
        }

        return f;
    }

    /**
     * The log of factorial of n.
     *
     * @param n a non-negative integer.
     * @return the log of factorial.
     */
    public static double lfactorial(int n) {
        if (n < 0) {
            throw new IllegalArgumentException(String.format("n has to be non-negative: %d", n));
        }
        if (n < FACTORIALS.length) {
            return Math.log(FACTORIALS[n]);
        }

        double f = Math.log(FACTORIALS[FACTORIALS.length - 1]);
        for (int i = FACTORIALS.length; i <= n; i++) {
            f += Math.log(i);
        }

        return f;
    }

}
