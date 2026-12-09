// iccintake: profile intake check.
// Opens each ICC profile from memory, decodes every tag, fetches the info
// strings, asks for every input/output/devicelink LUT, black point and
// PostScript resources (same consumers as fuzzers/fuzzers.c), then builds a
// Lab round trip. Reports per file the tag status, the heap high-water mark
// and the number of profile bytes consumed while decoding.
// Each file is processed in its own child process.
#include "lcms2_plugin.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <signal.h>

CMSAPI cmsPipeline* CMSEXPORT _cmsReadInputLUT(cmsHPROFILE hProfile, cmsUInt32Number Intent);
CMSAPI cmsPipeline* CMSEXPORT _cmsReadOutputLUT(cmsHPROFILE hProfile, cmsUInt32Number Intent);
CMSAPI cmsPipeline* CMSEXPORT _cmsReadDevicelinkLUT(cmsHPROFILE hProfile, cmsUInt32Number Intent);

typedef struct { uint64_t size; uint64_t pad; } hdr_t;
static uint64_t g_live, g_peak, g_cum, g_n, g_maxone;

static void* M_malloc(cmsContext id, cmsUInt32Number size) {
    hdr_t* h = (hdr_t*) malloc(sizeof(hdr_t) + (size_t) size);
    (void) id;
    if (!h) return NULL;
    h->size = size; g_live += size; g_cum += size; g_n++;
    if (size > g_maxone) g_maxone = size;
    if (g_live > g_peak) g_peak = g_live;
    return h + 1;
}
static void M_free(cmsContext id, void* p) {
    (void) id;
    if (!p) return;
    hdr_t* h = ((hdr_t*) p) - 1;
    g_live -= h->size; free(h);
}
static void* M_realloc(cmsContext id, void* p, cmsUInt32Number ns) {
    void* q = M_malloc(id, ns);
    if (!q) return NULL;
    if (p) { hdr_t* h = ((hdr_t*) p) - 1; memcpy(q, p, h->size < ns ? h->size : ns); M_free(id, p); }
    return q;
}
static cmsPluginMemHandler MemPlugin = {
    { cmsPluginMagicNumber, 2000, cmsPluginMemHandlerSig, NULL },
    M_malloc, M_free, M_realloc, NULL, NULL, NULL
};


typedef struct { const unsigned char* b; cmsUInt32Number n, pos; } memsrc_t;
static uint64_t g_read;
static cmsUInt32Number IO_Read(cmsIOHANDLER* io, void* buf, cmsUInt32Number size, cmsUInt32Number count) {
    memsrc_t* m = (memsrc_t*) io->stream;
    uint64_t len = (uint64_t) size * count;
    if (len == 0 || len > 0xFFFFFFFFu || m->pos + len > m->n) return 0;
    memcpy(buf, m->b + m->pos, (size_t) len); m->pos += (cmsUInt32Number) len; g_read += len;
    return count;
}
static cmsBool IO_Seek(cmsIOHANDLER* io, cmsUInt32Number off) {
    memsrc_t* m = (memsrc_t*) io->stream;
    if (off > m->n) return FALSE;
    m->pos = off; return TRUE;
}
static cmsUInt32Number IO_Tell(cmsIOHANDLER* io) { return ((memsrc_t*) io->stream)->pos; }
static cmsBool IO_Write(cmsIOHANDLER* io, cmsUInt32Number size, const void* p) { (void) io; (void) size; (void) p; return FALSE; }
static cmsBool IO_Close(cmsIOHANDLER* io) { free(io->stream); free(io); return TRUE; }
static cmsHPROFILE OpenCounted(const unsigned char* b, cmsUInt32Number n) {
    cmsIOHANDLER* io = (cmsIOHANDLER*) calloc(1, sizeof(cmsIOHANDLER));
    memsrc_t* m = (memsrc_t*) calloc(1, sizeof(memsrc_t));
    m->b = b; m->n = n;
    io->stream = m; io->ReportedSize = n; io->Read = IO_Read; io->Seek = IO_Seek;
    io->Tell = IO_Tell; io->Write = IO_Write; io->Close = IO_Close;
    strcpy(io->PhysicalFile, "intake");
    return cmsOpenProfileFromIOhandlerTHR(NULL, io);
}

static void Quiet(cmsContext id, cmsUInt32Number code, const char* txt) { (void) id; (void) code; (void) txt; }

static uint64_t fnv(uint64_t h, const void* d, size_t n) {
    const unsigned char* p = (const unsigned char*) d;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ULL; }
    return h;
}

static uint64_t XformHash(cmsHPROFILE h, int dir) {
    // dir 0: profile -> Lab ; dir 1: Lab -> profile ; dir 2: device link alone. Returns 0 if not created.
    cmsHPROFILE lab = cmsCreateLab4Profile(NULL);
    cmsUInt32Number fmt = cmsFormatterForColorspaceOfProfile(h, 2, FALSE);
    cmsUInt32Number labfmt = TYPE_Lab_16;
    cmsHTRANSFORM x;
    uint64_t H = 1469598103934665603ULL;
    int intent;
    for (intent = 0; intent < 2; intent++) {
        if (dir == 2) x = cmsCreateTransform(h, fmt, NULL, cmsFormatterForPCSOfProfile(h, 2, FALSE), intent, cmsFLAGS_NOCACHE);
        else if (dir == 0) x = cmsCreateTransform(h, fmt, lab, labfmt, intent, cmsFLAGS_NOCACHE);
        else x = cmsCreateTransform(lab, labfmt, h, fmt, intent, cmsFLAGS_NOCACHE);
        if (!x) { H = fnv(H, "none", 4); continue; }
        {
            cmsUInt16Number in[64 * 16], out[64 * 16];
            int i, nin = dir != 1 ? (int) T_CHANNELS(fmt) : 3;
            int nout = dir == 0 ? 3 : dir == 1 ? (int) T_CHANNELS(fmt) : (int) T_CHANNELS(cmsFormatterForPCSOfProfile(h, 2, FALSE));
            uint32_t s = 12345;
            for (i = 0; i < 64 * nin; i++) { s = s * 1103515245u + 12345u; in[i] = (cmsUInt16Number)(s >> 8); }
            memset(out, 0, sizeof(out));
            cmsDoTransform(x, in, out, 64);
            H = fnv(H, out, (size_t) 64 * nout * 2);
            cmsDeleteTransform(x);
        }
    }
    cmsCloseProfile(lab);
    return H;
}

