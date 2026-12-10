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
     * <p>
     * Missing values (NaN) are deleted in pairs: an observation takes part
     * in the test only when both variables are observed, exactly as if the
     * incomplete rows had been removed up front. If no complete pair of
     * observations is available, the statistics are NaN.
     *
     * @param x the sample values.
     * @param y the sample values.
     * @return the test results.
     */
    public static CorTest pearson(double[] x, double[] y) {
        final double TINY = 1.0e-16;

        if (x.length != y.length) {
            throw new IllegalArgumentException("Input vectors have different size");
        }

        // pairwise deletion of missing values.
        int n = 0;
        double[] xs = new double[x.length];
        double[] ys = new double[x.length];
        for (int i = 0; i < x.length; i++) {
            if (!Double.isNaN(x[i]) && !Double.isNaN(y[i])) {
                xs[n] = x[i];
                ys[n] = y[i];
                n++;
            }
        }

        if (n < 2) {
            // not a single complete pair of observations. the coefficient
            // is undefined; report NaN instead of a plausible-looking value.
            return new CorTest("Pearson", Double.NaN, Double.NaN, n - 2.0, Double.NaN);
        }

        double syy = 0.0, sxy = 0.0, sxx = 0.0, ay = 0.0, ax = 0.0;

        for (int j = 0; j < n; j++) {
            ax += xs[j];
            ay += ys[j];
        }

        ax /= n;
        ay /= n;

        for (int j = 0; j < n; j++) {
            double xt = xs[j] - ax;
            double yt = ys[j] - ay;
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
     * Given a sorted array, replaces the first n elements by their rank,
     * including mid-ranking of ties, and returns the sum of
     * f<sup>3</sup>-f, where f is the number of elements in each tie.
     */
    private static double crank(double[] w, int n) {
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
     * <p>
     * Missing values (NaN) are deleted in pairs: an observation takes part
     * in the test only when both variables are observed, exactly as if the
     * incomplete rows had been removed up front. If no complete pair of
     * observations is available, the statistics are NaN.
     *
     * @param x the sample values.
     * @param y the sample values.
     * @return the test results.
     */
    public static CorTest spearman(double[] x, double[] y) {
        if (x.length != y.length) {
            throw new IllegalArgumentException("Input vectors have different size");
        }

        // pairwise deletion of missing values.
        int n = 0;
        double[] wksp1 = new double[x.length];
        double[] wksp2 = new double[x.length];
        for (int i = 0; i < x.length; i++) {
            if (!Double.isNaN(x[i]) && !Double.isNaN(y[i])) {
                wksp1[n] = x[i];
                wksp2[n] = y[i];
                n++;
            }
        }

        if (n < 2) {
            // not a single complete pair of observations. the coefficient
            // is undefined; report NaN instead of a plausible-looking value.
            return new CorTest("Spearman", Double.NaN, Double.NaN, n - 2.0, Double.NaN);
        }

        QuickSort.sort(wksp1, wksp2, n);
        double sf = crank(wksp1, n);
        QuickSort.sort(wksp2, wksp1, n);
        double sg = crank(wksp2, n);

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
     * Kendall rank correlation test. The Kendall Tau Rank Correlation
     * Coefficient is used to measure the degree of correspondence
     * between sets of rankings where the measures are not equidistant.
     * It is used with non-parametric data. The p-value is calculated by
     * approximation, which is good for {@code n > 10}.
     * <p>
     * Missing values (NaN) are deleted in pairs: an observation takes part
     * in the test only when both variables are observed, exactly as if the
     * incomplete rows had been removed up front. If no complete pair of
     * observations is available, the statistics are NaN.
     *
     * @param x the sample values.
     * @param y the sample values.
     * @return the test results.
     */
    public static CorTest kendall(double[] x, double[] y) {
        if (x.length != y.length) {
            throw new IllegalArgumentException("Input vectors have different size");
        }

        // pairwise deletion of missing values.
        int n = 0;
        double[] xs = new double[x.length];
        double[] ys = new double[x.length];
        for (int i = 0; i < x.length; i++) {
            if (!Double.isNaN(x[i]) && !Double.isNaN(y[i])) {
                xs[n] = x[i];
                ys[n] = y[i];
                n++;
            }
        }

        if (n < 2) {
            // not a single complete pair of observations. the coefficient
            // is undefined; report NaN instead of a plausible-looking value.
            return new CorTest("Kendall", Double.NaN, Double.NaN, 0, Double.NaN);
        }

        // sort the pairs by x, carrying y along. observations with equal x
        // form contiguous blocks.
        QuickSort.sort(xs, ys, n);

        // sorted copy of y to compress the values to ranks 0..k-1.
        double[] ySorted = new double[n];
        System.arraycopy(ys, 0, ySorted, 0, n);
        QuickSort.sort(ySorted);

        int[] rank = new int[n];
        for (int i = 0; i < n; i++) {
            rank[i] = Arrays.binarySearch(ySorted, ys[i]);
        }

        // Kendall's S is the number of concordant minus discordant pairs.
        // Counting all pairs takes O(n^2); a Fenwick tree over the y ranks
        // does it in O(n log n). Observations enter the tree in blocks of
        // equal x, so pairs tied on x never contribute, and pairs tied on y
        // are counted as neither concordant nor discordant.
        long s = 0;
        int[] bit = new int[n + 1];
        int processed = 0;
        int i = 0;
        while (i < n) {
            int j = i + 1;
            while (j < n && xs[j] == xs[i]) {
                j++;
            }

            for (int p = i; p < j; p++) {
                // the processed observations all have a strictly smaller x.
                // among them, a smaller y makes a concordant pair and a
                // larger y a discordant one.
                s += bitSum(bit, rank[p]) - (processed - bitSum(bit, rank[p] + 1));
            }
            for (int p = i; p < j; p++) {
                bitAdd(bit, rank[p] + 1);
            }
            processed += j - i;
            i = j;
        }

        // tie group statistics: sums of t(t-1), t(t-1)(2t+5) and
        // t(t-1)(t-2) over the groups of t tied values.
        double[] xt = tieStats(xs, n);
        double[] yt = tieStats(ySorted, n);

        // pairs not tied on x resp. y.
        double n0 = n * (n - 1.0) / 2.0;
        double n1 = n0 - xt[0] / 2.0;
        double n2 = n0 - yt[0] / 2.0;

        double tau = s / (Math.sqrt(n1) * Math.sqrt(n2));

        // Kendall test is non-parametric as it does not rely on any
        // assumptions on the distributions of X or Y or the distribution
        // of (X,Y).

        // Under the null hypothesis of independence of X and Y, S has
        // expected value zero and is asymptotically normal. The variance
        // below is corrected for ties (Kendall, 1975); this is the
        // large-sample approximation also used by R's cor.test and by
        // scipy.stats.kendalltau.
        double var = (n * (n - 1.0) * (2.0 * n + 5.0) - xt[1] - yt[1]) / 18.0
                + xt[0] * yt[0] / (2.0 * n * (n - 1.0));
        if (xt[2] != 0.0 && yt[2] != 0.0) {
            // the denominator vanishes for n = 2, where the term is 0 anyway.
            var += xt[2] * yt[2] / (9.0 * n * (n - 1.0) * (n - 2.0));
        }

        double z = s / Math.sqrt(var);
        double pvalue = Erf.erfc(Math.abs(z) / Math.sqrt(2.0));
        // the erfc approximation may exceed 1 by a few ulps near z = 0.
        // keep the p-value a legal probability; NaN (undefined) stays NaN.
        pvalue = Math.min(1.0, Math.max(0.0, pvalue));

        // Set the degree of freedom to 0 as the test is non-parametric.
        return new CorTest("Kendall", tau, z, 0, pvalue);
    }

    /**
     * Returns the tie statistics of the first n elements of a sorted array:
     * the sums of t(t-1), t(t-1)(2t+5) and t(t-1)(t-2) over the groups of
     * t tied values.
     */
    private static double[] tieStats(double[] w, int n) {
        double s2 = 0.0, s25 = 0.0, s32 = 0.0;
        int i = 0;
        while (i < n) {
            int j = i + 1;
            while (j < n && w[j] == w[i]) {
                j++;
            }

            double t = j - i;
            if (t > 1) {
                s2 += t * (t - 1);
                s25 += t * (t - 1) * (2 * t + 5);
                s32 += t * (t - 1) * (t - 2);
            }
            i = j;
        }

        return new double[] {s2, s25, s32};
    }

    /**
     * Adds one to the Fenwick tree at the 1-based position i.
     */
    private static void bitAdd(int[] bit, int i) {
        while (i < bit.length) {
            bit[i]++;
            i += i & -i;
        }
    }

    /**
     * Returns the sum of the first i entries of the Fenwick tree.
     */
    private static long bitSum(int[] bit, int i) {
        long s = 0;
        while (i > 0) {
            s += bit[i];
            i -= i & -i;
        }
        return s;
    }
}
