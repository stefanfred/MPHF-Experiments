#pragma once

#include <FingerprintGroupBumping.hpp>
#include "Contender.h"

template <class Rank>
class FingerprintGroupBumpingContender : public Contender {
    public:
        kphf::FingerprintGroupBumping::FingerprintGroupBumping<Rank> kphf;
        double targetF;

        /**
         * @param targetF probability that a group contains an overflowing bin (controls the group size);
         *                0 chooses the group size per layer from the actual bin loads (fewest bits per placed bin)
         */
        FingerprintGroupBumpingContender(size_t N, size_t k, double loadFactor, double targetF)
                : Contender(N, k, loadFactor), targetF(targetF) {
        }

        std::string name() override {
            return std::string("FingerprintGroupBumping")
                    + " f=" + (targetF > 0 ? std::to_string(targetF) : std::string("auto"))
                    + " rank=" + Rank::name();
            // The structure is only known after construction, so its layer count etc. is not part of the name.
        }

        void construct(const std::vector<std::string> &keys) override {
            kphf = kphf::FingerprintGroupBumping::FingerprintGroupBumping<Rank>(keys, k_contender, M, targetF);
        }

        size_t sizeBits() override {
            return kphf.count_bits();
        }

        void performQueries(const std::span<std::string> keys) override {
            auto x = [&] (std::string &key) {
                return kphf(key);
            };
            doPerformQueries(keys, x);
        }

        void performTest(const std::span<std::string> keys) override {
            auto x = [&] (std::string &key) {
                return kphf(key);
            };
            doPerformTest(keys, x);
        }

        size_t lookup(std::string &key) override {
            return kphf(key);
        }

        bool hasLookup() const override { return true; }
};

void fingerprintGroupBumpingContenderRunner(size_t N, size_t k, double loadFactor);
