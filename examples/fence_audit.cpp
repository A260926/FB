/*
 * examples/fence_audit.cpp - read a raw synthetic image and print the
 * rvaudit::analyze report in the task_support/run.sh line format.
 *
 * Usage: fence_audit <raw-image-path>
 * The example always analyzes with base=0x1000, entry=0, max_states=10000
 * as required by checks/model_contract.md.
 */

#include "analysis/fence_audit.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

const char* statusName(rvaudit::Status status) {
    switch (status) {
    case rvaudit::Status::Clean:     return "Clean";
    case rvaudit::Status::Hazard:    return "Hazard";
    case rvaudit::Status::Incomplete: return "Incomplete";
    case rvaudit::Status::Invalid:   return "Invalid";
    }
    return "Unknown";
}

std::vector<uint8_t> readImage(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return {};
    }
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(file),
                                std::istreambuf_iterator<char>());
}

void printPath(const std::vector<size_t>& path) {
    for (size_t i = 0; i < path.size(); ++i) {
        if (i != 0) {
            std::fputc(',', stdout);
        }
        std::printf("%zu", path[i]);
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s <raw-image>\n",
                     argc > 0 ? argv[0] : "fence_audit");
        return 2;
    }

    std::vector<uint8_t> image = readImage(argv[1]);
    if (image.empty()) {
        std::fprintf(stderr, "fence_audit: cannot read non-empty image: %s\n",
                     argv[1]);
        return 2;
    }

    rvaudit::Report report = rvaudit::analyze(image, 0x1000u, 0, 10000);

    if (report.status == rvaudit::Status::Hazard) {
        std::printf("FENCE_AUDIT status=Hazard fetch=%zu store=%zu byte=%zu path=",
                    report.fetch_offset, report.store_offset,
                    report.byte_offset);
        printPath(report.path);
        std::fputc('\n', stdout);
        return 0;
    }

    if (report.status == rvaudit::Status::Clean) {
        std::printf("FENCE_AUDIT status=Clean\n");
        return 0;
    }

    std::printf("FENCE_AUDIT status=%s reason=%s explored=%zu\n",
                statusName(report.status), report.reason.c_str(),
                report.explored);
    return 1;
}
