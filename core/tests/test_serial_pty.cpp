// The real serial port code (open, read, write, unplug) against a pseudo-terminal pair: the test
// plays the board on the "master" side, SerialPort opens the other side as it opens /dev/ttyACM0
// (audit #200). POSIX only: Windows has no pseudo-terminals for COM ports.
#ifndef _WIN32

#include "emboite/serial.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstdlib>
#include <fcntl.h>
#include <optional>
#include <poll.h>
#include <string>
#include <unistd.h>

namespace {

using std::chrono::milliseconds;

/// The board's end of a pseudo-terminal pair; `port` is the name SerialPort opens.
class FakeBoardEnd {
public:
    FakeBoardEnd() {
        fd_ = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
        if (fd_ >= 0 && grantpt(fd_) == 0 && unlockpt(fd_) == 0) {
            if (const char* name = ptsname(fd_)) { // NOLINT(concurrency-mt-unsafe): one thread here
                port_ = name;
            }
        }
    }
    ~FakeBoardEnd() { unplug(); }
    FakeBoardEnd(const FakeBoardEnd&) = delete;
    FakeBoardEnd& operator=(const FakeBoardEnd&) = delete;

    [[nodiscard]] const std::string& port() const { return port_; }

    void print(const std::string& bytes) const { ASSERT_EQ(::write(fd_, bytes.data(), bytes.size()), static_cast<ssize_t>(bytes.size())); }

    /// What the computer sent, waiting up to a second for it.
    [[nodiscard]] std::string received() const {
        std::string data;
        for (int tries = 0; tries < 100 && data.find('\n') == std::string::npos; ++tries) {
            pollfd ready{fd_, POLLIN, 0};
            if (::poll(&ready, 1, 10) > 0) {
                std::array<char, 256> chunk{};
                const ssize_t count = ::read(fd_, chunk.data(), chunk.size());
                if (count > 0) {
                    data.append(chunk.data(), static_cast<std::size_t>(count));
                }
            }
        }
        return data;
    }

    void unplug() {
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }

private:
    int fd_ = -1;
    std::string port_;
};

// A sandbox without /dev/ptmx cannot run these tests: skipped, not failed, unless EMBOITE_REQUIRE_PTY is
// set (the Linux CI sets it, so that the serial layer is never skipped silently).
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): GTEST_SKIP must run in the test body
#define EMBOITE_NEED_PTY(board)                                                                                            \
    do {                                                                                                               \
        if ((board).port().empty()) {                                                                                  \
            if (const char* required = std::getenv("EMBOITE_REQUIRE_PTY"); required != nullptr && *required != 0) {            \
                FAIL() << "no pseudo-terminal, and EMBOITE_REQUIRE_PTY is set";                                            \
            }                                                                                                          \
            GTEST_SKIP() << "no pseudo-terminal on this machine";                                                     \
        }                                                                                                              \
    } while (false)

// Audit #287: a board that never takes the bytes (its queue is full) ends the write with an
// error after a few seconds, instead of blocking Stop and the closing of the window for ever.
TEST(SerialPortPty, GivesUpWhenTheBoardNeverTakesTheBytes) {
    FakeBoardEnd board;
    EMBOITE_NEED_PTY(board);
    auto port = emboite::serial::SerialPort::open(board.port(), 115200);
    ASSERT_TRUE(port.ok()) << port.error().detail;
    const std::string line(1000, 'x');
    const auto start = std::chrono::steady_clock::now();
    bool failed = false;
    for (int count = 0; count < 100000 && !failed; ++count) {
        failed = !port.value()->writeLine(line).ok();
    }
    EXPECT_TRUE(failed);
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(30));
}

TEST(SerialPortPty, ReadsLinesCutAnywhere) {
    FakeBoardEnd board;
    EMBOITE_NEED_PTY(board);
    auto port = emboite::serial::SerialPort::open(board.port(), 115200);
    ASSERT_TRUE(port.ok()) << port.error().detail;
    board.print("EMB li");
    EXPECT_EQ(port.value()->readLine(milliseconds(100)).value(), std::nullopt); // not a line yet
    board.print("ve 1\r\nr 2 1\na 14 5");
    EXPECT_EQ(port.value()->readLine(milliseconds(1000)).value(), std::optional<std::string>("EMB live 1"));
    EXPECT_EQ(port.value()->readLine(milliseconds(1000)).value(), std::optional<std::string>("r 2 1"));
    board.print("12\n");
    EXPECT_EQ(port.value()->readLine(milliseconds(1000)).value(), std::optional<std::string>("a 14 512"));
}

