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
package smile.stat.hypothesis;

import java.util.Arrays;

import smile.math.MathEx;
import smile.math.special.Beta;
import smile.math.special.Erf;
import smile.sort.QuickSort;

/**
 * Correlation test. Correlation of two variables is a measure of the degree
 * to which they vary together. More accurately, correlation is the covariation
 * of standardized variables. In positive correlation, as one variable
 * increases, so also does the other. In negative correlation, as one variable
 * increases, the other variable decreases. Perfect positive correlation usually
 * is calculated as a value of 1 (or 100%). Perfect negative correlation usually
 * is calculated as a value of -1. A values of zero shows no correlation at all.
 * <p>
 * Three common types of correlation are Pearson, Spearman (for ranked data)
 * and Kendall (for uneven or multiple rankings).
 * <p>
 * To deal with measures of association between nominal variables, we can use Chi-square
 * test for independence. For any pair of nominal variables, the data can be
 * displayed as a contingency table, whose rows are labels by the values of one
 * nominal variable, whose columns are labels by the values of the other nominal
 * variable, and whose entries are non-negative integers giving the number of
 * observed events for each combination of row and column.
 *
 * @param method the type of correlation.
 * @param cor the correlation coefficient.
 * @param t the t-statistic.
 * @param df the degree of freedom. It is set to 0 in case of Kendall test
 *           as the test is non-parametric.
 * @param pvalue the two-sided p-value.
 * @author Haifeng Li
 */
public record CorTest(String method, double cor, double t, double df, double pvalue) {
    @Override
    public String toString() {
        return String.format("%s Correlation Test(cor = %.2f, t = %.4f, df = %.3f, p-value = %G)", method, cor, t, df, pvalue);
    }

    /**
     * Pearson correlation coefficient test.
     *
     * @param x the sample values.
     * @param y the sample values.
     * @return the test results.
     */
    public static CorTest pearson(double[] x, double[] y) {
        final double TINY = 1.0e-16;

        int n = x.length;
        double syy = 0.0, sxy = 0.0, sxx = 0.0, ay = 0.0, ax = 0.0;

        for (int j = 0; j < n; j++) {
            ax += x[j];
            ay += y[j];
        }

        ax /= n;
        ay /= n;

        for (int j = 0; j < n; j++) {
            double xt = x[j] - ax;
            double yt = y[j] - ay;
            sxx += xt * xt;
            syy += yt * yt;
            sxy += xt * yt;
        }

        double r = sxy / (Math.sqrt(sxx * syy) + TINY);
        int df = n - 2;
        double t = r * Math.sqrt(df / ((1.0 - r + TINY) * (1.0 + r + TINY)));
        double pvalue = Beta.regularizedIncompleteBetaFunction(0.5 * df, 0.5, df / (df + t * t));

        return new CorTest("Pearson", r, t, df, pvalue);
    }

    /**
     * Given a sorted array, replaces the elements by their rank, including
     * mid-ranking of ties, and returns the sum of f<sup>3</sup>-f, where
     * f is the number of elements in each tie.
     */
    private static double crank(double[] w) {
        int n = w.length;
        double s = 0.0;
        int j = 1;
        while (j < n) {
            if (w[j] != w[j - 1]) {
                w[j - 1] = j;
                ++j;
            } else {
                int jt = j + 1;
                while (jt <= n && w[jt - 1] == w[j - 1]) {
                    jt++;
                }

                double rank = 0.5 * (j + jt - 1);
                for (int ji = j; ji <= (jt - 1); ji++) {
                    w[ji - 1] = rank;
                }

                double t = jt - j;
                s += (t * t * t - t);
                j = jt;
            }
        }

        if (j == n) {
            w[n - 1] = n;
        }

        return s;
    }

    /**
     * Spearman rank correlation coefficient test. The Spearman Rank Correlation
     * Coefficient is a form of the Pearson coefficient with the data converted
     * to rankings (i.e. when variables are ordinal). It can be used when there
     * is non-parametric data and hence Pearson cannot be used.
     * <p>
     * The raw scores are converted to ranks and the differences between
     * the ranks of each observation on the two variables are calculated.
     * <p>
     * The p-value is calculated by approximation, which is good for {@code n > 10}.
     *
     * @param x the sample values.
     * @param y the sample values.
     * @return the test results.
     */
    public static CorTest spearman(double[] x, double[] y) {
        if (x.length != y.length) {
            throw new IllegalArgumentException("Input vectors have different size");
        }

        int n = x.length;
        double[] wksp1 = new double[n];
        double[] wksp2 = new double[n];
        for (int j = 0; j < n; j++) {
            wksp1[j] = x[j];
            wksp2[j] = y[j];
        }

        QuickSort.sort(wksp1, wksp2);
        double sf = crank(wksp1);
        QuickSort.sort(wksp2, wksp1);
        double sg = crank(wksp2);

        double d = 0.0;
        for (int j = 0; j < n; j++) {
            d += MathEx.pow2(wksp1[j] - wksp2[j]);
        }

        // for large n, n * n * n overflows int before widening. promote first.
        double en3n = (double) n * n * n - n;
        double fac = (1.0 - sf / en3n) * (1.0 - sg / en3n);
        double rs = (1.0 - (6.0 / en3n) * (d + (sf + sg) / 12.0)) / Math.sqrt(fac);
        fac = (rs + 1.0) * (1.0 - rs);

        double pvalue = 0.0;
        double t = rs * Math.sqrt((n - 2.0) / fac);
        int df = n - 2;
        if (fac > 0.0) {
            pvalue = Beta.regularizedIncompleteBetaFunction(0.5 * df, 0.5, df / (df + t * t));
        }

        return new CorTest("Spearman", rs, t, df, pvalue);
    }

