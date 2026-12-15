#include <regex>
#include <cstdlib>
#include "Contender.h"

#include <vector>
#include <iostream>
#include <chrono>
#include <bytehamster/util/XorShift64.h>
#include <unistd.h>
#include <thread>
#include <span>
#include "PerformanceCounter.h"
#include <set>
#include <fstream>
#include <mutex>
#include <condition_variable>

std::vector<std::string> generateInputData(size_t N, uint64_t seed) {
    std::vector<std::string> inputData;
    inputData.reserve(N);
    bytehamster::util::XorShift64 prng(seed);
    std::cout<<"Generating input"<<std::flush;
    char string[200];
    for (size_t i = 0; i < N; i++) {
        if ((i % (N/5)) == 0) {
            std::cout<<"\rGenerating input: "<<100l*i/N<<"%"<<std::flush;
        }
        size_t length = 10 + prng((30 - 10) * 2);
        for (std::size_t k = 0; k < (length + sizeof(uint64_t))/sizeof(uint64_t); ++k) {
            ((uint64_t*) string)[k] = prng();
        }
        // Repair null bytes
        for (std::size_t k = 0; k < length; ++k) {
            if (string[k] == 0) {
                string[k] = 1 + prng(254);
            }
        }
        string[length] = 0;
        inputData.emplace_back(string, length);
    }
    std::cout<<"\rInput generation complete."<<std::endl;
    return inputData;
}

static std::string configKey(const std::string &name, size_t k, double alpha) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%.6g", alpha);
    // the seed bits of PartitionedBruteForce depend on N, so they must not be part of the key
    std::string n = std::regex_replace(name, std::regex(" seedBitsPerSuperbin=[^ ]*"), "");
    return n + "|" + std::to_string(k) + "|" + buf;
}

