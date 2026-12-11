/**
   dtl -- Diff Template Library

   In short, Diff Template Library is distributed under so called "BSD license",

   Copyright (c) 2015 Tatsuhiko Kubo <cubicdaiya@gmail.com>
   All rights reserved.

   Redistribution and use in source and binary forms, with or without modification,
   are permitted provided that the following conditions are met:

   * Redistributions of source code must retain the above copyright notice,
   this list of conditions and the following disclaimer.

   * Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

   * Neither the name of the authors nor the names of its contributors
   may be used to endorse or promote products derived from this software
   without specific prior written permission.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
   "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
   LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
   A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
   OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
   SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED
   TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
   PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
   LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
   NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
   SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

/* If you use this library, you must include dtl.hpp only. */

#ifndef DTL_DIFF_H
#define DTL_DIFF_H

namespace dtl {

    /**
     * diff class template
     * sequence must support random_access_iterator.
     */
    template <typename elem, typename sequence = vector< elem >, typename comparator = Compare< elem > >
    class Diff
    {
    private :
        dtl_typedefs(elem, sequence)
        sequence           A;
        sequence           B;
        size_t             M;
        size_t             N;
        size_t             delta;
        size_t             offset;
        long long          editDistance;
        Lcs< elem >        lcs;
        Ses< elem >        ses;
        bool               swapped;
        bool               huge;
        bool               trivial;
        bool               editDistanceOnly;
        uniHunkVec         uniHunks;
        comparator         cmp;
        long long          ox;
        long long          oy;

        /**
         * Memory budget for the O(NP) route, expressed as the maximum number
         * of recorded route coordinates.  Inputs whose shortest route fits are
         * solved with the historical O(NP) implementation (whose output is
         * unchanged); denser inputs fall back to the linear-space Myers engine.
         * Keeping the coordinate table bounded is what caps peak memory on
         * large and heavily edited inputs.
         */
        static const unsigned long long ONP_COORD_BUDGET = MAX_CORDINATES_SIZE;

    public :
        Diff () {}

        Diff (const sequence& a,
              const sequence& b) : A(a), B(b), ses(false) {
            init();
        }

        Diff (const sequence& a,
              const sequence& b,
              bool deletesFirst) : A(a), B(b), ses(deletesFirst) {
            init();
        }

        Diff (const sequence& a,
              const sequence& b,
              const comparator& comp) : A(a), B(b), ses(false), cmp(comp) {
            init();
        }

        Diff (const sequence& a,
              const sequence& b,
              bool deleteFirst,
              const comparator& comp) : A(a), B(b), ses(deleteFirst), cmp(comp) {
            init();
        }

        ~Diff() {}

        long long getEditDistance () const {
            return editDistance;
        }

        Lcs< elem > getLcs () const {
            return lcs;
        }

        elemVec getLcsVec () const {
            return lcs.getSequence();
        }

        Ses< elem > getSes () const {
            return ses;
        }

        uniHunkVec getUniHunks () const {
            return uniHunks;
        }

        /* These should be deprecated */
        bool isHuge () const {
            return huge;
        }

        void onHuge () {
            this->huge = true;
        }

        void offHuge () {
            this->huge = false;
        }

        bool isUnserious () const {
            return trivial;
        }

        void onUnserious () {
            this->trivial = true;
        }

        void offUnserious () {
            this->trivial = false;
        }

        void onOnlyEditDistance () {
            this->editDistanceOnly = true;
        }

        /* These are the replacements for the above */
        bool hugeEnabled () const {
            return huge;
        }

        void enableHuge () {
            this->huge = true;
        }

        void disableHuge () {
            this->huge = false;
        }

        bool trivialEnabled () const {
            return trivial;
        }

        void enableTrivial () {
            this->trivial = true;
        }

        void disableTrivial () {
            this->trivial = false;
        }

        void editDistanceOnlyEnabled () {
            this->editDistanceOnly = true;
        }

