#pragma once

#include "RustContender.h"

extern "C" {
    void *createPhastRStruct();
    void constructPhastR(void *rustStruct, void *keysStruct, uint32_t bits_per_seed, uint32_t log2_slice_len,
                         uint32_t bucket_size100, uint32_t log2_layouts, uint8_t storage);
    uint64_t queryPhastR(void *rustStruct, const char *key, size_t length);
    void queryPhastRAll(void *rustStruct, void *keysStruct);
    size_t sizePhastR(void *rustStruct);
    void destroyPhastRStruct(void *rustStruct);
}

/** PHastR (https://github.com/vigna/sux-rs, experiments of https://github.com/vigna/phastr-bench). */
class RustPhastRContender : public RustContender {
    public:
        enum Storage : uint8_t { U8 = 0, BitFieldVec = 1, BitFieldVecUnaligned = 2 };
    protected:
        void *rustStruct = nullptr;
        uint32_t bitsPerSeed;
        uint32_t log2SliceLen;
        uint32_t bucketSize100;
        uint32_t log2Layouts;
        Storage storage;
    public:
        RustPhastRContender(size_t N, uint32_t bitsPerSeed, uint32_t log2SliceLen, uint32_t bucketSize100,
                            uint32_t log2Layouts, Storage storage)
            : RustContender(N), bitsPerSeed(bitsPerSeed), log2SliceLen(log2SliceLen), bucketSize100(bucketSize100),
              log2Layouts(log2Layouts), storage(storage) {
            rustStruct = createPhastRStruct();
        }

        ~RustPhastRContender() override {
            destroyPhastRStruct(rustStruct);
        }

        std::string name() override {
            const char *storageNames[] = {"u8", "bfv", "bfvu"};
            return std::string("RustPHastR")
                + " bits_per_seed=" + std::to_string(bitsPerSeed)
                + " log2_slice_len=" + std::to_string(log2SliceLen)
                + " bucket_size100=" + std::to_string(bucketSize100)
                + " log2_layouts=" + std::to_string(log2Layouts)
                + " storage=" + storageNames[storage];
        }

        void construct(void *keys) override {
            constructPhastR(rustStruct, keys, bitsPerSeed, log2SliceLen, bucketSize100, log2Layouts, storage);
        }

        size_t sizeBits() override {
            return sizePhastR(rustStruct) * 8;
        }

        void performQueries(void *keys) override {
            queryPhastRAll(rustStruct, keys);
        }

        void performTest(const std::span<std::string> keys) override {
            auto x = [&] (std::string &key) {
                return queryPhastR(rustStruct, key.c_str(), key.length()); };
            doPerformTest(keys, x);
        }

        size_t lookup(std::string &key) override {
            return queryPhastR(rustStruct, key.c_str(), key.length());
        }

        bool hasLookup() const override { return true; }
};

void rustPHastRContenderRunner(size_t N);