void Contender::run(bool shouldPrintResult) {
    static size_t configCounter = 0;
    size_t configIndex = configCounter++;
    if (configIndex < startConfig) {
        return;
    }
    if (!configListFile.empty()) {
        static std::set<std::string> allowed;
        static bool loaded = false;
        if (!loaded) {
            loaded = true;
            std::ifstream in(configListFile);
            for (std::string line; std::getline(in, line);) {
                allowed.insert(line);
            }
        }
        if (!allowed.count(configKey(name(), k_contender, loadFactor))) {
            return;
        }
    }
    std::cout << std::endl << "CONFIGSTART index=" << configIndex << " key=" << configKey(name(), k_contender, loadFactor) << std::endl;
    std::cout << "Contender: " << name().substr(0, name().find(' ')) << std::endl;

    if (seed == 0) {
        auto time = std::chrono::system_clock::now();
        seed = std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count();
    }
    bytehamster::util::XorShift64 prng(seed);
    for (size_t i = 0; i < 10; i++) {
        prng(); // Ensure that first few generated seeds don't have too many zeroes when users pick small seeds
    }
    std::cout << "Seed: " << seed << std::endl;
    std::vector<std::string> keys = generateInputData(N, prng());
    beforeConstruction(keys);

    std::cout << "Cooldown" << std::endl;
    if (!getenv("NO_COOLDOWN")) usleep(1000*1000);
    std::cout << "Constructing" << std::endl;

    // Watchdog for the construction: configurations that need more than maxConstructionNsPerKey are dropped.
    std::mutex watchdogMutex;
    std::condition_variable watchdogCv;
    bool constructionDone = false;
    std::thread watchdog;
    if (maxConstructionNsPerKey > 0) {
        watchdog = std::thread([&] {
            std::unique_lock<std::mutex> lock(watchdogMutex);
            if (!watchdogCv.wait_for(lock, std::chrono::nanoseconds(maxConstructionNsPerKey * N), [&] { return constructionDone; })) {
                std::cout << "TOOSLOW index=" << configIndex << " key=" << configKey(name(), k_contender, loadFactor)
                          << " limitNsPerKey=" << maxConstructionNsPerKey << std::endl;
                std::cout.flush();
                _exit(75);
            }
        });
    }
    auto stopWatchdog = [&] {
        if (watchdog.joinable()) {
            { std::lock_guard<std::mutex> lock(watchdogMutex); constructionDone = true; }
            watchdogCv.notify_all();
            watchdog.join();
        }
    };
    PerformanceCounter constructionCounter;
    constructionCounter.start();
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
    try {
        construct(keys);
    } catch (const std::exception& e) {
        stopWatchdog();
        std::cout<<"Error: "<<e.what()<<std::endl;
        return;
    }
    std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
    stopWatchdog();
    constructionCounter.stop();
    constructionTimeMicroseconds = std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count();
    constructionCacheMisses = constructionCounter.getCount();

    if (!skipTests) {
        std::cout<<"Testing"<<std::endl;
        performTest(keys);
    }

    queryTimeMilliseconds = 0;
    if (numQueries > 0) {
        std::cout<<"Preparing query plan"<<std::endl;
        std::vector<std::string> queryPlan;
        queryPlan.reserve(numQueries * numQueryThreads);
        for (size_t i = 0; i < numQueries * numQueryThreads; i++) {
            queryPlan.push_back(keys[prng(N)]);
        }
        beforeQueries(queryPlan);
        std::cout << "Cooldown" << std::endl;
        if (!getenv("NO_COOLDOWN")) usleep(1000*1000);
        std::cout<<"Querying"<<std::endl;
        if (numQueryThreads == 1) {
            PerformanceCounter queryCounter;
            queryCounter.start();
            begin = std::chrono::steady_clock::now();
            performQueries(queryPlan);
            end = std::chrono::steady_clock::now();
            queryCounter.stop();
            queryTimeMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(end - begin).count();
            queryCacheMisses = queryCounter.getCount();
        } else {
            std::vector<std::thread> threads;
            begin = std::chrono::steady_clock::now();
            for (size_t i = 0; i < numQueryThreads; i++) {
                std::span<std::string> querySpan(queryPlan.begin() + i * numQueries,
                                                 queryPlan.begin() + (i + 1) * numQueries);
                threads.emplace_back([&querySpan, this] {
                    performQueries(querySpan);
                });
            }
            for (size_t i = 0; i < numQueryThreads; i++) {
                threads.at(i).join();
            }
            end = std::chrono::steady_clock::now();
            queryTimeMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(end - begin).count();
        }
    }
    if (staticSet) {
        runStaticSetBenchmark(keys, prng);
    }
    if (shouldPrintResult) {
        printResult();
    }
}

void Contender::printResult(const std::string &additional) {
    // Some competitors print stuff when determining their space consumption
    double bitsPerElement = (double) sizeBits() / N;
    size_t totalQueries = numQueries * numQueryThreads;
    std::cout << "RESULT"
              << " name=" << name()
              << " bitsPerElement=" << bitsPerElement
              << " constructionTimeMilliseconds=" << (constructionTimeMicroseconds < 10000
                                    ? std::to_string(0.001 * constructionTimeMicroseconds)
                                    : std::to_string(constructionTimeMicroseconds / 1000))
              << " constructionCacheMissesPerKey=" << (1.0f * constructionCacheMisses / N)
              << " queryTimeMilliseconds=" << queryTimeMilliseconds
              << " numQueries=" << numQueries
              << " numQueriesTotal=" << totalQueries
              << " cacheMissesPerQuery=" << (totalQueries > 0 ? (1.0f * queryCacheMisses / totalQueries) : 0)
              << " N=" << N
              << " loadFactor=" << loadFactor
              << " k=" << k_contender
              << " threads=" << numThreads
              << " queryThreads=" << numQueryThreads
              << additional
              << std::endl;
}

size_t Contender::numQueries = 5e7;
size_t Contender::numThreads = 1;
size_t Contender::numQueryThreads = 1;
size_t Contender::seed = 0;
bool Contender::skipTests = false;
bool Contender::staticSet = false;
size_t Contender::numSetQueries = 2e6;
size_t Contender::setWordBits = 64;
size_t Contender::maxConstructionNsPerKey = 0;
size_t Contender::startConfig = 0;
std::string Contender::configListFile;
