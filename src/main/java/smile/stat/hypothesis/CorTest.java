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
     * Observations with a missing value (NaN) in either array are excluded
     * as complete pairs, i.e. the same result is obtained as deleting those
     * rows before the test. If fewer than two complete observations remain
     * or a variable has no variation, the coefficient and p-value are
     * undefined and reported as NaN.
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

        double[][] complete = completePairs(x, y);
        double[] cx = complete[0];
        double[] cy = complete[1];
        int n = cx.length;
        if (n < 2) {
            return new CorTest("Pearson", Double.NaN, Double.NaN, Math.max(n - 2, 0), Double.NaN);
        }

        double syy = 0.0, sxy = 0.0, sxx = 0.0, ay = 0.0, ax = 0.0;

        for (int j = 0; j < n; j++) {
            ax += cx[j];
            ay += cy[j];
        }

        ax /= n;
        ay /= n;

        for (int j = 0; j < n; j++) {
            double xt = cx[j] - ax;
            double yt = cy[j] - ay;
            sxx += xt * xt;
            syy += yt * yt;
            sxy += xt * yt;
        }

        int df = n - 2;
        if (!(sxx > 0.0) || !(syy > 0.0)) {
            // No variation in (at least) one variable: undefined.
            return new CorTest("Pearson", Double.NaN, Double.NaN, df, Double.NaN);
        }

        double r = sxy / (Math.sqrt(sxx * syy) + TINY);
        double t = r * Math.sqrt(df / ((1.0 - r + TINY) * (1.0 + r + TINY)));
        double pvalue = Beta.regularizedIncompleteBetaFunction(0.5 * df, 0.5, df / (df + t * t));

        return new CorTest("Pearson", r, t, df, pvalue);
    }

    /**
     * Returns the observations that are complete in both arrays, i.e. the
     * rows for which neither value is NaN. The inputs are not modified.
     */
    private static double[][] completePairs(double[] x, double[] y) {
        int n = x.length;
        int m = 0;
        for (int i = 0; i < n; i++) {
            if (!Double.isNaN(x[i]) && !Double.isNaN(y[i])) {
                m++;
            }
        }

        double[] cx = new double[m];
        double[] cy = new double[m];
        int j = 0;
        for (int i = 0; i < n; i++) {
            if (!Double.isNaN(x[i]) && !Double.isNaN(y[i])) {
                cx[j] = x[i];
                cy[j] = y[i];
                j++;
            }
        }
        return new double[][] {cx, cy};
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
     * <p>
     * Observations with a missing value (NaN) in either array are excluded
     * as complete pairs, i.e. the same result is obtained as deleting those
     * rows before the test. If fewer than two complete observations remain,
     * the coefficient and p-value are undefined and reported as NaN.
     *
     * @param x the sample values.
     * @param y the sample values.
     * @return the test results.
     */
    public static CorTest spearman(double[] x, double[] y) {
        if (x.length != y.length) {
            throw new IllegalArgumentException("Input vectors have different size");
        }

        double[][] complete = completePairs(x, y);
        double[] wksp1 = complete[0];
        double[] wksp2 = complete[1];
        int n = wksp1.length;
        if (n < 2) {
            return new CorTest("Spearman", Double.NaN, Double.NaN, Math.max(n - 2, 0), Double.NaN);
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
        if (!(fac > 0.0)) {
            // A constant variable makes the rank correlation undefined.
            return new CorTest("Spearman", Double.NaN, Double.NaN, n - 2, Double.NaN);
        }

        double rs = (1.0 - (6.0 / en3n) * (d + (sf + sg) / 12.0)) / Math.sqrt(fac);
        fac = (rs + 1.0) * (1.0 - rs);
        int df = n - 2;
        if (!(fac > 0.0)) {
            // |rs| == 1: the t statistic and its normal approximation are
            // undefined, so do not report a spurious p-value.
            return new CorTest("Spearman", rs, Double.NaN, df, Double.NaN);
        }

        double t = rs * Math.sqrt((n - 2.0) / fac);
        double pvalue = Beta.regularizedIncompleteBetaFunction(0.5 * df, 0.5, df / (df + t * t));

        return new CorTest("Spearman", rs, t, df, pvalue);
    }

    /**
     * Kendall rank correlation test. The Kendall Tau Rank Correlation
     * Coefficient is used to measure the degree of correspondence
     * between sets of rankings where the measures are not equidistant.
     * It is used with non-parametric data.
     * <p>
     * Ties are handled with the standard normalization of the test
     * statistic: {@code tau} keeps the tie-corrected definition
     * {@code S / sqrt(n1 * n2)}, where {@code n1} and {@code n2} count the
     * pairs not tied on x and on y, while the null variance is computed from
     * the exact tie-adjusted variance of {@code S}, so that the two-sided
     * p-value is based on the asymptotic normal distribution of the test
     * statistic. The approximation is good for {@code n > 10}.
     * <p>
     * Observations with a missing value (NaN) in either array are excluded
     * as complete pairs, i.e. the same result is obtained as deleting those
     * rows before the test. If fewer than two complete observations remain,
     * the coefficient and p-value are undefined and reported as NaN.
     * <p>
     * Kendall's S and the tie sums are accumulated in {@code O(n log n)}
     * with a Fenwick tree instead of over all {@code O(n^2)} pairs.
     *
     * @param x the sample values.
     * @param y the sample values.
     * @return the test results.
     */
    public static CorTest kendall(double[] x, double[] y) {
        if (x.length != y.length) {
            throw new IllegalArgumentException("Input vectors have different size");
        }

        PairData data = PairData.of(x, y);
        if (data.n < 2) {
            return new CorTest("Kendall", Double.NaN, Double.NaN, 0, Double.NaN);
        }

        return new CorTest("Kendall", data.tau(), data.z(), 0, data.pvalue());
    }

    /**
     * Complete (listwise) observations of an input pair and the exact
     * quantities needed by Kendall's test. Besides Kendall's S, it records
     * the sums of the tie-group statistics on each variable so that the
     * coefficient and the null variance of {@code S} can be corrected
     * for ties.
     */
    private static final class PairData {
        /** Number of usable observations. */
        final int n;
        /** Kendall's S statistic. */
        final long s;
        /** Sums of t(t-1), t(t-1)(t-2) and t(t-1)(2t+5) over x tie groups. */
        final double x2, x3, x5;
        /** Sums of t(t-1), t(t-1)(t-2) and t(t-1)(2t+5) over y tie groups. */
        final double y2, y3, y5;

        private PairData(int n, long s, double x2, double x3, double x5,
                         double y2, double y3, double y5) {
            this.n = n;
            this.s = s;
            this.x2 = x2;
            this.x3 = x3;
            this.x5 = x5;
            this.y2 = y2;
            this.y3 = y3;
            this.y5 = y5;
        }

        /**
         * Extracts the complete observations and computes Kendall's S and
         * the tie sums. Observations with a missing value in either variable
         * are dropped (listwise deletion).
         */
        static PairData of(double[] x, double[] y) {
            int n = x.length;
            int m = 0;
            for (int i = 0; i < n; i++) {
                if (isUsable(x[i]) && isUsable(y[i])) {
                    m++;
                }
            }

            double[] cx = new double[m];
            double[] cy = new double[m];
            int j = 0;
            for (int i = 0; i < n; i++) {
                if (isUsable(x[i]) && isUsable(y[i])) {
                    cx[j] = x[i];
                    cy[j] = y[i];
                    j++;
                }
            }

            if (m == 0) {
                // No usable observation: report undefined results rather
                // than a spurious coefficient and p-value.
                return new PairData(0, 0, Double.NaN, Double.NaN, Double.NaN,
                        Double.NaN, Double.NaN, Double.NaN);
            }
            return compute(cx, cy);
        }

        /** NaNs do not identify a usable observation. */
        private static boolean isUsable(double v) {
            return !Double.isNaN(v);
        }

        private static PairData compute(double[] x, double[] y) {
            int n = x.length;
            int[] index = new int[n];
            for (int i = 0; i < n; i++) {
                index[i] = i;
            }
            QuickSort.sort(x, index);

            // Tie group sums for x.
            double x2 = 0.0, x3 = 0.0, x5 = 0.0;
            int start = 0;
            while (start < n) {
                int end = start + 1;
                while (end < n && x[end] == x[start]) {
                    end++;
                }
                int t = end - start;
                x2 += (double) t * (t - 1);
                x3 += (double) t * (t - 1) * (t - 2);
                x5 += (double) t * (t - 1) * (2.0 * t + 5.0);
                start = end;
            }

            // Rank y densely (equal values share a rank), together with its
            // original index, and obtain the tie group sums of y.
            double[] ey = new double[n];
            int[] yindex = new int[n];
            for (int i = 0; i < n; i++) {
                ey[i] = y[index[i]];
                yindex[i] = index[i];
            }
            QuickSort.sort(ey, yindex);

            int[] yrank = new int[n];
            double y2 = 0.0, y3 = 0.0, y5 = 0.0;
            int distinctY = 0;
            start = 0;
            while (start < n) {
                int end = start + 1;
                while (end < n && ey[end] == ey[start]) {
                    end++;
                }
                int t = end - start;
                y2 += (double) t * (t - 1);
                y3 += (double) t * (t - 1) * (t - 2);
                y5 += (double) t * (t - 1) * (2.0 * t + 5.0);
                for (int i = start; i < end; i++) {
                    yrank[yindex[i]] = distinctY;
                }
                distinctY++;
                start = end;
            }

            // Sweep x from the largest value down, one tie group at a time.
            // The Fenwick tree holds the observations whose x is strictly
            // larger than the current group, so pairs tied on x are never
            // counted. For the current observation, a larger y is concordant,
            // a smaller y is discordant, and an equal y is a tie.
            long s = 0;
            Fenwick fenwick = new Fenwick(distinctY);
            int p = n;
            while (p > 0) {
                int gstart = p - 1;
                while (gstart > 0 && x[gstart - 1] == x[p - 1]) {
                    gstart--;
                }

                long inserted = n - p;
                for (int i = gstart; i < p; i++) {
                    int r = yrank[index[i]];
                    long below = fenwick.prefix(r);
                    long above = inserted - fenwick.prefix(r + 1);
                    s += above - below;
                }
                for (int i = gstart; i < p; i++) {
                    fenwick.add(yrank[index[i]], 1);
                }
                p = gstart;
            }

            return new PairData(n, s, x2, x3, x5, y2, y3, y5);
        }

        /** Kendall's tau-b coefficient. */
        double tau() {
            long n0 = (long) n * (n - 1) / 2;
            // A pair tied on a variable is one counted by t(t-1)/2, so the
            // number of non-tied pairs is n0 - tieSum / 2.
            double n1 = n0 - 0.5 * x2;
            double n2 = n0 - 0.5 * y2;
            return s / (Math.sqrt(n1) * Math.sqrt(n2));
        }

        /** Null variance of Kendall's S, corrected for ties. */
        double variance() {
            double v = (double) n * (n - 1) * (2.0 * n + 5.0) - x5 - y5;
            v /= 18.0;
            if (n > 2) {
                v += x3 * y3 / (9.0 * n * (n - 1.0) * (n - 2.0));
            }
            v += x2 * y2 / (2.0 * n * (n - 1.0));
            // A non-positive variance means the test is degenerate (e.g.
            // no variation on a variable); the normal approximation is
            // undefined, so report NaN instead of an arbitrary value.
            return v > 0.0 ? v : Double.NaN;
        }

        /** Normal score of S. */
        double z() {
            return s / Math.sqrt(variance());
        }

        /** Two-sided p-value. */
        double pvalue() {
            double z = Math.abs(z());
            double p = Erf.erfc(z / Math.sqrt(2.0));
            // erfc can round a hair above 1 near z == 0; a probability must
            // stay within [0, 1].
            return p > 1.0 ? 1.0 : p;
        }
    }

    /** Fenwick (binary indexed) tree over a dense rank space. */
    private static final class Fenwick {
        final int[] tree;

        Fenwick(int size) {
            tree = new int[size + 1];
        }

        void add(int i, int delta) {
            for (i++; i < tree.length; i += i & -i) {
                tree[i] += delta;
            }
        }

        /** Number of entries with rank less than i. */
        long prefix(int i) {
            long sum = 0;
            for (; i > 0; i -= i & -i) {
                sum += tree[i];
            }
            return sum;
        }
    }
}
