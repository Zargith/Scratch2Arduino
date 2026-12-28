#include "emboite/serial.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

namespace {

using std::chrono::milliseconds;

/// Board printing lines; what the monitor sends is kept for the test.
struct FakeBoard {
    std::mutex mutex;
    std::deque<std::string> toSend;
    std::vector<std::string> received;
    bool unplugged = false;
};

struct FakeTransport final : emboite::serial::LineTransport {
    std::shared_ptr<FakeBoard> board;
    explicit FakeTransport(std::shared_ptr<FakeBoard> shared) : board(std::move(shared)) {}

    emboite::Status writeLine(std::string_view line) override {
        const std::lock_guard<std::mutex> lock(board->mutex);
        board->received.emplace_back(line);
        return emboite::success();
    }
    emboite::Result<std::optional<std::string>> readLine(milliseconds timeout) override {
        {
            const std::lock_guard<std::mutex> lock(board->mutex);
            if (board->unplugged) {
                return emboite::Error{emboite::ErrorCode::PortFailed, "unplugged"};
            }
            if (!board->toSend.empty()) {
                std::string line = board->toSend.front();
                board->toSend.pop_front();
                return std::optional<std::string>(line);
            }
        }
        std::this_thread::sleep_for(timeout / 10);
        return std::optional<std::string>();
    }
};

/// Waits (at most 10 s, room for a slow runner) for `predicate`.
template <typename Predicate> bool waitFor(Predicate predicate) {
    for (int i = 0; i < 1000; ++i) {
        if (predicate()) {
            return true;
        }
        std::this_thread::sleep_for(milliseconds(10));
    }
    return false;
}

// Audit 2026-11-24 (#185): buffers grew until a newline arrived, and erasing from the front
// of a long buffer made each line cost O(n).
TEST(LineBuffer, SplitsLinesAndDropsCarriageReturns) {
    emboite::serial::LineBuffer buffer;
    buffer.append("hello\r\nwor");
    EXPECT_EQ(buffer.take(), "hello");
    EXPECT_FALSE(buffer.take().has_value());
    buffer.append("ld\n\n");
    EXPECT_EQ(buffer.take(), "world");
    EXPECT_EQ(buffer.take(), "");
    EXPECT_FALSE(buffer.take().has_value());
}

TEST(LineBuffer, CutsLinesThatNeverEnd) {
    emboite::serial::LineBuffer buffer;
    buffer.append(std::string(emboite::serial::LineBuffer::kMaxLine + 10, 'x'));
    const auto first = buffer.take();
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(first->size(), emboite::serial::LineBuffer::kMaxLine);
    EXPECT_FALSE(buffer.take().has_value()); // the 10 others wait for more
    buffer.append("\n");
    EXPECT_EQ(buffer.take(), std::string(10, 'x'));
}

TEST(LineBuffer, KeepsACarriageReturnAtTheCutForTheNextPiece) {
    emboite::serial::LineBuffer buffer;
    buffer.append(std::string(emboite::serial::LineBuffer::kMaxLine - 1, 'x') + "\r");
    EXPECT_EQ(buffer.take(), std::string(emboite::serial::LineBuffer::kMaxLine - 1, 'x'));
    EXPECT_FALSE(buffer.take().has_value());
    buffer.append("\nnext\n");
    EXPECT_EQ(buffer.take(), ""); // the end of the long line
    EXPECT_EQ(buffer.take(), "next");
}

TEST(LineBuffer, NeverCutsAUtf8Character) {
    emboite::serial::LineBuffer buffer;
    buffer.append(std::string(emboite::serial::LineBuffer::kMaxLine - 1, 'x') + "\xc3\xa9"); // "é" across the cut
    const auto first = buffer.take();
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(first->size(), emboite::serial::LineBuffer::kMaxLine - 1);
    buffer.append("end\n");
    EXPECT_EQ(buffer.take(), "\xc3\xa9" "end");
}

TEST(LineBuffer, ReadsManyLinesQuickly) {
    emboite::serial::LineBuffer buffer;
    std::string many;
    for (int i = 0; i < 20000; ++i) {
        many += "line " + std::to_string(i) + "\n";
    }
    buffer.append(many);
    int count = 0;
    while (buffer.take()) {
        ++count;
    }
    EXPECT_EQ(count, 20000);
}

TEST(SerialPort, KnowsTheStandardSpeeds) {
    for (const int baud : {300, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400}) {
        EXPECT_TRUE(emboite::serial::isSupportedBaud(baud)) << baud;
    }
    for (const int baud : {0, -9600, 12345, 250000}) {
        EXPECT_FALSE(emboite::serial::isSupportedBaud(baud)) << baud;
    }
    const auto opened = emboite::serial::SerialPort::open("/dev/null-emb-test", 12345);
    ASSERT_FALSE(opened.ok());
    EXPECT_EQ(opened.error().code, emboite::ErrorCode::PortFailed);
}

TEST(Monitor, ReceivesAndSendsLines) {
    auto board = std::make_shared<FakeBoard>();
    board->toSend = {"bonjour", "512"};
    emboite::serial::Monitor monitor(std::make_unique<FakeTransport>(board));
    ASSERT_TRUE(waitFor([&] { return monitor.snapshot().count == 2; }));
    const auto snapshot = monitor.snapshot();
    EXPECT_TRUE(snapshot.open);
    EXPECT_EQ(snapshot.lines, (std::vector<std::string>{"bonjour", "512"}));

    monitor.send("allume");
    ASSERT_TRUE(waitFor([&] {
        const std::lock_guard<std::mutex> lock(board->mutex);
        return board->received.size() == 1;
    }));
    EXPECT_EQ(board->received.front(), "allume");
}

TEST(Monitor, KeepsTheLastLines) {
    auto board = std::make_shared<FakeBoard>();
    const std::size_t total = emboite::serial::Monitor::kMaxLines + 20;
    for (std::size_t i = 0; i < total; ++i) {
        board->toSend.push_back(std::to_string(i));
    }
    emboite::serial::Monitor monitor(std::make_unique<FakeTransport>(board));
    ASSERT_TRUE(waitFor([&] { return monitor.snapshot().count == total; }));
    const auto snapshot = monitor.snapshot();
    ASSERT_EQ(snapshot.lines.size(), emboite::serial::Monitor::kMaxLines);
    EXPECT_EQ(snapshot.lines.front(), "20");
    EXPECT_EQ(snapshot.lines.back(), std::to_string(total - 1));
}

TEST(Monitor, ReportsAnUnpluggedBoard) {
    auto board = std::make_shared<FakeBoard>();
    emboite::serial::Monitor monitor(std::make_unique<FakeTransport>(board));
    {
        const std::lock_guard<std::mutex> lock(board->mutex);
        board->unplugged = true;
    }
    ASSERT_TRUE(waitFor([&] { return !monitor.snapshot().open; }));
    const auto snapshot = monitor.snapshot();
    ASSERT_TRUE(snapshot.error.has_value());
    EXPECT_EQ(snapshot.error->code, emboite::ErrorCode::PortFailed);
}

} // namespace