TEST(SerialPortPty, SendsLinesEndedByANewline) {
    FakeBoardEnd board;
    EMBOITE_NEED_PTY(board);
    auto port = emboite::serial::SerialPort::open(board.port(), 115200);
    ASSERT_TRUE(port.ok()) << port.error().detail;
    ASSERT_TRUE(port.value()->writeLine("D 13 1").ok());
    EXPECT_EQ(board.received(), "D 13 1\n");
}

TEST(SerialPortPty, ReportsAnUnpluggedBoard) {
    FakeBoardEnd board;
    EMBOITE_NEED_PTY(board);
    auto port = emboite::serial::SerialPort::open(board.port(), 115200);
    ASSERT_TRUE(port.ok()) << port.error().detail;
    board.unplug();
    const auto line = port.value()->readLine(milliseconds(1000));
    ASSERT_FALSE(line.ok());
    EXPECT_EQ(line.error().code, emboite::ErrorCode::PortFailed);
}

// Like on Windows, a port in use is not shared: a second program (avrdude during an upload, a
// second app window) gets a clear "port busy" instead of stealing half of the bytes (#298).
TEST(SerialPortPty, OpensThePortForItselfOnly) {
    FakeBoardEnd board;
    EMBOITE_NEED_PTY(board);
    if (geteuid() == 0) {
        GTEST_SKIP() << "root may open a port in exclusive use";
    }
    auto first = emboite::serial::SerialPort::open(board.port(), 115200);
    ASSERT_TRUE(first.ok()) << first.error().detail;
    const auto second = emboite::serial::SerialPort::open(board.port(), 115200);
    if (second.ok()) {
        // CAP_SYS_ADMIN (privileged container) ignores TIOCEXCL, even when not root.
        GTEST_SKIP() << "this process may open a port in exclusive use";
    }
    EXPECT_EQ(second.error().code, emboite::ErrorCode::PortBusy);
    EXPECT_NE(second.error().detail.find(board.port()), std::string::npos);
    // Other programs are refused too, not only Emboîte itself.
    const int other = ::open(board.port().c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    EXPECT_LT(other, 0);
    if (other >= 0) {
        ::close(other);
    }
}

TEST(SerialPortPty, FreesThePortWhenClosed) {
    // Live, the serial monitor and uploads take turns on the same port: closing must free it.
    FakeBoardEnd board;
    EMBOITE_NEED_PTY(board);
    for (int round = 0; round < 3; ++round) {
        auto port = emboite::serial::SerialPort::open(board.port(), 115200);
        ASSERT_TRUE(port.ok()) << "round " << round << ": " << port.error().detail;
    }
    {
        auto port = emboite::serial::SerialPort::open(board.port(), 115200);
        ASSERT_TRUE(port.ok()) << port.error().detail;
    }
    const int other = ::open(board.port().c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    EXPECT_GE(other, 0) << "another program (arduino-cli) can open the port once it is closed";
    if (other >= 0) {
        ::close(other);
    }
}

TEST(SerialPortPty, RefusesWhatIsNotASerialPort) {
    const auto missing = emboite::serial::SerialPort::open("/dev/emb-no-such-port", 115200);
    ASSERT_FALSE(missing.ok());
    EXPECT_EQ(missing.error().code, emboite::ErrorCode::PortFailed);
    EXPECT_NE(missing.error().detail.find("/dev/emb-no-such-port"), std::string::npos);
    const auto notSerial = emboite::serial::SerialPort::open("/dev/null", 115200);
    ASSERT_FALSE(notSerial.ok());
    EXPECT_EQ(notSerial.error().code, emboite::ErrorCode::PortFailed);
    FakeBoardEnd board;
    EMBOITE_NEED_PTY(board);
    EXPECT_FALSE(emboite::serial::SerialPort::open(board.port(), 12345).ok()); // not a standard speed
}

} // namespace

#endif