    /**
     * Kendall rank correlation test with tie correction (Kendall's tau-b).
     * <p>
     * The coefficient keeps the original tau-b definition:
     * {@code tau = S / sqrt(N_x * N_y)}, where {@code S = C - D} is the number
     * of concordant minus discordant pairs (pairs tied in either variable
     * contribute to neither), {@code N} is the total number of unordered
     * pairs, {@code T_x}/{@code T_y} are the numbers of pairs tied in x/y,
     * and {@code N_x = N - T_x}, {@code N_y = N - T_y}. The pair counts are
     * computed in {@code O(n log n)} time by sorting the observations by x and
     * counting the y order with a Fenwick tree.
     * <p>
     * Missing values (NaN) are handled by pairwise complete-case deletion:
     * every row for which either value is NaN is excluded before the test,
     * which gives exactly the same result as deleting those rows beforehand.
     * <p>
     * Under the null hypothesis of independence, the p-value uses the normal
     * approximation with the permutation variance of S corrected for the tie
     * structures of both margins (Kendall's variance formula). The previous
     * approximation paired the no-tie variance of tau-a with the tau-b
     * denominator that shrinks when ties are present; for heavily tied
     * ordinal data this inflated |z| and made the test anti-conservative
     * (far more than the nominal 5%/1% of independent pairs were flagged).
     * If fewer than two complete observations are available, or either column
     * is constant so that tau-b is undefined, the returned record carries
     * NaN values instead of a seemingly valid coefficient and p-value.
     *
     * @param x the sample values. NaN entries are treated as missing.
     * @param y the sample values. NaN entries are treated as missing.
     * @return the test results; the {@code t} field holds the normal z statistic.
     */
    public static CorTest kendall(double[] x, double[] y) {
        if (x.length != y.length) {
            throw new IllegalArgumentException("Input vectors have different size");
        }

        // Pairwise deletion of missing observations: a row participates only
        // when both columns carry an observed (non-NaN) value.
        int n = 0;
        for (int i = 0; i < x.length; i++) {
            if (!Double.isNaN(x[i]) && !Double.isNaN(y[i])) {
                ++n;
            }
        }
        if (n < 2) {
            return invalidKendallResult();
        }

        double[] xv = new double[n];
        double[] yv = new double[n];
        int k = 0;
        for (int i = 0; i < x.length; i++) {
            if (!Double.isNaN(x[i]) && !Double.isNaN(y[i])) {
                xv[k] = x[i];
                yv[k] = y[i];
                ++k;
            }
        }

        // Order observations by x so that every equal-x block is contiguous.
        sortPairsByFirst(xv, yv);

        // Tie-margin statistics for the null variance. xv is already sorted;
        // sort a copy of y for its run lengths and for value compression.
        long[] tx = tieMarginSums(xv);
        double[] ys = yv.clone();
        Arrays.sort(ys);
        long[] ty = tieMarginSums(ys);

        long totalPairs = (long) n * (n - 1) / 2;
        long nx = totalPairs - tx[0]; // number of pairs with x unequal
        long ny = totalPairs - ty[0]; // number of pairs with y unequal
        if (nx == 0 || ny == 0) {
            // A column is constant among the complete observations: the
            // tau-b denominator is zero and the coefficient is undefined.
            return invalidKendallResult();
        }

        // Compress the distinct y values for the Fenwick tree.
        int distinct = 1;
        for (int i = 1; i < n; i++) {
            if (ys[i] != ys[i - 1]) {
                ++distinct;
            }
        }
        double[] uy = new double[distinct];
        uy[0] = ys[0];
        int u = 1;
        for (int i = 1; i < n; i++) {
            if (ys[i] != ys[i - 1]) {
                uy[u++] = ys[i];
            }
        }

        // Scan equal-x blocks. All earlier blocks have strictly smaller x.
        // A Fenwick tree of prior y values counts, for each current y, the
        // prior values that are smaller (concordant) or larger (discordant);
        // equal y values are ties and contribute to neither.
        int[] bit = new int[distinct + 1];
        long s = 0;
        int i = 0;
        while (i < n) {
            int j = i + 1;
            double xi = xv[i];
            while (j < n && xv[j] == xi) {
                ++j;
            }
            int prior = i; // observations in earlier (strictly smaller-x) blocks

            for (int t = i; t < j; t++) {
                int qi = Arrays.binarySearch(uy, yv[t]) + 1;
                int less = fenwickPrefix(bit, qi - 1);
                int leq = fenwickPrefix(bit, qi);
                s += less;          // prior y < current y: concordant
                s -= prior - leq;   // prior y > current y: discordant
            }
            for (int t = i; t < j; t++) {
                int qi = Arrays.binarySearch(uy, yv[t]) + 1;
                fenwickAdd(bit, qi, 1);
            }
            i = j;
        }

        double tau = (double) s / (Math.sqrt((double) nx) * Math.sqrt((double) ny));

        // Permutation variance of S = C - D with tie correction in both
        // margins (Kendall's tau variance). The tie arrays are
        // {sum t(t-1)/2, sum t(t-1), sum t(t-1)(2t+5), sum t(t-1)(t-2)}
        // over the tie group sizes t of each margin.
        double nd = n;
        double varS = (nd * (nd - 1.0) * (2.0 * nd + 5.0) - (double) tx[2] - (double) ty[2]) / 18.0;
        if (n >= 3) {
            varS += (double) tx[3] * (double) ty[3]
                    / (9.0 * nd * (nd - 1.0) * (nd - 2.0));
        }
        varS += (double) tx[1] * (double) ty[1] / (2.0 * nd * (nd - 1.0));

        double z = s / Math.sqrt(varS);
        double pvalue = Erf.erfcc(Math.abs(z) / Math.sqrt(2.0));

        // The rational erfc approximation can overshoot by a few ulps right
        // at zero; a reported probability must always be a legal value in [0,1].
        if (pvalue > 1.0) {
            pvalue = 1.0;
        } else if (pvalue < 0.0) {
            pvalue = 0.0;
        }

        // Set the degree of freedom to 0 as the test is non-parametric.
        return new CorTest("Kendall", tau, z, 0, pvalue);
    }