        /**
         * patching with Unified Format Hunks
         */
        sequence uniPatch (const sequence& seq) {
            elemList        seqLst(seq.begin(), seq.end());
            sesElemVec      shunk;
            sesElemVec_iter vsesIt;
            elemList_iter   lstIt         = seqLst.begin();
            long long       inc_dec_total = 0;
            long long       gap           = 1;
            for (uniHunkVec_iter it=uniHunks.begin();it!=uniHunks.end();++it) {
                joinSesVec(shunk, it->common[0]);
                joinSesVec(shunk, it->change);
                joinSesVec(shunk, it->common[1]);
                it->a         += inc_dec_total;
                inc_dec_total += it->inc_dec_count;
                for (long long i=0;i<it->a - gap;++i) {
                    ++lstIt;
                }
                gap = it->a + it->b + it->inc_dec_count;
                vsesIt = shunk.begin();
                while (vsesIt!=shunk.end()) {
                    switch (vsesIt->second.type) {
                    case SES_ADD :
                        seqLst.insert(lstIt, vsesIt->first);
                        break;
                    case SES_DELETE :
                        if (lstIt != seqLst.end()) {
                            lstIt = seqLst.erase(lstIt);
                        }
                        break;
                    case SES_COMMON :
                        if (lstIt != seqLst.end()) {
                            ++lstIt;
                        }
                        break;
                    default :
                        // no fall-through
                        break;
                    }
                    ++vsesIt;
                }
                shunk.clear();
            }

            // Move (rather than copy) the patched elements into the result and
            // reserve its exact size up front: this avoids both a second full
            // copy of every element and geometric reallocation, so the patch
            // step no longer doubles the transient footprint.  The moved-from
            // list is discarded immediately afterwards.
            sequence patchedSeq;
            patchedSeq.reserve(seqLst.size());
            for (elemList_iter it = seqLst.begin(); it != seqLst.end(); ++it) {
                patchedSeq.push_back(std::move(*it));
            }
            return patchedSeq;
        }

        /**
         * patching with Shortest Edit Script (SES)
         */
        sequence patch (const sequence& seq) const {
            // bind the SES by reference (the returned temporary's lifetime is
            // extended) to avoid copying the whole script.
            const sesElemVec& sesSeq = ses.getSequence();
            elemList      seqLst(seq.begin(), seq.end());
            elemList_iter lstIt  = seqLst.begin();
            for (typename sesElemVec::const_iterator sesIt=sesSeq.begin();sesIt!=sesSeq.end();++sesIt) {
                switch (sesIt->second.type) {
                case SES_ADD :
                    seqLst.insert(lstIt, sesIt->first);
                    break;
                case SES_DELETE :
                    lstIt = seqLst.erase(lstIt);
                    break;
                case SES_COMMON :
                    ++lstIt;
                    break;
                default :
                    // no through
                    break;
                }
            }
            sequence patchedSeq;
            patchedSeq.reserve(seqLst.size());
            for (elemList_iter it = seqLst.begin(); it != seqLst.end(); ++it) {
                patchedSeq.push_back(std::move(*it));
            }
            return patchedSeq;
        }

        /**
         * compose Longest Common Subsequence and Shortest Edit Script.
         *
         * The historical O(NP) implementation ("An O(NP) Sequence Comparison
         * Algorithm", Sun Wu, Udi Manber and Gene Myers) is retained verbatim
         * for inputs whose route fits inside a bounded coordinate table, so the
         * established output is reproduced exactly.  When the route would grow
         * beyond that table -- large and/or densely edited inputs -- a linear
         * space Myers divide-and-conquer engine takes over.  Both routes produce
         * a shortest edit script; only the fallback route's scratch memory is
         * linear rather than quadratic in the number of recorded vertices.
         */
        void compose() {
            if (editDistanceOnly) {
                // one counting-only pass; no route table is ever allocated
                if (composeOnp(0, false)) {
                    return;
                }
                // unreachable for distance-only mode, kept for safety
                composeLinear(static_cast<long long>(M) + static_cast<long long>(N));
                return;
            }
            // Full SES/LCS.  A counting-only feeler first decides whether the
            // route fits the bounded coordinate table, so densely edited inputs
            // never allocate that table (keeping peak memory linear).
            OnpFeeler feeler = runOnpFeeler();
            if (feeler.coordCount <= ONP_COORD_BUDGET &&
                composeOnp(feeler.coordCount, true)) {
                return;
            }
            // route too large to keep in bounded memory: linear-space engine.
            // the feeler's exact edit distance bounds every subproblem and lets
            // the Myers working arrays be sized to the distance rather than the
            // full sequence length.
            composeLinear(feeler.distance);
        }

        /**
         * print difference between A and B as an SES
         */
        template < typename stream >
        void printSES (stream& out) const {
            sesElemVec ses_v = ses.getSequence();
            for_each(ses_v.begin(), ses_v.end(), ChangePrinter< sesElem, stream >(out));
        }

        void printSES (ostream& out = cout) const {
            printSES< ostream >(out);
        }

        /**
         * print differences given an SES
         */
        template < typename stream >
        static void printSES (const Ses< elem >& s, stream& out) {
            sesElemVec ses_v = s.getSequence();
            for_each(ses_v.begin(), ses_v.end(), ChangePrinter< sesElem, stream >(out));
        }

        static void printSES (const Ses< elem >& s, ostream& out = cout) {
            printSES< ostream >(s, out);
        }

        /**
         * print difference between A and B as an SES with custom printer
         */
        template < typename stream, template < typename SEET, typename STRT > class PT >
        void printSES (stream& out) const {
            sesElemVec ses_v = ses.getSequence ();
            for_each (ses_v.begin (), ses_v.end(), PT < sesElem, stream > (out));
        }

