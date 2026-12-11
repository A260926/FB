
#include <dtl/dtl.hpp>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>
#include <sys/resource.h>

using namespace std;

static bool readLines (const char *path, vector< string >& out) {
    ifstream ifs(path);
    if (!ifs) return false;
    string line;
    while (getline(ifs, line)) out.push_back(line);
    return true;
}

static long long peakRss () {
    struct rusage r;
    getrusage(RUSAGE_SELF, &r);
#ifdef __APPLE__
    return (long long)r.ru_maxrss;
#else
    return (long long)r.ru_maxrss * 1024LL;
#endif
}

// writes a config-like file and an edited copy of it
static int generate (long n, double rate, unsigned seed, const char *p1, const char *p2) {
    static const char *w[] = {"alpha", "beta", "gamma", "delta", "eps", "zeta", "eta", "theta"};
    mt19937 rng(seed);
    uniform_real_distribution< double > u(0, 1);
    ofstream f1(p1), f2(p2);
    char buf[96];
    for (long i = 0; i < n; ++i) {
        unsigned v = rng() % 1000000;
        snprintf(buf, sizeof buf, "%s_%06u = %s.%s", w[v % 8], v, w[(v / 8) % 8], w[(v / 64) % 8]);
        f1 << buf << '\n';
        double r = u(rng);
        unsigned nv = 1000000 + rng() % 1000000;
        char nbuf[96];
        snprintf(nbuf, sizeof nbuf, "%s_%07u = %s.%s", w[nv % 8], nv, w[(nv / 8) % 8], w[(nv / 64) % 8]);
        if (r < rate / 3) continue;
        else if (r < 2 * rate / 3) f2 << nbuf << '\n' << buf << '\n';
        else if (r < rate) f2 << nbuf << '\n';
        else f2 << buf << '\n';
    }
    return 0;
}

int main (int argc, char *argv[]) {
    if (argc == 7 && string(argv[1]) == "--gen") {
        return generate(atol(argv[2]), atof(argv[3]), (unsigned)atol(argv[4]), argv[5], argv[6]);
    }
    if (argc != 3) {
        cerr << "usage: " << argv[0] << " old new | --gen lines rate seed old new" << endl;
        return 1;
    }
    vector< string > a, b;
    if (!readLines(argv[1], a) || !readLines(argv[2], b)) {
        cerr << "cannot read input" << endl;
        return 1;
    }
    long long distOnly;
    {
        dtl::Diff< string > d(a, b);
        d.onOnlyEditDistance();
        d.compose();
        distOnly = d.getEditDistance();
    }
    long long before = peakRss();
    dtl::Diff< string > d(a, b);
    d.compose();
    d.composeUnifiedHunks();
    long long after = peakRss();

    ostringstream uni;
    d.printUnifiedFormat(uni);
    long long plus = 0, minus = 0;
    string s = uni.str();
    for (size_t pos = 0; pos < s.size();) {
        size_t e = s.find('\n', pos);
        if (e == string::npos) e = s.size();
        if (s[pos] == '+') ++plus;
        else if (s[pos] == '-') ++minus;
        pos = e + 1;
    }
    vector< string > restored = d.uniPatch(a);

    cout << "lines old/new        : " << a.size() << " / " << b.size() << endl;
    cout << "edit distance (only) : " << distOnly << endl;
    cout << "edit distance (full) : " << d.getEditDistance() << endl;
    cout << "unified +/- lines    : " << plus << " / " << minus << " (" << d.getUniHunks().size() << " hunks)" << endl;
    cout << "unified patch ok     : " << (restored == b ? "yes" : "no") << endl;
    cout << "peak rss during diff : " << (after - before) / 1024 << " KiB above " << before / 1024 << " KiB" << endl;
    return 0;
}
