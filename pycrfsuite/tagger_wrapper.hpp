#ifndef TAGGER_WRAPPER_H
#define TAGGER_WRAPPER_H 1

#include <Python.h>

#include <stdint.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <stdexcept>
#include <string>
#include <vector>
#include "crfsuite_api.hpp"

/* Internal streaming hooks implemented by crf1d_tag.c. */
extern "C" {
int crf1dt_stream_begin(crfsuite_tagger_t* tagger, int num_items);
int crf1dt_stream_end(crfsuite_tagger_t* tagger);
floatval_t* crf1dt_stream_state(crfsuite_tagger_t* tagger, int t);
const int* crf1dt_attr_index(crfsuite_tagger_t* tagger,
                             const int** dst, const floatval_t** weight);
int crf1dt_num_attrs(crfsuite_tagger_t* tagger);
}


namespace CRFSuiteWrapper
{

/**
* A wrapper around CRFSuite::Tagger that allows to call 'dump' method
* from Python, and that can be fed an item sequence one item at a time.
*/
class Tagger : public CRFSuite::Tagger
{
    /* Cached attribute dictionary of the currently open model.
       It is owned by the model and must not be released; it is only
       invalidated when the model is closed or reopened. */
    crfsuite_dictionary_t *stream_attrs;

    /* Scratch buffer for keys longer than the on-stack 256 bytes. */
    std::string longbuf;

    /*
     * Memoised attribute-name -> id lookups.
     *
     * cqdb hashes the whole key for every attribute of every token; for the
     * short, highly repetitive feature names used by NER taggers that is
     * pure overhead.  This is a small open-addressing hash table that keeps
     * the key bytes in one contiguous arena, so a hit does not allocate.
     * It is dropped when the model is closed or reopened.
     */
    std::vector<std::string> key_arena;
    std::vector<int> slot_aid;       /* -2 = empty, else attribute id */
    std::vector<int> slot_key;       /* index into key_arena */
    std::vector<uint64_t> slot_hash; /* full hash, to skip most memcmps */
    size_t cache_mask;

    void cache_reset(size_t capacity)
    {
        size_t cap = 1;
        while (cap < capacity) {
            cap <<= 1;
        }
        key_arena.clear();
        key_arena.reserve(cap);
        slot_aid.assign(cap, -2);
        slot_key.assign(cap, -1);
        slot_hash.assign(cap, 0);
        cache_mask = cap - 1;
    }

    static uint64_t hash_bytes(const char* data, size_t len)
    {
        /*
         * Word-at-a-time mix (based on Jenkins' hashlittle).  Short feature
         * names are hashed for every attribute, so this is on the hot path;
         * it is considerably faster than a byte-wise FNV loop.
         */
        uint32_t a, b, c;
        a = b = c = 0xdeadbeefu + ((uint32_t)len << 2) + 0x9e3779b9u;

        while (len > 12) {
            a += (uint32_t)(unsigned char)data[0]
               | ((uint32_t)(unsigned char)data[1] << 8)
               | ((uint32_t)(unsigned char)data[2] << 16)
               | ((uint32_t)(unsigned char)data[3] << 24);
            b += (uint32_t)(unsigned char)data[4]
               | ((uint32_t)(unsigned char)data[5] << 8)
               | ((uint32_t)(unsigned char)data[6] << 16)
               | ((uint32_t)(unsigned char)data[7] << 24);
            c += (uint32_t)(unsigned char)data[8]
               | ((uint32_t)(unsigned char)data[9] << 8)
               | ((uint32_t)(unsigned char)data[10] << 16)
               | ((uint32_t)(unsigned char)data[11] << 24);
            /* mix */
            a -= c; a ^= (c << 4) | (c >> 28); c += b;
            b -= a; b ^= (a << 6) | (a >> 26); a += c;
            c -= b; c ^= (b << 8) | (b >> 24); b += a;
            a -= c; a ^= (c << 16) | (c >> 16); c += b;
            b -= a; b ^= (a << 19) | (a >> 13); a += c;
            c -= b; c ^= (b << 4) | (b >> 28); b += a;
            data += 12;
            len -= 12;
        }

        switch (len) {
            case 12: c += ((uint32_t)(unsigned char)data[11]) << 24; /* fallthrough */
            case 11: c += ((uint32_t)(unsigned char)data[10]) << 16; /* fallthrough */
            case 10: c += ((uint32_t)(unsigned char)data[9]) << 8;   /* fallthrough */
            case  9: c += (uint32_t)(unsigned char)data[8];          /* fallthrough */
            case  8: b += ((uint32_t)(unsigned char)data[7]) << 24;  /* fallthrough */
            case  7: b += ((uint32_t)(unsigned char)data[6]) << 16;  /* fallthrough */
            case  6: b += ((uint32_t)(unsigned char)data[5]) << 8;   /* fallthrough */
            case  5: b += (uint32_t)(unsigned char)data[4];          /* fallthrough */
            case  4: a += ((uint32_t)(unsigned char)data[3]) << 24;  /* fallthrough */
            case  3: a += ((uint32_t)(unsigned char)data[2]) << 16;  /* fallthrough */
            case  2: a += ((uint32_t)(unsigned char)data[1]) << 8;   /* fallthrough */
            case  1: a += (uint32_t)(unsigned char)data[0];
        }

        /* final mix */
        c ^= b; c -= (b << 14) | (b >> 18);
        a ^= c; a -= (c << 11) | (c >> 21);
        b ^= a; b -= (a << 25) | (a >> 7);
        c ^= b; c -= (b << 16) | (b >> 16);
        a ^= c; a -= (c << 4) | (c >> 28);
        b ^= a; b -= (a << 14) | (a >> 18);
        c ^= b; c -= (b << 24) | (b >> 8);

        return ((uint64_t)c << 32) | b;
    }