        /**
         * store difference between A and B as an SES with custom storage
         */
        template < typename storedData, template < typename SEET, typename STRT > class ST >
        void storeSES(storedData& sd) const {
            sesElemVec ses_v = ses.getSequence();
            for_each(ses_v.begin(), ses_v.end(), ST < sesElem, storedData >(sd));
        }

        /**
         * print difference between A and B in the Unified Format
         */
        template < typename stream >
        void printUnifiedFormat (stream& out) const {
            for_each(uniHunks.begin(), uniHunks.end(), UniHunkPrinter< sesElem, stream >(out));
        }

        void printUnifiedFormat (ostream& out = cout) const {
            printUnifiedFormat< ostream >(out);
        }

        /**
         * print unified format difference with given unified format hunks
         */
        template < typename stream >
        static void printUnifiedFormat (const uniHunkVec& hunks, stream& out) {
            for_each(hunks.begin(), hunks.end(), UniHunkPrinter< sesElem >(out));
        }

        static void printUnifiedFormat (const uniHunkVec& hunks, ostream& out = cout) {
            printUnifiedFormat< ostream >(hunks, out);
        }

        /**
         * compose Unified Format Hunks from Shortest Edit Script
         */
        void composeUnifiedHunks () {
            sesElemVec         common[2];
            sesElemVec         change;
            sesElemVec         ses_v  = ses.getSequence();
            long long          l_cnt  = 1;
            long long          length = distance(ses_v.begin(), ses_v.end());
            long long          middle = 0;
            bool               isMiddle, isAfter;
            elemInfo           einfo;
            long long          a, b, c, d;        // @@ -a,b +c,d @@
            long long          inc_dec_count = 0;
            uniHunk< sesElem > hunk;
            sesElemVec         adds;
            sesElemVec         deletes;

            isMiddle = isAfter = false;
            a = b = c = d = 0;

            for (sesElemVec_iter it=ses_v.begin();it!=ses_v.end();++it, ++l_cnt) {
                einfo = it->second;
                switch (einfo.type) {
                case SES_ADD :
                    middle = 0;
                    ++inc_dec_count;
                    adds.push_back(*it);
                    if (!isMiddle)       isMiddle = true;
                    if (isMiddle)        ++d;
                    if (l_cnt >= length) {
                        joinSesVec(change, deletes);
                        joinSesVec(change, adds);
                        isAfter = true;
                    }
                    break;
                case SES_DELETE :
                    middle = 0;
                    --inc_dec_count;
                    deletes.push_back(*it);
                    if (!isMiddle)       isMiddle = true;
                    if (isMiddle)        ++b;
                    if (l_cnt >= length) {
                        joinSesVec(change, deletes);
                        joinSesVec(change, adds);
                        isAfter = true;
                    }
                    break;
                case SES_COMMON :
                    ++b;++d;
                    if (common[1].empty() && adds.empty() && deletes.empty() && change.empty()) {
                        if (static_cast<long long>(common[0].size()) < DTL_CONTEXT_SIZE) {
                            if (a == 0 && c == 0) {
                                if (!wasSwapped()) {
                                    a = einfo.beforeIdx;
                                    c = einfo.afterIdx;
                                } else {
                                    a = einfo.afterIdx;
                                    c = einfo.beforeIdx;
                                }
                            }
                            common[0].push_back(*it);
                        } else {
                            rotate(common[0].begin(), common[0].begin() + 1, common[0].end());
                            common[0].pop_back();
                            common[0].push_back(*it);
                            ++a;++c;
                            --b;--d;
                        }
                    }
                    if (isMiddle && !isAfter) {
                        ++middle;
                        joinSesVec(change, deletes);
                        joinSesVec(change, adds);
                        change.push_back(*it);
                        if (middle >= DTL_SEPARATE_SIZE || l_cnt >= length) {
                            isAfter = true;
                        }
                        adds.clear();
                        deletes.clear();
                    }
                    break;
                default :
                    // no through
                    break;
                }
                // compose unified format hunk
                if (isAfter && !change.empty()) {
                    sesElemVec_iter cit = it;
                    long long       cnt = 0;
                    for (long long i=0;i<DTL_SEPARATE_SIZE && (cit != ses_v.end());++i, ++cit) {
                        if (cit->second.type == SES_COMMON) {
                            ++cnt;
                        }
                    }
                    if (cnt < DTL_SEPARATE_SIZE && l_cnt < length) {
                        middle = 0;
                        isAfter = false;
                        continue;
                    }
                    if (static_cast<long long>(common[0].size()) >= DTL_SEPARATE_SIZE) {
                        long long c0size = static_cast<long long>(common[0].size());
                        rotate(common[0].begin(),
                               common[0].begin() + (size_t)c0size - DTL_SEPARATE_SIZE,
                               common[0].end());
                        for (long long i=0;i<c0size - DTL_SEPARATE_SIZE;++i) {
                            common[0].pop_back();
                        }
                        a += c0size - DTL_SEPARATE_SIZE;
                        c += c0size - DTL_SEPARATE_SIZE;
                    }
                    if (a == 0) ++a;
                    if (c == 0) ++c;
                    if (wasSwapped()) swap(a, c);
                    hunk.a = a;
                    hunk.b = b;
                    hunk.c = c;
                    hunk.d = d;
                    hunk.common[0]     = common[0];
                    hunk.change        = change;
                    hunk.common[1]     = common[1];
                    hunk.inc_dec_count = inc_dec_count;
                    uniHunks.push_back(hunk);
                    isMiddle = false;
                    isAfter  = false;
                    common[0].clear();
                    common[1].clear();
                    adds.clear();
                    deletes.clear();
                    change.clear();
                    a = b = c = d = middle = inc_dec_count = 0;
                }
            }
        }

