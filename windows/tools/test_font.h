#pragma once
#include "recovered/package_storage_native.h"

#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <vector>

namespace dokodemo {
class TestFont final : public recovered::PackageStorageLease {
public:
    explicit TestFont(const char* path) {
        std::ifstream input(path, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(input), {});
        if (bytes.empty()) throw std::runtime_error("Missing test font");
        known.assign(bytes.size(), 1);
    }
    bool Span(recovered::PackageStorageSpan& result, std::string&) const override {
        result={bytes.data(),known.data(),bytes.size(),reinterpret_cast<std::uintptr_t>(bytes.data()),
                1,1,1,0,true,false};
        return true;
    }
    mutable std::vector<std::uint8_t> bytes, known;
};

inline recovered::PackageView load_test_font(const char* path) {
    auto storage=std::make_shared<TestFont>(path);
    return recovered::PackageStorage::Attach(storage,storage->bytes.size());
}
}
