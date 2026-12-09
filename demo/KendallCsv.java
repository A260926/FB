import java.io.BufferedReader;
import java.io.FileReader;
import java.util.ArrayList;
import java.util.List;
import smile.stat.hypothesis.CorTest;

/**
 * Reads a two-column CSV (header line allowed) and prints Kendall's rank
 * correlation test result plus the CPU time spent in the test.
 */
public class KendallCsv {
    public static void main(String[] args) throws Exception {
        for (String file : args) {
            List<double[]> rows = new ArrayList<>();
            try (BufferedReader in = new BufferedReader(new FileReader(file))) {
                String line;
                while ((line = in.readLine()) != null) {
                    String[] f = line.split(",");
                    if (f.length < 2) continue;
                    try {
                        rows.add(new double[] {Double.parseDouble(f[0].trim()), Double.parseDouble(f[1].trim())});
                    } catch (NumberFormatException header) {
                        // skip header
                    }
                }
            }
            double[] x = new double[rows.size()], y = new double[rows.size()];
            for (int i = 0; i < x.length; i++) { x[i] = rows.get(i)[0]; y[i] = rows.get(i)[1]; }
            long t0 = System.nanoTime();
            CorTest t = CorTest.kendall(x, y);
            long ms = (System.nanoTime() - t0) / 1_000_000;
            System.out.printf("%s n=%d tau=%.6f z=%.4f p=%.6g time=%dms%n", file, x.length, t.cor(), t.t(), t.pvalue(), ms);
        }
    }
}
