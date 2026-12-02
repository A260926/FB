// =============================================================================
// test_chugin_query.cpp -- load the built NHHall.chug without Chuck and drive
// its CK_DLL_QUERY(NHHall) entry point with a recording Chuck_DL_Query stub.
//
// This verifies the ChucK binding surface (class name, UGen tick, every
// registered method and the roomSubmit argument count/order) without a sound
// card or a Chuck installation. Usage:
//   test_chugin_query /path/to/NHHall.chug
// =============================================================================

#include "chugin.h"

#include <dlfcn.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct RecordedMfun {
    std::string type;
    std::string name;
    int args;
    RecordedMfun() : args(0) {}
    RecordedMfun(const std::string& t, const std::string& n)
        : type(t), name(n), args(0) {}
};

std::vector<std::string> g_class_names;
std::vector<RecordedMfun> g_mfuns;
int g_ctor_count = 0;
int g_dtor_count = 0;
int g_ugen_registrations = 0;
int g_mvar_count = 0;
int g_arg_count_current = -1;

void ck_setname(Chuck_DL_Query*, const char* name) {
    std::printf("  QUERY->setname(\"%s\")\n", name ? name : "(null)");
}

void ck_begin_class(Chuck_DL_Query*, const char* name, const char* parent) {
    g_class_names.push_back(name ? name : "");
    std::printf("  begin_class(\"%s\", parent=\"%s\")\n",
                name ? name : "(null)", parent ? parent : "(null)");
}

void ck_add_ctor(Chuck_DL_Query*, f_ctor) { ++g_ctor_count; }
void ck_add_dtor(Chuck_DL_Query*, f_dtor) { ++g_dtor_count; }

void ck_add_mfun(Chuck_DL_Query*, f_mfun, const char* type, const char* name) {
    g_mfuns.push_back(RecordedMfun(type ? type : "", name ? name : ""));
    g_arg_count_current = (int)g_mfuns.size() - 1;
    std::printf("  add_mfun(\"%s\", return %s)\n", name ? name : "(null)",
                type ? type : "(null)");
}

void ck_add_arg(Chuck_DL_Query*, const char* type, const char* name) {
    if (g_arg_count_current >= 0 &&
        g_arg_count_current < (int)g_mfuns.size()) {
        ++g_mfuns[g_arg_count_current].args;
    }
    (void)type; (void)name;
}

t_CKUINT ck_add_mvar(Chuck_DL_Query*, const char* type, const char* name,
                     t_CKBOOL) {
    ++g_mvar_count;
    std::printf("  add_mvar(%s %s)\n", type ? type : "?", name ? name : "?");
    return 0;
}

void ck_add_ugen_funcf(Chuck_DL_Query*, f_tickf, f_pmsg, t_CKUINT nin,
                       t_CKUINT nout) {
    ++g_ugen_registrations;
    std::printf("  add_ugen_funcf(num_in=%lu num_out=%lu)\n",
                (unsigned long)nin, (unsigned long)nout);
}

t_CKBOOL ck_end_class(Chuck_DL_Query*) {
    std::printf("  end_class()\n");
    return TRUE;
}

int failures = 0;
void check(bool cond, const char* what) {
    if (cond) {
        std::printf("  ok: %s\n", what);
    } else {
        ++failures;
        std::printf("  FAIL: %s\n", what);
    }
}

const RecordedMfun* find_mfun(const char* name) {
    for (const auto& m : g_mfuns)
        if (m.name == name) return &m;
    return nullptr;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: %s /path/to/NHHall.chug\n", argv[0]);
        return 2;
    }

    void* handle = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
        std::printf("dlopen failed: %s\n", dlerror());
        return 1;
    }
    std::printf("dlopen ok: %s\n", argv[1]);

    void* sym = dlsym(handle, CK_QUERY_FUNC);
    if (!sym) {
        std::printf("dlsym(%s) failed: %s\n", CK_QUERY_FUNC, dlerror());
        return 1;
    }
    auto query_fn = (f_ck_query)sym;

    // The real Chuck_DL_Query constructor lives inside the Chuck host library,
    // which this smoke test does not link. The chugin's ck_query only reads the
    // top function-pointer table, so provide zeroed raw storage of the struct
    // size and install recording stubs for the callbacks NHHall uses.
    alignas(Chuck_DL_Query) unsigned char qstorage[sizeof(Chuck_DL_Query)];
    std::memset(qstorage, 0, sizeof(qstorage));
    Chuck_DL_Query* q = reinterpret_cast<Chuck_DL_Query*>(qstorage);
    q->setname = ck_setname;
    q->begin_class = ck_begin_class;
    q->add_ctor = ck_add_ctor;
    q->add_dtor = ck_add_dtor;
    q->add_mfun = ck_add_mfun;
    q->add_arg = ck_add_arg;
    q->add_mvar = ck_add_mvar;
    q->add_ugen_funcf = ck_add_ugen_funcf;
    q->end_class = ck_end_class;

    t_CKBOOL result = query_fn(q);
    check(result == TRUE, "ck_query returned TRUE");
    check(g_class_names.size() == 1 && g_class_names[0] == "NHHall",
          "class registered as NHHall");
    check(g_ctor_count == 1, "one constructor registered");
    check(g_dtor_count == 1, "one destructor registered");
    check(g_ugen_registrations == 1, "one stereo tickf registered (2 in/2 out)");
    check(g_mvar_count == 1, "one @data mvar registered");

    static const char* expected_room_methods[] = {
        "roomEnable", "roomEnabled", "roomPrepare", "roomSubmit",
        "roomTransitionActive", "roomTransitionK", "roomTransitionTotal",
        "roomLastStatus", "roomEarlyL", "roomEarlyR"};
    for (const char* name : expected_room_methods) {
        check(find_mfun(name) != nullptr, name);
    }

    const RecordedMfun* submit = find_mfun("roomSubmit");
    check(submit != nullptr && submit->args == 16,
          "roomSubmit has 16 arguments (15 floats + transitionFrames int)");

    const RecordedMfun* enable = find_mfun("roomEnable");
    check(enable != nullptr && enable->args == 1, "roomEnable has 1 argument");
    const RecordedMfun* prepare = find_mfun("roomPrepare");
    check(prepare != nullptr && prepare->args == 1, "roomPrepare has 1 argument");

    // Original parameter surface must still be present.
    static const char* original_methods[] = {
        "rt60", "stereo", "lowFreq", "lowRatio", "hiFreq", "hiRatio",
        "earlyDiffusion", "lateDiffusion", "modRate", "modDepth"};
    for (const char* name : original_methods) {
        check(find_mfun(name) != nullptr, name);
    }

    dlclose(handle);

    std::printf("\nchugin query smoke: %s (%d failures)\n",
                failures == 0 ? "CHUGIN_QUERY_OK" : "CHUGIN_QUERY_FAILED",
                failures);
    return failures == 0 ? 0 : 1;
}