static void Run(const char* path) {
    FILE* f = fopen(path, "rb");
    unsigned char* buf; long n; cmsHPROFILE h; int i, nt, okTags = 0, badTags = 0;
    uint64_t baseLive, infoH = 1469598103934665603ULL, x0 = 0, x1 = 0;
    char tagres[2048] = "";
    uint64_t parsePeak = 0, parseRead = 0, parseCum = 0;
    if (!f) { printf("{\"err\":\"open\"}\n"); return; }
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    buf = malloc(n ? n : 1); if (fread(buf, 1, n, f) != (size_t) n) n = 0; fclose(f);

    baseLive = g_live; g_peak = g_live; g_cum = 0; g_n = 0; g_maxone = 0;
    g_read = 0;
    h = OpenCounted(buf, (cmsUInt32Number) n);
    if (h) {
        cmsCIEXYZ Black;
        static const cmsInfoType infos[4] = { cmsInfoDescription, cmsInfoManufacturer, cmsInfoModel, cmsInfoCopyright };
        nt = cmsGetTagCount(h);
        for (i = 0; i < nt; i++) {
            cmsTagSignature sig = cmsGetTagSignature(h, i);
            void* p = cmsReadTag(h, sig);
            char one[16];
            if (p) okTags++; else badTags++;
            snprintf(one, sizeof one, "%c%c%c%c%c", (sig >> 24) & 255, (sig >> 16) & 255, (sig >> 8) & 255, sig & 255, p ? '+' : '-');
            if (strlen(tagres) + 8 < sizeof tagres) strcat(tagres, one);
        }
        for (i = 0; i < 4; i++) {
            char t[512]; cmsUInt32Number l;
            memset(t, 0, sizeof t);
            l = cmsGetProfileInfoASCII(h, infos[i], "en", "US", t, sizeof t);
            infoH = fnv(infoH, &l, sizeof l); infoH = fnv(infoH, t, sizeof t);
        }
        for (i = 0; i < 4; i++) {
            cmsPipeline* a;
            a = _cmsReadInputLUT(h, i); if (a) cmsPipelineFree(a);
            a = _cmsReadOutputLUT(h, i); if (a) cmsPipelineFree(a);
            a = _cmsReadDevicelinkLUT(h, i); if (a) cmsPipelineFree(a);
            cmsDetectDestinationBlackPoint(&Black, h, i, 0);
        }
        cmsDetectTAC(h);
        parsePeak = g_peak - baseLive; parseRead = g_read; parseCum = g_cum;
        { cmsUInt32Number m = cmsGetPostScriptCSA(0, h, 0, 0, NULL, 0); (void) m; }
        { cmsUInt32Number m = cmsGetPostScriptCRD(0, h, 0, 0, NULL, 0); (void) m; }
        if (cmsGetDeviceClass(h) == cmsSigLinkClass) {
            x0 = XformHash(h, 2);
        } else if (cmsGetDeviceClass(h) != cmsSigNamedColorClass) {
            x0 = XformHash(h, 0);
            x1 = XformHash(h, 1);
        }
        cmsCloseProfile(h);
    }
    printf("{\"size\":%ld,\"open\":%d,\"ok\":%d,\"bad\":%d,\"tags\":\"%s\",\"info\":\"%016llx\",\"x0\":\"%016llx\",\"x1\":\"%016llx\","
           "\"ppeak\":%llu,\"pread\":%llu,\"pcum\":%llu,\"peak\":%llu,\"cum\":%llu,\"nalloc\":%llu,\"maxone\":%llu,\"leak\":%lld}\n",
           n, h != NULL, okTags, badTags, tagres, (unsigned long long) infoH, (unsigned long long) x0, (unsigned long long) x1,
           (unsigned long long) parsePeak, (unsigned long long) parseRead, (unsigned long long) parseCum, (unsigned long long)(g_peak - baseLive), (unsigned long long) g_cum, (unsigned long long) g_n,
           (unsigned long long) g_maxone, (long long)(g_live - baseLive));
    free(buf);
}

int main(int argc, char** argv) {
    int i;
    cmsPlugin(&MemPlugin);
    cmsSetLogErrorHandler(Quiet);
    for (i = 1; i < argc; i++) {
        pid_t pid;
        int st;
        fflush(stdout);
        pid = fork();
        if (pid == 0) {
            struct rlimit rl = { 20, 20 };
            setrlimit(RLIMIT_CPU, &rl);
            printf("%s\t", argv[i]);
            Run(argv[i]);
            fflush(stdout);
            _exit(0);
        }
        waitpid(pid, &st, 0);
        if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) {
            printf("%s\t{\"crash\":%d}\n", argv[i], WIFSIGNALED(st) ? WTERMSIG(st) : -1);
        }
    }
    return 0;
}