    inline int lookup_aid(const char* data, size_t len)
    {
        uint64_t h = hash_bytes(data, len);
        size_t i = (size_t)h & cache_mask;
        for (size_t probes = 0; probes <= cache_mask; ++probes) {
            int aid = slot_aid[i];
            if (aid == -2) {
                break;               /* not cached */
            }
            if (slot_hash[i] == h) {
                const std::string& k = key_arena[slot_key[i]];
                if (k.size() == len && memcmp(k.data(), data, len) == 0) {
                    return aid;
                }
            }
            i = (i + 1) & cache_mask;
        }

        /* cqdb_to_id expects a NUL-terminated string; the caller keeps a
           spare byte after `len` so we can terminate in place. */
        char* p = const_cast<char*>(data);
        char saved = p[len];
        p[len] = '\0';
        int aid = stream_attrs->to_id(stream_attrs, p);
        p[len] = saved;
        if ((key_arena.size() + 1) * 2 > cache_mask + 1) {
            /* Keep the load factor below 1/2 so probing stays short. */
            std::vector<std::string> old = key_arena;
            std::vector<int> olda = slot_aid;
            std::vector<int> oldk = slot_key;
            std::vector<uint64_t> oldh = slot_hash;
            cache_reset((cache_mask + 1) * 2);
            for (size_t j = 0; j < olda.size(); ++j) {
                if (olda[j] != -2) {
                    const std::string& k = old[oldk[j]];
                    uint64_t hh = oldh[j];
                    size_t p = (size_t)hh & cache_mask;
                    while (slot_aid[p] != -2) {
                        p = (p + 1) & cache_mask;
                    }
                    slot_aid[p] = olda[j];
                    slot_key[p] = (int)key_arena.size();
                    slot_hash[p] = hh;
                    key_arena.push_back(k);
                }
            }
            /* recompute insertion slot for the new key */
            i = (size_t)h & cache_mask;
            while (slot_aid[i] != -2) {
                i = (i + 1) & cache_mask;
            }
        }
        slot_aid[i] = aid;
        slot_key[i] = (int)key_arena.size();
        slot_hash[i] = h;
        key_arena.push_back(std::string(data, len));
        return aid;
    }

    /*
     * The attribute index and the current item's state vector are fetched
     * once per item; feed_attr() then accumulates in place, so a token
     * costs no function call per attribute.
     */
    const int* attr_offset;
    const int* attr_dst;
    const floatval_t* attr_weight;
    int num_attrs;
    floatval_t* cur_state;

    void item_begin(int t)
    {
        cur_state = crf1dt_stream_state(tagger, t);
    }

