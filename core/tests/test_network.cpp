#include "emboite/live.hpp"
#include "emboite/network.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {

using std::chrono::milliseconds;

/// A board on this computer: listens on a free port, greets, answers "ok" to each line (or, with
/// `hangUp`, closes the connection right after greeting).
class FakeBoard {
public:
    explicit FakeBoard(bool hangUp = false) : hangUp_(hangUp) {
        listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        EXPECT_EQ(::bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address)), 0);
        ::listen(listener_, 1);
        socklen_t size = sizeof(address);
        ::getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size);
        port_ = ntohs(address.sin_port);
        thread_ = std::thread([this] { serve(); });
    }
    FakeBoard(const FakeBoard&) = delete;
    FakeBoard& operator=(const FakeBoard&) = delete;
    FakeBoard(FakeBoard&&) = delete;
    FakeBoard& operator=(FakeBoard&&) = delete;
    ~FakeBoard() {
        thread_.join();
        ::close(listener_);
    }

    [[nodiscard]] int port() const { return port_; }

private:
    void serve() {
        const int client = ::accept(listener_, nullptr, nullptr);
        const std::string hello = std::string(emboite::live::kHello) + "\r\n";
        ::send(client, hello.data(), hello.size(), 0);
        char chunk[64];
        while (!hangUp_) {
            const auto count = ::recv(client, chunk, sizeof(chunk), 0);
            if (count <= 0) {
                break;
            }
            for (auto c = chunk; c != chunk + count; ++c) {
                if (*c == '\n') {
                    ::send(client, "ok\n", 3, 0);
                }
            }
        }
        ::close(client);
    }

    bool hangUp_ = false;
    int listener_ = -1;
    int port_ = 0;
    std::thread thread_;
};

TEST(SocketConnection, SpeaksTheLineProtocolWithABoard) {
    FakeBoard board;
    {
        auto opened = emboite::network::SocketConnection::openTcp("127.0.0.1", board.port(), milliseconds(2000));
        ASSERT_TRUE(opened.ok()) << opened.error().detail;
        auto& connection = *opened.value();
        auto hello = connection.readLine(milliseconds(2000));
        ASSERT_TRUE(hello.ok());
        EXPECT_EQ(hello.value(), std::optional<std::string>(std::string(emboite::live::kHello))); // "\r" removed
        ASSERT_TRUE(connection.writeLine("D 2 1").ok());
        EXPECT_EQ(connection.readLine(milliseconds(2000)).value(), std::optional<std::string>("ok"));
        // Nothing more comes: no line before the timeout, no error.
        auto nothing = connection.readLine(milliseconds(50));
        ASSERT_TRUE(nothing.ok());
        EXPECT_FALSE(nothing.value().has_value());
        // The Live protocol works over it as over USB.
        emboite::live::LiveLink link(connection);
        link.digitalWrite(4, false);
        EXPECT_FALSE(link.takeError().has_value());
    }
}

TEST(SocketConnection, ReportsAnAddressThatDoesNotExist) {
    // Its own message (#210): "the address was not found", not "the board does not answer".
    const auto opened = emboite::network::SocketConnection::openTcp("host.invalid", 3333, milliseconds(500));
    ASSERT_FALSE(opened.ok());
    EXPECT_EQ(opened.error().code, emboite::ErrorCode::AddressNotFound);
}

TEST(SocketConnection, ReportsABoardThatClosesTheConnection) {
    FakeBoard board(/*hangUp=*/true);
    auto opened = emboite::network::SocketConnection::openTcp("127.0.0.1", board.port(), milliseconds(2000));
    ASSERT_TRUE(opened.ok()) << opened.error().detail;
    auto& connection = *opened.value();
    ASSERT_TRUE(connection.readLine(milliseconds(2000)).ok()); // the greeting
    const auto lost = connection.readLine(milliseconds(2000));
    ASSERT_FALSE(lost.ok());
    EXPECT_EQ(lost.error().code, emboite::ErrorCode::ConnectionLost);
}

} // namespace
#endif