        /**
         * compose ses from stream
         */
        template <typename stream>
        static Ses< elem > composeSesFromStream (stream& st)
        {
            elem        line;
            Ses< elem > ret;
            long long   x_idx, y_idx;
            x_idx = y_idx = 1;
            while (getline(st, line)) {
                elem mark(line.begin(), line.begin() + 1);
                elem e(line.begin() + 1, line.end());
                if (mark == SES_MARK_DELETE) {
                    ret.addSequence(e, x_idx, 0, SES_DELETE);
                    ++x_idx;
                } else if (mark == SES_MARK_ADD) {
                    ret.addSequence(e, y_idx, 0, SES_ADD);
                    ++y_idx;
                } else if (mark == SES_MARK_COMMON) {
                    ret.addSequence(e, x_idx, y_idx, SES_COMMON);
                    ++x_idx;
                    ++y_idx;
                }
            }
            return ret;
        }

    private :
        /**
         * initialize
         */
        void init () {
            M = distance(A.begin(), A.end());
            N = distance(B.begin(), B.end());
            if (M < N) {
                swapped = false;
            } else {
                swap(A, B);
                swap(M, N);
                swapped = true;
            }
            editDistance     = 0;
            delta            = N - M;
            offset           = M + 1;
            huge             = false;
            trivial          = false;
            editDistanceOnly = false;
            ox               = 0;
            oy               = 0;
        }

        /**
         * element equality honoring the comparator and the swap performed in
         * init(); x and y index the (possibly swapped) stored A and B.
         */
        bool inline equalAt (long long x, long long y) const {
            return swapped ? cmp.impl(B[(size_t)y], A[(size_t)x])
                           : cmp.impl(A[(size_t)x], B[(size_t)y]);
        }

        /* -----------------------------------------------------------------
         * Historical O(NP) route.  The search and SES/LCS recording are
         * unchanged from the original implementation except that the route
         * coordinate table is bounded: once it would exceed the memory budget
         * the route aborts and returns false so the caller can use the
         * linear-space engine.  All scratch storage is local and is released as
         * soon as this function returns.
         * ----------------------------------------------------------------- */

        struct OnpFeeler {
            long long          distance;
            unsigned long long coordCount;
        };

        /**
         * Counting-only O(NP) pass using only an O(M+N) row.  It yields the
         * edit distance and the number of route vertices a full run would
         * record, letting the caller choose the bounded O(NP) route or the
         * linear-space engine without allocating a route coordinate table.
         */
        OnpFeeler runOnpFeeler () {
            long long          p = -1;
            vector<long long>  fp(M + N + 3, -1);
            unsigned long long coordCount = 0;
            const long long    d   = static_cast<long long>(delta);
            const long long    off = static_cast<long long>(offset);
            do {
                ++p;
                for (long long k=-p;k<=d-1;++k) {
                    fp[k+off] = feelerSnake(k, fp, off);
                    ++coordCount;
                }
                for (long long k=d+p;k>=d+1;--k) {
                    fp[k+off] = feelerSnake(k, fp, off);
                    ++coordCount;
                }
                fp[d+off] = feelerSnake(d, fp, off);
                ++coordCount;
            } while (fp[d+off] != static_cast<long long>(N));
            OnpFeeler result;
            result.distance   = d + 2 * p;
            result.coordCount = coordCount;
            return result;
        }

        long long feelerSnake (long long k, const vector<long long>& fp, long long off) {
            long long above = fp[k-1+off] + 1;
            long long below = fp[k+1+off];
            long long y = max(above, below);
            long long x = y - k;
            while ((size_t)x < M && (size_t)y < N && equalAt(x, y)) {
                ++x;++y;
            }
            return y;
        }

