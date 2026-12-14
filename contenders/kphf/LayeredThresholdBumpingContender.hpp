#pragma once

#include <LayeredThresholdBumping.hpp>
#include "Contender.h"

class LayeredThresholdBumpingContender : public Contender {
    public:
        kphf::ThresholdBumping::LayeredThresholdBumping<> kphf;
        double gamma, c, w;

        /**
         * @param gamma overloading of each layer (>= 1)
         * @param c first threshold such that about k - c sqrt(k) keys of a bin fall below it (< 0: no thresholds)
         * @param w expected number of keys between two consecutive thresholds
         */
        LayeredThresholdBumpingContender(size_t N, size_t k, double loadFactor, double gamma, double c, double w)
                : Contender(N, k, loadFactor), gamma(gamma), c(c), w(w) {
        }

        std::string name() override {
            return std::string("LayeredThresholdBumping")
                    + " gamma=" + std::to_string(gamma)
                    + " c=" + std::to_string(c)
                    + " w=" + std::to_string(w);
        }

        void construct(const std::vector<std::string> &keys) override {
            kphf = kphf::ThresholdBumping::LayeredThresholdBumping<>(keys, k_contender, M, gamma, c, w);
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

void layeredThresholdBumpingContenderRunner(size_t N, size_t k, double loadFactor);