    inline void item_add(int aid, floatval_t value)
    {
        int k;
        if (aid < 0 || aid >= num_attrs || cur_state == NULL) {
            return;
        }
        for (k = attr_offset[aid]; k < attr_offset[aid + 1]; ++k) {
            cur_state[attr_dst[k]] += attr_weight[k] * value;
        }
    }

    int feed_item(int t, PyObject* x, const char* prefix, Py_ssize_t prefix_len)
    {
        PyObject *key, *value;
        Py_ssize_t pos = 0;
        int is_dict = PyDict_Check(x);
        int rc = 0;

        if (is_dict) {
            while (PyDict_Next(x, &pos, &key, &value)) {
                rc = feed_attr(t, key, value, prefix, prefix_len);
                if (rc != 0) {
                    return rc;
                }
            }
        } else {
            PyObject* iter = PyObject_GetIter(x);
            if (iter == NULL) {
                return -1;
            }
            PyObject* item;
            while ((item = PyIter_Next(iter)) != NULL) {
                rc = feed_attr(t, item, NULL, prefix, prefix_len);
                Py_DECREF(item);
                if (rc != 0) {
                    Py_DECREF(iter);
                    return rc;
                }
            }
            Py_DECREF(iter);
            if (PyErr_Occurred()) {
                return -1;
            }
        }
        return 0;
    }

    inline int feed_attr(int t, PyObject* key, PyObject* value_in,
                  const char* prefix, Py_ssize_t prefix_len)
    {
        /* Build the full key as prefix + SEP + key in a stack buffer.
           One spare byte is always reserved at buf[n] for the NUL that
           cqdb's lookup needs. */
        const char* keydata = NULL;
        Py_ssize_t keylen = 0;
        char stackbuf[256];
        char* buf = stackbuf;

        if (PyUnicode_Check(key)) {
            /* This caches the UTF-8 representation on the str object; no
               temporary bytes object is allocated. */
            keydata = PyUnicode_AsUTF8AndSize(key, &keylen);
            if (keydata == NULL) {
                return -1;
            }
        } else if (PyBytes_Check(key)) {
            keydata = PyBytes_AS_STRING(key);
            keylen = PyBytes_GET_SIZE(key);
        } else {
            PyErr_SetString(PyExc_TypeError, "expected string or bytes attribute key");
            return -1;
        }

        Py_ssize_t need = prefix_len + (prefix_len > 0 ? 1 : 0) + keylen;
        if (need + 1 > (Py_ssize_t)sizeof(stackbuf)) {
            longbuf.resize((size_t)need + 1);
            buf = &longbuf[0];
        }
        Py_ssize_t n = 0;
        if (prefix_len > 0) {
            memcpy(buf, prefix, (size_t)prefix_len);
            n = prefix_len;
            buf[n++] = ':';
        }
        if (keylen > 0) {
            memcpy(buf + n, keydata, (size_t)keylen);
            n += keylen;
        }

        if (value_in == NULL) {
            /* plain key from a list/set: weight 1.0 */
            int aid = lookup_aid(buf, (size_t)n);
            if (0 <= aid) {
                item_add(aid, 1.0);
            }
            return 0;
        }

        if (PyUnicode_Check(value_in) || PyBytes_Check(value_in)) {
            const char* vdata;
            Py_ssize_t vlen;
            if (PyUnicode_Check(value_in)) {
                vdata = PyUnicode_AsUTF8AndSize(value_in, &vlen);
                if (vdata == NULL) return -1;
            } else {
                vdata = PyBytes_AS_STRING(value_in);
                vlen = PyBytes_GET_SIZE(value_in);
            }
            if (n + 1 + vlen + 1 > (Py_ssize_t)sizeof(stackbuf)) {
                /* Grow into the shared scratch buffer, keeping the spare
                   byte for the terminator. */
                longbuf.resize((size_t)(n + 1 + vlen + 1));
                memcpy(&longbuf[0], buf, (size_t)n);
                longbuf[n++] = ':';
                memcpy(&longbuf[0] + n, vdata, (size_t)vlen);
                n += vlen;
                buf = &longbuf[0];
            } else {
                buf[n++] = ':';
                memcpy(buf + n, vdata, (size_t)vlen);
                n += vlen;
            }
            int aid = lookup_aid(buf, (size_t)n);
            if (0 <= aid) {
                item_add(aid, 1.0);
            }
            return 0;
        }

        if (PyDict_Check(value_in) || PyList_Check(value_in) || PySet_Check(value_in)) {
            /* nested: recurse with a private copy of the current key as prefix */
            std::string prefix_copy(buf, (size_t)n);
            return feed_item(t, value_in, prefix_copy.data(), (Py_ssize_t)prefix_copy.size());
        }

        /* Fast path for the most common value types (bool / float). */
        double c_value;
        if (value_in == Py_True) {
            c_value = 1.0;
        } else if (value_in == Py_False) {
            c_value = 0.0;
        } else {
            c_value = PyFloat_AsDouble(value_in);
            if (c_value == -1.0 && PyErr_Occurred()) {
                return -1;
            }
        }

        int aid = lookup_aid(buf, (size_t)n);
        if (0 <= aid) {
            item_add(aid, (floatval_t)c_value);
        }
        return 0;
    }

public:
    Tagger() : stream_attrs(NULL), attr_offset(NULL), attr_dst(NULL),
               attr_weight(NULL), num_attrs(-1), cur_state(NULL)
    {
        cache_reset(1024);
    }

