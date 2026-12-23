#pragma once

#include "emboite/result.hpp"
#include "emboite/serial.hpp"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// Wireless connections to a board running the Emboîte live firmware (ESP32): the same line
/// protocol as over USB, on a TCP connection (Wi-Fi) or an RFCOMM one (Bluetooth).
namespace emboite::network {

/// TCP port of the Emboîte live firmware.
inline constexpr int kLivePort = 3333;
/// Address of the board on its own Wi-Fi network ("Emboite-xxxx").
inline constexpr std::string_view kAccessPointAddress = "192.168.4.1";
/// Prefix of the "ports" that are Wi-Fi addresses: "wifi:192.168.4.1".
inline constexpr std::string_view kWifiPrefix = "wifi:";

/// Prefix of the "ports" that are Bluetooth addresses: "bt:24:6F:28:AA:BB:CC".
inline constexpr std::string_view kBluetoothPrefix = "bt:";
/// Bluetooth (and Wi-Fi access point) name of a board running the Emboîte live firmware: "Emboite-xxxx".
inline constexpr std::string_view kBoardNamePrefix = "Emboite-";
/// The same with a firmware sent before 2.0: still found, then Live offers to update it over USB.
inline constexpr std::string_view kPreviousBoardNamePrefix = "S2A-";

/// The address of a "wifi:<address>" port, or nullopt for a serial port.
[[nodiscard]] std::optional<std::string> wifiAddress(std::string_view port);

/// The address ("24:6F:28:AA:BB:CC", upper case) of a "bt:<address>" port, or nullopt when the
/// port is not one or its address is malformed.
[[nodiscard]] std::optional<std::string> bluetoothAddress(std::string_view port);

/// Whether `name` is the Bluetooth name of an HC-05 / HC-06 module ("HC-05", "linvor"...), which an
/// Arduino board running the Live firmware can use (see live::BluetoothModule).
[[nodiscard]] bool isModuleName(std::string_view name);

/// A Wi-Fi or Bluetooth port ("wifi:", "bt:", or the serial port of a paired board such as
/// /dev/cu.Emboite-1A2B on macOS): programs cannot be uploaded through it.
[[nodiscard]] bool isWireless(std::string_view port);

struct BluetoothDevice {
    std::string name;    ///< "Emboite-1A2B"
    std::string address; ///< "24:6F:28:AA:BB:CC"

    friend bool operator==(const BluetoothDevice& a, const BluetoothDevice& b) {
        return a.name == b.name && a.address == b.address;
    }
};

/// Whether "bt:<address>" ports can be opened on this computer (Linux, Windows). On macOS, the
/// board is paired in the system settings and then appears as a serial port (/dev/cu.Emboite-xxxx).
[[nodiscard]] bool bluetoothByAddress() noexcept;

/// The boards ("Emboite-..." names) and HC-05 / HC-06 modules of the output of `bluetoothctl devices`.
[[nodiscard]] std::vector<BluetoothDevice> parseBluetoothctlDevices(std::string_view output);

/// Looks for the boards around the computer for about `duration` (and the ones already paired).
/// Fails with BluetoothOff when Bluetooth is off or missing, BluetoothToolMissing without bluetoothctl
/// (Linux), BluetoothFailed when the search itself fails.
[[nodiscard]] Result<std::vector<BluetoothDevice>> findBluetoothBoards(std::chrono::seconds duration);

/// A line connection over a socket: TCP (Wi-Fi) or RFCOMM (Bluetooth).
class SocketConnection final : public serial::LineTransport {
public:
    /// Connects to `host` (name or IP address) on `port`, giving up after `timeout`.
    [[nodiscard]] static Result<std::unique_ptr<SocketConnection>> openTcp(const std::string& host, int port,
                                                                           std::chrono::milliseconds timeout);
    /// Connects to the serial service (SPP) of the Bluetooth device at `address`.
    [[nodiscard]] static Result<std::unique_ptr<SocketConnection>> openBluetooth(const std::string& address,
                                                                                 std::chrono::milliseconds timeout);
    ~SocketConnection() override;
    SocketConnection(const SocketConnection&) = delete;
    SocketConnection& operator=(const SocketConnection&) = delete;
    SocketConnection(SocketConnection&&) = delete;
    SocketConnection& operator=(SocketConnection&&) = delete;

    [[nodiscard]] Status writeLine(std::string_view line) override;
    [[nodiscard]] Result<std::optional<std::string>> readLine(std::chrono::milliseconds timeout) override;

    struct Socket;

private:
    explicit SocketConnection(std::unique_ptr<Socket> socket);

    std::unique_ptr<Socket> socket_;
    serial::LineBuffer buffer_; ///< Bytes received after the last complete line.
};

namespace detail {

/// Runs `attempt` (a blocking call, such as a Bluetooth connect() on Windows) on a helper thread and
/// waits for it until `deadline`: its result, or nothing when the deadline came first. The thread then
/// finishes on its own and hands its late result to `abandoned` (which closes the socket). When no
/// thread can be started, the attempt runs on the caller's thread and is always waited for.
[[nodiscard]] std::optional<int> finishBefore(const std::function<int()>& attempt,
                                              const std::function<void(int)>& abandoned,
                                              std::chrono::steady_clock::time_point deadline);

} // namespace detail

} // namespace emboite::network