    /**
     * The result returned when Kendall's tau is not defined for the supplied
     * observations (fewer than two complete rows or a constant column).
     */
    private static CorTest invalidKendallResult() {
        return new CorTest("Kendall", Double.NaN, Double.NaN, 0, Double.NaN);
    }

    /**
     * Sorts the paired arrays by the first key in ascending order, carrying
     * the second array along. This is an O(n log n) merge sort using one
     * auxiliary buffer pair.
     */
    private static void sortPairsByFirst(double[] x, double[] y) {
        int n = x.length;
        double[] ax = new double[n];
        double[] ay = new double[n];
        mergeSortPairs(x, y, ax, ay, 0, n);
    }

    private static void mergeSortPairs(double[] x, double[] y,
                                       double[] ax, double[] ay, int lo, int hi) {
        if (hi - lo <= 1) {
            return;
        }
        int mid = (lo + hi) >>> 1;
        mergeSortPairs(x, y, ax, ay, lo, mid);
        mergeSortPairs(x, y, ax, ay, mid, hi);

        System.arraycopy(x, lo, ax, lo, hi - lo);
        System.arraycopy(y, lo, ay, lo, hi - lo);

        int i = lo;
        int j = mid;
        int k = lo;
        while (i < mid && j < hi) {
            if (ax[i] <= ax[j]) {
                x[k] = ax[i];
                y[k] = ay[i];
                ++i;
            } else {
                x[k] = ax[j];
                y[k] = ay[j];
                ++j;
            }
            ++k;
        }
        while (i < mid) {
            x[k] = ax[i];
            y[k] = ay[i];
            ++i;
            ++k;
        }
        while (j < hi) {
            x[k] = ax[j];
            y[k] = ay[j];
            ++j;
            ++k;
        }
    }

    /**
     * Run-length tie statistics of a sorted array.
     *
     * @return {@code {sum t(t-1)/2, sum t(t-1), sum t(t-1)(2t+5),
     *         sum t(t-1)(t-2)}} over the sizes {@code t} of equal-value blocks.
     */
    private static long[] tieMarginSums(double[] sorted) {
        long tiePairs = 0;
        long sum0 = 0;
        long sum1 = 0;
        long sum2 = 0;
        int n = sorted.length;
        int i = 0;
        while (i < n) {
            int j = i + 1;
            double value = sorted[i];
            while (j < n && sorted[j] == value) {
                ++j;
            }
            long t = j - i;
            tiePairs += t * (t - 1) / 2;
            sum0 += t * (t - 1);
            sum1 += t * (t - 1) * (2 * t + 5);
            sum2 += t * (t - 1) * (t - 2);
            i = j;
        }
        return new long[] {tiePairs, sum0, sum1, sum2};
    }

    private static void fenwickAdd(int[] bit, int index, int delta) {
        while (index < bit.length) {
            bit[index] += delta;
            index += index & -index;
        }
    }

    private static int fenwickPrefix(int[] bit, int index) {
        int sum = 0;
        while (index > 0) {
            sum += bit[index];
            index -= index & -index;
        }
        return sum;
    }
}