        /**
         * Bounded O(NP) run.  This is the historical algorithm; the only change
         * is that the route coordinate table is capped to a memory budget.
         * Inputs whose route fits are solved here (with the exact, unchanged
         * output).  When recording the route would exceed the budget, the run
         * stops early and returns false so compose() can use the linear-space
         * engine.  Edit-distance-only mode records nothing and always completes.
         */
        bool composeOnp (unsigned long long reserveCount, bool recordRoute) {
            ox = 0;
            oy = 0;
            long long                p = -1;
            long long *              fp = new long long[M + N + 3];
            fill(&fp[0], &fp[M + N + 3], -1);
            editPath                 path(M + N + 3);
            fill(path.begin(), path.end(), -1);
            editPathCordinates       pathCordinates;
            // Pre-size the route table to exactly what the feeler measured so
            // it neither reallocates nor over-reserves on sparse inputs.
            if (recordRoute) {
                pathCordinates.reserve((size_t)reserveCount);
            }

        ONP:
            do {
                ++p;
                for (long long k=-p;k<=static_cast<long long>(delta)-1;++k) {
                    if (!onpSnake(k, fp, path, pathCordinates)) goto failed;
                }
                for (long long k=static_cast<long long>(delta)+p;k>=static_cast<long long>(delta)+1;--k) {
                    if (!onpSnake(k, fp, path, pathCordinates)) goto failed;
                }
                if (!onpSnake(static_cast<long long>(delta), fp, path, pathCordinates)) goto failed;
            } while (fp[delta+offset] != static_cast<long long>(N) &&
                     (editDistanceOnly ||
                      pathCordinates.size() < ONP_COORD_BUDGET));

            if (fp[delta+offset] != static_cast<long long>(N)) {
                // route table budget exhausted before the end: fall back.
                goto failed;
            }

            editDistance += static_cast<long long>(delta) + 2 * p;

            // recording edit distance only
            if (editDistanceOnly) {
                delete[] fp;
                return true;
            }

            {
                long long             r = path[delta+offset];
                P                     cordinate;
                editPathCordinates    epc(0);
                while (r != -1) {
                    cordinate.x = pathCordinates[(size_t)r].x;
                    cordinate.y = pathCordinates[(size_t)r].y;
                    cordinate.k = pathCordinates[(size_t)r].k;
                    epc.push_back(cordinate);
                    r = pathCordinates[(size_t)r].k;
                }
                if (!recordSequence(epc)) {
                    // residual sub-alignment: rerun ONP on the remaining suffix,
                    // exactly as the original implementation did.
                    pathCordinates.resize(0);
                    epc.resize(0);
                    p = -1;
                    delete[] fp;
                    fp = new long long[M + N + 3];
                    fill(&fp[0], &fp[M + N + 3], -1);
                    fill(path.begin(), path.end(), -1);
                    goto ONP;
                }
            }
            delete[] fp;
            return true;

        failed:
            delete[] fp;
            return false;
        }

        bool onpSnake (long long k, long long* fp, editPath& path,
                       editPathCordinates& pathCordinates) {
            long long above = fp[k-1+(long long)offset]+1;
            long long below = fp[k+1+(long long)offset];
            long long y = max(above, below);
            long long x = y - k;
            while ((size_t)x < M && (size_t)y < N && equalAt(x, y)) {
                ++x;++y;
            }
            fp[k+offset] = y;

            // distance-only mode records no route and cannot overflow
            if (editDistanceOnly) {
                return true;
            }
            if (pathCordinates.size() >= ONP_COORD_BUDGET) {
                return false;
            }
            long long r = above > below ? path[(size_t)k-1+offset]
                                        : path[(size_t)k+1+offset];
            path[(size_t)k+offset] = static_cast<long long>(pathCordinates.size());
            P pt;
            pt.x = x;pt.y = y;pt.k = r;
            pathCordinates.push_back(pt);
            return true;
        }

