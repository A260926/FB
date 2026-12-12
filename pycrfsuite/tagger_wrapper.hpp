#ifndef TAGGER_WRAPPER_H
#define TAGGER_WRAPPER_H 1

#include <stdio.h>
#include <errno.h>
#include <stddef.h>
#include <stdexcept>
#include <vector>
#include <crfsuite.h>
#include "crfsuite_api.hpp"


namespace CRFSuiteWrapper
{

/**
* A wrapper around CRFSuite::Tagger that allows to call 'dump' method
* from Python and to stream item features straight into the tagger
* without building intermediate ItemSequence/instance structures.
*/
class Tagger : public CRFSuite::Tagger
{
protected:
    /** Attribute dictionary of the opened model, cached for the
        duration of a begin_set/end_set streaming session. */
    crfsuite_dictionary_t* stream_attrs;

    /** Per-item buffers: attribute ids/weights are collected while a
        token is streamed and handed to the C tagger in one call by
        flush_item(), avoiding a cross-language call per attribute. */
    std::vector<int> pending_aids;
    std::vector<double> pending_values;

    void require_opened()
    {
        if (model == NULL || tagger == NULL) {
            throw std::invalid_argument("The tagger is not opened");
        }
    }

public:
    Tagger() : CRFSuite::Tagger(), stream_attrs(NULL)
    {
        pending_aids.reserve(32);
        pending_values.reserve(32);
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
    * Begin streaming an instance of num_items items.
    * State scores are accumulated with set_named_attribute() calls,
    * grouped per token and flushed with flush_item(); the session
    * must be closed with end_set(), or discarded with abort_set()
    * (e.g. when a Python exception was raised).
    */
    void begin_set(int num_items)
    {
        require_opened();

        if (model->get_attrs(model, &stream_attrs)) {
            stream_attrs = NULL;
            throw std::runtime_error(
                "Failed to obtain the dictionary interface for attributes");
        }

        int ret = crfsuite_tagger_begin_set(tagger, num_items);
        if (ret != 0) {
            stream_attrs = NULL;
            throw std::runtime_error("Failed to set the instance to the tagger.");
        }
        pending_aids.clear();
        pending_values.clear();
    }

    /**
    * Buffer one named attribute for the token currently being streamed.
    * Attribute names unknown to the model are ignored.
    */
    void set_named_attribute(int t, const std::string& attr, double value)
    {
        int aid = stream_attrs->to_id(stream_attrs, attr.c_str());
        if (aid >= 0) {
            pending_aids.push_back(aid);
            pending_values.push_back(value);
        }
    }

    /**
    * Flush the buffered attributes of token t into the C tagger.
    */
    void flush_item(int t)
    {
        if (pending_aids.empty()) {
            return;
        }
        int ret = crfsuite_tagger_set_item(
            tagger, t,
            pending_aids.data(), pending_values.data(),
            (int)pending_aids.size());
        pending_aids.clear();
        pending_values.clear();
        if (ret != 0) {
            throw std::runtime_error("Failed to accumulate an attribute.");
        }
    }

    /**
    * Finish a streaming session.
    */
    void end_set()
    {
        int ret = crfsuite_tagger_end_set(tagger);
        stream_attrs = NULL;
        pending_aids.clear();
        pending_values.clear();
        if (ret != 0) {
            throw std::runtime_error("Failed to set the instance to the tagger.");
        }
    }

    /**
    * Discard a streaming session after an error. The tagger stays
    * usable: the next begin_set() resets the state scores.
    */
    void abort_set()
    {
        stream_attrs = NULL;
        pending_aids.clear();
        pending_values.clear();
    }
};

}
#endif
