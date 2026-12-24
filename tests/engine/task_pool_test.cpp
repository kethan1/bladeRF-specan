#include "engine/task_pool.hpp"

#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <vector>

using namespace specan;

TEST_CASE("the task pool runs every task exactly once", "[tasks]") {
    TaskPool pool(4);
    std::vector<std::atomic<int>> runs(100);
    for (int round = 1; round <= 2000; ++round) {
        const std::size_t count = static_cast<std::size_t>(round) % runs.size() + 1;
        for (auto& run : runs) {
            run = 0;
        }
        std::atomic<bool> knows_worker = true;
        pool.run(count, [&](std::size_t worker, std::size_t index) {
            knows_worker = knows_worker && worker < pool.workers();
            ++runs[index];
        });
        REQUIRE(knows_worker);
        for (std::size_t index = 0; index < runs.size(); ++index) {
            REQUIRE(runs[index] == (index < count ? 1 : 0));
        }
    }
}