        /**
         * record SES and LCS from an O(NP) route (original implementation).
         */
        bool recordSequence (const editPathCordinates& v) {
            sequence_const_iter x(A.begin());
            sequence_const_iter y(B.begin());
            long long           x_idx,  y_idx;  // line number for Unified Format
            long long           px_idx, py_idx; // cordinates
            bool                complete = false;
            x_idx  = y_idx  = 1;
            px_idx = py_idx = 0;
            for (size_t i=v.size()-1;!complete;--i) {
                while(px_idx < v[i].x || py_idx < v[i].y) {
                    if (v[i].y - v[i].x > py_idx - px_idx) {
                        if (!wasSwapped()) {
                            ses.addSequence(*y, 0, y_idx + oy, SES_ADD);
                        } else {
                            ses.addSequence(*y, y_idx + oy, 0, SES_DELETE);
                        }
                        ++y;
                        ++y_idx;
                        ++py_idx;
                    } else if (v[i].y - v[i].x < py_idx - px_idx) {
                        if (!wasSwapped()) {
                            ses.addSequence(*x, x_idx + ox, 0, SES_DELETE);
                        } else {
                            ses.addSequence(*x, 0, x_idx + ox, SES_ADD);
                        }
                        ++x;
                        ++x_idx;
                        ++px_idx;
                    } else {
                        if (!wasSwapped()) {
                            lcs.addSequence(*x);
                            ses.addSequence(*x, x_idx + ox, y_idx + oy, SES_COMMON);
                        } else {
                            lcs.addSequence(*y);
                            ses.addSequence(*y, y_idx + oy, x_idx + ox, SES_COMMON);
                        }
                        ++x;
                        ++y;
                        ++x_idx;
                        ++y_idx;
                        ++px_idx;
                        ++py_idx;
                    }
                }
                if (i == 0) complete = true;
            }

            if (x_idx > static_cast<long long>(M) && y_idx > static_cast<long long>(N)) {
                // all recording succeeded
            } else {
                // trivial difference
                if (trivialEnabled()) {
                    if (!wasSwapped()) {
                        recordOddSequence(x_idx, M, x, SES_DELETE);
                        recordOddSequence(y_idx, N, y, SES_ADD);
                    } else {
                        recordOddSequence(x_idx, M, x, SES_ADD);
                        recordOddSequence(y_idx, N, y, SES_DELETE);
                    }
                    return true;
                }

                // nontrivial difference: continue ONP on the remaining suffix
                sequence A_(A.begin() + (size_t)x_idx - 1, A.end());
                sequence B_(B.begin() + (size_t)y_idx - 1, B.end());
                A        = A_;
                B        = B_;
                M        = distance(A.begin(), A.end());
                N        = distance(B.begin(), B.end());
                delta    = N - M;
                offset   = M + 1;
                ox       = x_idx - 1;
                oy       = y_idx - 1;
                return false;
            }
            return true;
        }

        /**
         * record odd sequence in SES
         */
        void inline recordOddSequence (long long idx, long long length, sequence_const_iter it, const edit_t et) {
            while(idx < length){
                ses.addSequence(*it, idx, 0, et);
                ++it;
                ++idx;
                ++editDistance;
            }
            ses.addSequence(*it, idx, 0, et);
            ++editDistance;
        }

        /* -----------------------------------------------------------------
         * Linear-space Myers divide-and-conquer route.
         *
         * Computes a longest common subsequence in O((M+N)*D) time and
         * O(M+N) scratch space (D is the edit distance), then derives the SES
         * and LCS from the matching points.  Used only when the O(NP) route
         * would exceed its coordinate budget, i.e. large or densely edited
         * inputs.  It always yields a shortest edit script.
         * ----------------------------------------------------------------- */

        struct LcsPoint {
            long long x;
            long long y;
        };

        struct LinearTask {
            bool        isMatch;
            long long   ax, ay;     // subproblem origin (SUB) or match point
            long long   m, n;       // subproblem size (SUB)
        };

        // equality inside a subproblem rooted at (ax, ay)
        bool equalAtRel (long long ax, long long ay, long long rx, long long ry) const {
            return equalAt(ax + rx, ay + ry);
        }

        // find a middle snake of subproblem A[ax..ax+m-1], B[ay..ay+n-1].
        // dcap is an upper bound on this subproblem's edit distance.  Vf and Vr
        // are reusable scratch arrays owned by the caller so only the largest
        // required size is ever allocated across the whole divide-and-conquer.
        bool myersMiddle (long long ax, long long ay, long long m, long long n,
                          long long dcap,
                          vector<long long>& Vf, vector<long long>& Vr,
                          LcsPoint& start, LcsPoint& end) {
            const long long delta = n - m;
            const bool      odd   = (delta & 1) != 0;
            // furthest-reaching paths only reach diagonals |k| <= D, and D never
            // exceeds dcap/2, so size the working arrays by the distance bound
            // rather than the full sequence length.
            const long long fullD = (m + n) / 2 + 1;
            const long long Dmax  = fullD < dcap / 2 + 1 ? fullD : dcap / 2 + 1;
            const long long off   = Dmax + 2;
            const long long SZ    = 2 * off + 2;
            Vf.assign((size_t)SZ, -1);
            Vr.assign((size_t)SZ, -1);

            const comparator& c = cmp;
            const bool sw = swapped;
            const sequence& sA = A;
            const sequence& sB = B;
            // equality on the point-mirrored subproblem for the reverse pass
            auto eqRev = [&](long long i, long long j) -> bool {
                long long gx = ax + (m - 1 - i);
                long long gy = ay + (n - 1 - j);
                return sw ? c.impl(sB[(size_t)gy], sA[(size_t)gx])
                          : c.impl(sA[(size_t)gx], sB[(size_t)gy]);
            };
            auto fwdEq = [&](long long i, long long j) -> bool {
                long long gx = ax + i, gy = ay + j;
                return sw ? c.impl(sB[(size_t)gy], sA[(size_t)gx])
                          : c.impl(sA[(size_t)gx], sB[(size_t)gy]);
            };

            for (long long D = 0; D <= Dmax; ++D) {
                // forward furthest reaching paths
                for (long long k = -D; k <= D; k += 2) {
                    LcsPoint edge, sn;
                    long long x = myersStepLocal(fwdEq, m, n, Vf, off, D, k, edge, sn);
                    if (odd && D >= 1) {
                        long long kp = -delta - k;           // mirrored diagonal
                        if (kp >= -(D-1) && kp <= D-1) {
                            long long xp = Vr[kp+off];
                            if (xp >= 0) {
                                long long yp = xp - kp;
                                long long px = m - xp, py = n - yp;   // point mirror
                                if (px >= 0 && py >= 0 && px <= m && py <= n &&
                                    sn.x <= m && sn.y <= n && x >= px) {
                                    start = edge; end = sn;
                                    return true;
                                }
                            }
                        }
                    }
                }
                // reverse furthest reaching paths (forward step on mirror)
                for (long long kp = -D; kp <= D; kp += 2) {
                    LcsPoint edge, sn;
                    myersStepLocal(eqRev, m, n, Vr, off, D, kp, edge, sn);
                    if (!odd) {
                        long long k = -delta - kp;
                        if (k >= -D && k <= D) {
                            long long xf = Vf[k+off];
                            long long px = m - sn.x, py = n - sn.y;
                            if (xf >= 0 && px >= 0 && py >= 0 && px <= m && py <= n &&
                                xf <= m && xf >= px) {
                                start.x = m - sn.x; start.y = n - sn.y;
                                end.x   = m - edge.x; end.y = n - edge.y;
                                return true;
                            }
                        }
                    }
                }
            }
            return false;
        }

