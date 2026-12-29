// SPDX-License-Identifier: MPL-2.0
// Standalone source regression: no MemryX runtime or accelerator required.
#include "lock_table.h"
#include <chrono>
#include <future>
#include <iostream>
#include <stdexcept>

using MX::Manager::LockTable;
using namespace std::chrono_literals;

static void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

int main()
{
    try {
        LockTable locks;
        locks.init(1);
        require(locks.trylock(0, 11), "initial trylock failed");
        // A repeated blocking request from the current owner must return,
        // matching trylock semantics (one logical lease, not recursive locks).
        auto same = std::async(std::launch::async, [&] { locks.lock(0, 11); });
        const bool same_ready = same.wait_for(500ms) == std::future_status::ready;
        if (!same_ready) {
            // Release the original lock to let the regression thread exit even
            // on the old implementation; no hung test worker is abandoned.
            locks.unlock(0, 11);
        }
        same.get();
        require(same_ready, "same-owner blocking lock hung");
        uint32_t owner = 0;
        require(locks.check_lock(0, &owner) && owner == 11, "lease owner changed");
        require(!locks.trylock(0, 22), "different owner acquired locked device");

        std::promise<void> started;
        auto started_future = started.get_future();
        auto other = std::async(std::launch::async, [&] {
            started.set_value();
            locks.lock(0, 22);
        });
        started_future.wait();
        const bool other_waited = other.wait_for(100ms) == std::future_status::timeout;
        require(locks.unlock(0, 11), "original owner failed to unlock");
        other.get();
        require(other_waited, "different owner did not wait");
        require(locks.check_lock(0, &owner) && owner == 22, "different owner failed to acquire after release");
        require(locks.clear_client(22), "client cleanup failed");
        require(!locks.check_lock(0, &owner), "client cleanup left a lock");
        std::cout << "LockTable idempotency/exclusion/cleanup checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
