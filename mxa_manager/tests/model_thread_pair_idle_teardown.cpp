// SPDX-License-Identifier: MPL-2.0
// Construct and destroy the real idle ModelThreadPair without a device or task.
#include "dfp_executor.h"
#include <chrono>
#include <future>
#include <iostream>
#include <cstdlib>

int main()
{
    using namespace std::chrono_literals;
    auto* pair = new MX::Manager::ModelThreadPair(nullptr);
    // Allow both workers to enter their idle wait before destroying the pair.
    std::this_thread::sleep_for(200ms);
    auto destroyed = std::async(std::launch::async, [pair] { delete pair; });
    if (destroyed.wait_for(1s) != std::future_status::ready) {
        std::cerr << "Idle ModelThreadPair destructor failed to wake/join workers" << std::endl;
        // This standalone process has no active DFP, driver or devices. Exit
        // instead of leaving the test stuck in a future that owns the destructor.
        std::quick_exit(1);
    }
    destroyed.get();
    std::cout << "Idle ModelThreadPair destroyed and joined both workers\n";
    return 0;
}