    ~Tagger()
    {
        stream_attrs = NULL;
    }

    bool open(const std::string& name)
    {
        stream_attrs = NULL;
        cache_reset(1024);
        return CRFSuite::Tagger::open(name);
    }

    bool open(const void* data, std::size_t size)
    {
        stream_attrs = NULL;
        cache_reset(1024);
        return CRFSuite::Tagger::open(data, size);
    }

    void close()
    {
        stream_attrs = NULL;
        cache_reset(1024);
        CRFSuite::Tagger::close();
    }

    void dump(int fileno)
    {
        if (model == NULL) {
            throw std::runtime_error("Tagger is closed");
        }

        FILE* file = fdopen(fileno, "w");
        if (!file){
            throw std::runtime_error("Can't open file");
        }

        model->dump(model, file);

        if (fclose(file)){
            throw std::runtime_error("Can't close file");
        };
    }

    /**
     * Feed a complete Python item sequence to the tagger.
     *
     * Each item is converted and scored in place, so only the T x L state
     * matrix (plus the individual attributes of the current item) is kept
     * alive.  That keeps the peak memory of a long document low and skips
     * the intermediate ItemSequence / crfsuite_instance_t entirely.
     */
    void set_pyseq(PyObject* pyseq)
    {
        Py_ssize_t n, t;
        PyObject* seq = pyseq;
        int owned = 0;

        if (model == NULL || tagger == NULL) {
            throw std::invalid_argument("The tagger is not opened");
        }
        if (stream_attrs == NULL) {
            int ret = model->get_attrs(model, &stream_attrs);
            if (ret) {
                throw std::runtime_error("Failed to obtain the dictionary interface for attributes");
            }
        }

        if (!PyList_CheckExact(seq) && !PyTuple_CheckExact(seq)) {
            seq = PySequence_Fast(pyseq, "xseq must be a sequence");
            if (seq == NULL) {
                /* A Python exception (TypeError) is already set. */
                throw std::runtime_error("xseq must be a sequence");
            }
            owned = 1;
        }
        n = PySequence_Fast_GET_SIZE(seq);

        if (crf1dt_stream_begin(tagger, (int)n)) {
            if (owned) Py_DECREF(seq);
            throw std::runtime_error("Failed to set the instance to the tagger.");
        }
        num_attrs = crf1dt_num_attrs(tagger);
        attr_offset = crf1dt_attr_index(tagger, &attr_dst, &attr_weight);
        if (num_attrs < 0 || attr_offset == NULL) {
            crf1dt_stream_end(tagger);
            if (owned) Py_DECREF(seq);
            throw std::runtime_error("Failed to set the instance to the tagger.");
        }

        for (t = 0; t < n; ++t) {
            PyObject* item = PySequence_Fast_GET_ITEM(seq, t);
            item_begin((int)t);
            if (feed_item((int)t, item, NULL, 0) != 0) {
                crf1dt_stream_end(tagger);
                if (owned) Py_DECREF(seq);
                /* A Python exception is already set by feed_item. */
                throw std::runtime_error("failed to convert item sequence");
            }
        }

        crf1dt_stream_end(tagger);
        if (owned) Py_DECREF(seq);
    }
};

}
#endif

