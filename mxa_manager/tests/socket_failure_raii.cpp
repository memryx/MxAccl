// SPDX-License-Identifier: MPL-2.0
// Exercise real local OS sockets, no MemryX runtime or device required.
#include <winsock2.h>
#include <windows.h>
#include <iostream>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <memx/accl/utils/comm_sockets.h>

static DWORD handle_count()
{
    DWORD count = 0;
    if (!GetProcessHandleCount(GetCurrentProcess(), &count)) {
        throw std::runtime_error("GetProcessHandleCount failed");
    }
    return count;
}

int main()
{
    try {
        mxasio::io_context io;
        MX::RPC::Connector connector(io);
        // Bind then close a loopback-only ephemeral port so connecting to it
        // fails without contacting any external peer or the running manager.
        mxasio::ip::tcp::acceptor temporary(io,
            mxasio::ip::tcp::endpoint(mxasio::ip::make_address("127.0.0.1"), 0));
        const auto port = temporary.local_endpoint().port();
        temporary.close();
        auto refused = [&] {
            try {
                std::unique_ptr<MX::RPC::Socket> s(connector.connect("127.0.0.1", port));
                if (s) throw std::logic_error("unexpected connection on closed test port");
            } catch (const mxasio::system_error&) {
                return;
            }
            throw std::runtime_error("closed test port did not report socket failure");
        };
        refused(); // initialize Winsock/ASIO resources before taking baseline
        const DWORD before = handle_count();
        for (int i = 0; i < 16; ++i) refused();
        const DWORD after = handle_count();
        std::cout << "Handle count before=" << before << " after=" << after << '\n';
        if (after > before + 2) throw std::runtime_error("failed connections leaked OS handles");

        mxasio::ip::tcp::acceptor listener(io,
            mxasio::ip::tcp::endpoint(mxasio::ip::make_address("127.0.0.1"), 0));
        std::unique_ptr<MX::RPC::Socket> good(connector.connect("127.0.0.1", listener.local_endpoint().port()));
        mxasio::ip::tcp::socket accepted(io);
        listener.accept(accepted);
        if (!good || !good->is_open()) throw std::runtime_error("successful socket ownership was lost");
        const char sent = 'x';
        good->write(mxasio::buffer(&sent, 1));
        char received = 0;
        mxasio::read(accepted, mxasio::buffer(&received, 1));
        if (received != sent) throw std::runtime_error("loopback payload mismatch");
        std::cout << "Socket failure/success ownership regression passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
