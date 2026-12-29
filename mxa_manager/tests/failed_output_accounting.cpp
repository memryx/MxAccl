// SPDX-License-Identifier: MPL-2.0
// Exercise the actual ContextClient buffers and pending counter without hardware.
#include "contexts.h"
#include <iostream>
#include <stdexcept>

using MX::Manager::ContextClient;
using MX::Manager::IomapItem;
using MX::Utils::SharedLockedVar;

static void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

int main()
{
    try {
        SharedLockedVar<bool> alive;
        alive = true;
        uint64_t size = 32;
        ContextClient client(11, 2, 1, &size, {0}, &alive);
        auto* free = client.ofmap_freelists->at(0);
        auto* out = client.ofmap_queues->at(0);
        require(free->size() == 2, "initial buffer pool wrong");

        // An output-stream failure after an inflight item was popped owns
        // exactly one checked-out buffer and one outstanding frame reference.
        client.increment_pending_frames();
        client.increment_pending_frames();
        IomapItem* item = nullptr;
        require(free->pop(item) && item != nullptr, "checkout failed");
        item->dest_client = &client;
        client.discard_failed_output(0, item);
        require(free->size() == 2, "failed output lost one buffer");
        require(item->dest_client == nullptr, "failed output retained stale client pointer");
        require(client.pending_frame_cnt == 1, "failed output did not retire exactly one frame");
        require(out->size() == 0, "failed output appeared in successful queue");

        // The dumpster error path has a pending frame but no checked-out buffer.
        client.discard_failed_output(0, nullptr);
        require(client.pending_frame_cnt == 0, "dumpster failure stranded pending frame reference");
        require(free->size() == 2, "dumpster failure changed buffer pool");
        std::cout << "Failed output buffer and pending-frame ownership checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