namespace {

using emboite::network::BluetoothDevice;
using std::chrono::milliseconds;

#ifndef _WIN32 // sockets of the test itself (the fix is for Winsock, checked by its CI build)
// Audit 2026-11-24 (#186): on Windows a refused connection waited for the whole timeout and was
// reported as "no answer". It must fail at once, with the real reason, on every system.
TEST(SocketConnection, ReportsARefusedConnectionAtOnce) {
    // A port nothing listens on: bound, then closed, so that it is free.
    int unused = 0;
    {
        const int probe = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        EXPECT_EQ(::bind(probe, reinterpret_cast<sockaddr*>(&address), sizeof(address)), 0);
        socklen_t size = sizeof(address);
        ::getsockname(probe, reinterpret_cast<sockaddr*>(&address), &size);
        unused = ntohs(address.sin_port);
        ::close(probe);
    }
    const auto started = std::chrono::steady_clock::now();
    const auto opened = emboite::network::SocketConnection::openTcp("127.0.0.1", unused, milliseconds(5000));
    ASSERT_FALSE(opened.ok());
    EXPECT_LT(std::chrono::steady_clock::now() - started, milliseconds(2500));
    EXPECT_EQ(opened.error().detail.find("no answer"), std::string::npos) << opened.error().detail;
}
#endif

TEST(Bluetooth, ReadsTheAddressOfABluetoothPort) {
    EXPECT_EQ(emboite::network::bluetoothAddress("bt:24:6f:28:aa:bb:cc"), std::optional<std::string>("24:6F:28:AA:BB:CC"));
    EXPECT_FALSE(emboite::network::bluetoothAddress("bt:24:6F:28:AA:BB").has_value());
    EXPECT_FALSE(emboite::network::bluetoothAddress("bt:24-6F-28-AA-BB-CC").has_value());
    EXPECT_FALSE(emboite::network::bluetoothAddress("bt:24:6F:28:AA:BB:CG").has_value());
    EXPECT_FALSE(emboite::network::bluetoothAddress("COM3").has_value());
    EXPECT_FALSE(emboite::network::bluetoothAddress("wifi:192.168.4.1").has_value());
}

TEST(Bluetooth, KnowsTheWirelessPorts) {
    EXPECT_TRUE(emboite::network::isWireless("wifi:192.168.4.1"));
    EXPECT_TRUE(emboite::network::isWireless("bt:24:6F:28:AA:BB:CC"));
    EXPECT_TRUE(emboite::network::isWireless("/dev/cu.Emboite-1A2B")); // paired on macOS
    EXPECT_TRUE(emboite::network::isWireless("/dev/cu.S2A-1A2B")); // a firmware sent before 2.0
    EXPECT_TRUE(emboite::network::isWireless("/dev/cu.HC-05"));    // an HC-05 module paired on macOS
    EXPECT_TRUE(emboite::network::isWireless("/dev/cu.DSDTECHHC-06-SPPDev"));
    EXPECT_FALSE(emboite::network::isWireless("/dev/cu.usbmodem14101"));
    EXPECT_FALSE(emboite::network::isWireless("/dev/ttyUSB0"));
    EXPECT_FALSE(emboite::network::isWireless("COM3"));
}

TEST(Bluetooth, KnowsTheNamesOfTheModules) {
    for (const char* name : {"HC-05", "HC-06", "hc05", "DSD TECH HC-05", "linvor", "H-C-2010-06-01", "BT05", "JDY-31-SPP"}) {
        EXPECT_TRUE(emboite::network::isModuleName(name)) << name;
    }
    for (const char* name : {"Emboite-1A2B", "S2A-1A2B", "Headphones", "HC", ""}) {
        EXPECT_FALSE(emboite::network::isModuleName(name)) << name;
    }
}

TEST(Bluetooth, KeepsTheBoardsListedByBluetoothctl) {
    const std::string output = "Device 24:6F:28:AA:BB:CC Emboite-BBCC\n"
                               "Device 11:22:33:44:55:66 Headphones\n"
                               "Device 98:D3:31:F5:12:34 HC-05\n"
                               "\x1b[0;94m[bluetooth]\x1b[0m# Device a4:cf:12:01:02:03 Emboite-0203 \r\n"
                               "Device 24:6F:28:AA:BB:CC Emboite-BBCC\n"
                               "Device 77:88:99:AA:BB:CC\n"
                               "Device 30:AE:A4:00:11:22 S2A-1122\n" // a firmware sent before 2.0
                               "garbage\n";
    const std::vector<BluetoothDevice> expected{{"Emboite-BBCC", "24:6F:28:AA:BB:CC"}, {"HC-05", "98:D3:31:F5:12:34"},
                                                {"Emboite-0203", "A4:CF:12:01:02:03"}, {"S2A-1122", "30:AE:A4:00:11:22"}};
    EXPECT_EQ(emboite::network::parseBluetoothctlDevices(output), expected);
    EXPECT_TRUE(emboite::network::parseBluetoothctlDevices("").empty());
}

TEST(Bluetooth, ReportsABoardThatCannotBeReached) {
    const auto malformed = emboite::network::SocketConnection::openBluetooth("not an address", std::chrono::milliseconds(500));
    ASSERT_FALSE(malformed.ok());
    // A Bluetooth message, not the Wi-Fi one (#210).
    EXPECT_EQ(malformed.error().code, emboite::ErrorCode::BluetoothFailed);
#ifndef _WIN32 // on Windows, connecting to a missing device can take several seconds
    const auto absent = emboite::network::SocketConnection::openBluetooth("00:00:00:00:00:01", std::chrono::milliseconds(500));
    ASSERT_FALSE(absent.ok());
    // Without a Bluetooth adapter (CI), the computer's Bluetooth is "off"; with one, nobody answers.
    const auto code = absent.error().code;
    EXPECT_TRUE(code == emboite::ErrorCode::BluetoothOff || code == emboite::ErrorCode::BluetoothFailed ||
                code == emboite::ErrorCode::BluetoothUnsupported)
        << absent.error().detail;
#endif
}

TEST(FinishBefore, GivesTheResultOfAQuickAttempt) {
    const auto result = emboite::network::detail::finishBefore([] { return 7; }, [](int) {},
                                                           std::chrono::steady_clock::now() + milliseconds(2000));
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, 7);
}