        template <typename Eq>
        static long long myersStepLocal (const Eq& e, long long m, long long n,
                                         vector<long long>& V, long long off,
                                         long long D, long long k,
                                         LcsPoint& edge, LcsPoint& snakeEnd) {
            long long x;
            if (k == -D || (k != D && V[k-1+off] < V[k+1+off])) {
                x = V[k+1+off];
            } else {
                x = V[k-1+off] + 1;
            }
            if (x < 0) x = 0;
            long long y = x - k;
            edge.x = x; edge.y = y;
            while (x < m && y < n && e(x, y)) { ++x; ++y; }
            snakeEnd.x = x; snakeEnd.y = y;
            V[k+off] = x;
            return x;
        }

        // DP LCS for small subproblems; appends global match points.
        void lcsDp (long long ax, long long ay, long long m, long long n,
                    vector<LcsPoint>& out) const {
            vector<vector<long long> > L((size_t)m+1, vector<long long>((size_t)n+1, 0));
            for (long long i = 1; i <= m; ++i) {
                for (long long j = 1; j <= n; ++j) {
                    if (equalAtRel(ax, ay, i-1, j-1)) {
                        L[(size_t)i][(size_t)j] = L[(size_t)i-1][(size_t)j-1] + 1;
                    } else {
                        L[(size_t)i][(size_t)j] =
                            max(L[(size_t)i-1][(size_t)j], L[(size_t)i][(size_t)j-1]);
                    }
                }
            }
            long long i = m, j = n;
            vector<LcsPoint> rev;
            while (i > 0 && j > 0) {
                if (equalAtRel(ax, ay, i-1, j-1)) {
                    rev.push_back(LcsPoint{ax + i - 1, ay + j - 1});
                    --i; --j;
                } else if (L[(size_t)i-1][(size_t)j] >= L[(size_t)i][(size_t)j-1]) {
                    --i;
                } else {
                    --j;
                }
            }
            for (typename vector<LcsPoint>::reverse_iterator it = rev.rbegin();
                 it != rev.rend(); ++it) {
                out.push_back(*it);
            }
        }

