#include "HashDisplaceContender.hpp"

#include <OptimalBucketFunction.hpp>
#include <UniformBucketFunction.hpp>
#include <CompactEncoding.hpp>
#include <RiceEncoding.hpp>
#include "DispatchK.h"

template <size_t k>
struct HashDisplaceContenderRunner {
    void operator() (size_t N, double loadFactor) const {
        using namespace kphf::HashDisplace;
        // The bucket size follows from the seed bits per bucket and the lower bound, see HashDisplaceContender.
        // Construction time grows about like 2^bitsPerBucket per bucket.
        for (double bitsPerBucket : {0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 10.0, 12.0, 14.0, 16.0}) {
            HashDisplaceContender<k, OptimalBucketFunction<k>, CompactEncoding>(N, bitsPerBucket, loadFactor).run();
            HashDisplaceContender<k, OptimalBucketFunction<k>, RiceEncoding>(N, bitsPerBucket, loadFactor).run();
        }
    }
};

void hashDisplaceContenderRunner(const size_t N, const size_t k, const double loadFactor) {
    if (k == 0) {
        throw std::invalid_argument("k must be greater than 0");
    }
    dispatchK<HashDisplaceContenderRunner>(k, N, loadFactor);
}