TEST(FinishBefore, StopsWaitingAtTheDeadlineAndLetsTheAttemptCleanUp) {
    // A Bluetooth connect() on Windows blocks for as long as Windows wants (audit #186): the caller
    // must get its answer at the deadline, and the socket be closed once connect() returns.
    auto cleaned = std::make_shared<std::atomic<int>>(-1);
    const auto start = std::chrono::steady_clock::now();
    const auto result = emboite::network::detail::finishBefore(
        [] {
            std::this_thread::sleep_for(milliseconds(1000));
            return 3;
        },
        [cleaned](int late) { cleaned->store(late); }, start + milliseconds(100));
    EXPECT_FALSE(result.has_value());
    EXPECT_LT(std::chrono::steady_clock::now() - start, milliseconds(900)); // well before the attempt ends
    for (int i = 0; i < 100 && cleaned->load() < 0; ++i) {
        std::this_thread::sleep_for(milliseconds(20));
    }
    EXPECT_EQ(cleaned->load(), 3);
}

// Issue #306: where the search is not written (macOS), the user is told so, not "no board found".
TEST(FindBluetoothBoards, SaysWhenThisComputerCannotSearch) {
#if defined(__linux__) || defined(_WIN32)
    GTEST_SKIP() << "the search exists on this system";
#else
    const auto found = emboite::network::findBluetoothBoards(std::chrono::seconds(1));
    ASSERT_FALSE(found.ok());
    EXPECT_EQ(found.error().code, emboite::ErrorCode::BluetoothUnsupported);
#endif
}

TEST(FinishBefore, DoesNotCleanUpAnAttemptThatWasWaitedFor) {
    auto cleaned = std::make_shared<std::atomic<bool>>(false);
    const auto result = emboite::network::detail::finishBefore([] { return 0; }, [cleaned](int) { cleaned->store(true); },
                                                           std::chrono::steady_clock::now() + milliseconds(2000));
    ASSERT_TRUE(result.has_value());
    std::this_thread::sleep_for(milliseconds(50));
    EXPECT_FALSE(cleaned->load());
}

} // namespace