        // compute the full LCS as ordered global match points using an explicit
        // work stack so recursion depth cannot blow the call stack.
        void computeLcsLinear (vector<LcsPoint>& matches, long long dcap) {
            matches.reserve((M < N ? (size_t)M : (size_t)N));
            // One pair of scratch arrays sized for the (largest) root subproblem;
            // every deeper divide-and-conquer step reuses them.
            const long long rootFullD = ((long long)M + (long long)N) / 2 + 1;
            const long long rootDmax  = rootFullD < dcap / 2 + 1 ? rootFullD : dcap / 2 + 1;
            const long long rootSZ    = 2 * (rootDmax + 2) + 2;
            vector<long long> Vf((size_t)rootSZ, -1);
            vector<long long> Vr((size_t)rootSZ, -1);
            vector<LinearTask> stack;
            stack.reserve(64);
            stack.push_back(LinearTask{false, 0, 0, (long long)M, (long long)N});
            const long long DP_LIMIT = 256;
            while (!stack.empty()) {
                LinearTask t = stack.back();
                stack.pop_back();
                if (t.isMatch) {
                    matches.push_back(LcsPoint{t.ax, t.ay});
                    continue;
                }
                long long ax = t.ax, ay = t.ay, m = t.m, n = t.n;
                if (m == 0 || n == 0) continue;
                if (m * n <= DP_LIMIT) {
                    lcsDp(ax, ay, m, n, matches);
                    continue;
                }
                // strip common prefix
                long long p = 0;
                while (p < m && p < n && equalAtRel(ax, ay, p, p)) ++p;
                for (long long q = 0; q < p; ++q) {
                    matches.push_back(LcsPoint{ax + q, ay + q});
                }
                ax += p; ay += p; m -= p; n -= p;
                if (m == 0 || n == 0) continue;
                // strip common suffix (emitted only after the inner core)
                long long s = 0;
                while (s < m && s < n &&
                       equalAtRel(ax, ay, m - 1 - s, n - 1 - s)) ++s;
                long long im = m - s, in = n - s;
                if (im == 0 || in == 0) {
                    for (long long q = 0; q < s; ++q) {
                        matches.push_back(LcsPoint{ax + im + q, ay + in + q});
                    }
                    continue;
                }
                LcsPoint ms, me;
                // the global distance bounds every subproblem's distance; the
                // min inside myersMiddle also caps by the subproblem's own size.
                if (!myersMiddle(ax, ay, im, in, dcap, Vf, Vr, ms, me)) {
                    // should be unreachable; fall back to a direct DP solve
                    lcsDp(ax, ay, m, n, matches);
                    continue;
                }
                // push in reverse execution order: suffix, right core, snake, left core
                for (long long q = s - 1; q >= 0; --q) {
                    stack.push_back(LinearTask{true, ax + im + q, ay + in + q, 0, 0});
                }
                stack.push_back(LinearTask{false, ax + me.x, ay + me.y, im - me.x, in - me.y});
                for (long long q = (me.x - ms.x) - 1; q >= 0; --q) {
                    stack.push_back(LinearTask{true, ax + ms.x + q, ay + ms.y + q, 0, 0});
                }
                stack.push_back(LinearTask{false, ax, ay, ms.x, ms.y});
            }
        }

        void composeLinear (long long dcap) {
            vector<LcsPoint> matches;
            computeLcsLinear(matches, dcap);

            // final sizes are known exactly, so pre-size the retained result
            // containers to avoid geometric reallocation transients.
            ses.reserve((size_t)M + (size_t)N - matches.size());
            lcs.reserve(matches.size());

            long long x = 0, y = 0;
            for (size_t i = 0; i < matches.size(); ++i) {
                long long mx = matches[i].x;
                long long my = matches[i].y;
                // elements skipped by both sequences before this match
                while (x < mx) {
                    emitLinear(x, y, true);    // A-only element
                    ++x;
                }
                while (y < my) {
                    emitLinear(x, y, false);   // B-only element
                    ++y;
                }
                // common element
                if (!wasSwapped()) {
                    lcs.addSequence(A[(size_t)x]);
                    ses.addSequence(A[(size_t)x], x + 1, y + 1, SES_COMMON);
                } else {
                    lcs.addSequence(B[(size_t)y]);
                    ses.addSequence(B[(size_t)y], y + 1, x + 1, SES_COMMON);
                }
                ++x; ++y;
            }
            // trailing elements
            while (x < (long long)M) { emitLinear(x, y, true); ++x; }
            while (y < (long long)N) { emitLinear(x, y, false); ++y; }

            editDistance = static_cast<long long>(M + N) -
                           2 * static_cast<long long>(matches.size());
        }

        // emit one non-matching element.  fromA true -> stored A (x) element,
        // otherwise stored B (y) element; swap handling mirrors recordSequence.
        void emitLinear (long long x, long long y, bool fromA) {
            if (fromA) {
                if (!wasSwapped()) {
                    ses.addSequence(A[(size_t)x], x + 1, 0, SES_DELETE);
                } else {
                    ses.addSequence(A[(size_t)x], 0, x + 1, SES_ADD);
                }
            } else {
                if (!wasSwapped()) {
                    ses.addSequence(B[(size_t)y], 0, y + 1, SES_ADD);
                } else {
                    ses.addSequence(B[(size_t)y], y + 1, 0, SES_DELETE);
                }
            }
        }

        /**
         * join SES vectors
         */
        void inline joinSesVec (sesElemVec& s1, sesElemVec& s2) const {
            if (!s2.empty()) {
                for (sesElemVec_iter vit=s2.begin();vit!=s2.end();++vit) {
                    s1.push_back(*vit);
                }
            }
        }

        /**
         * check if the sequences have been swapped
         */
        bool inline wasSwapped () const {
            return swapped;
        }

    };
}

#endif // DTL_DIFF_H
