#include "emboite/result.hpp"

namespace emboite {

std::string_view errorMessageKey(ErrorCode code) noexcept {
    switch (code) {
    case ErrorCode::FileNotFound:
        return "error.file_not_found";
    case ErrorCode::ReadFailed:
        return "error.read_failed";
    case ErrorCode::WriteFailed:
        return "error.write_failed";
    case ErrorCode::InvalidArchive:
        return "error.invalid_archive";
    case ErrorCode::InvalidJson:
        return "error.invalid_json";
    case ErrorCode::InvalidFormat:
        return "error.invalid_format";
    case ErrorCode::UnsupportedVersion:
        return "error.unsupported_version";
    case ErrorCode::InvalidCatalog:
        return "error.invalid_catalog";
    case ErrorCode::UnknownBoard:
        return "error.unknown_board";
    case ErrorCode::ProcessFailed:
        return "error.process_failed";
    case ErrorCode::PortFailed:
        return "error.port_failed";
    case ErrorCode::PortBusy:
        return "error.port_busy";
    case ErrorCode::BoardNotResponding:
        return "error.board_not_responding";
    case ErrorCode::NetworkFailed:
        return "error.network_failed";
    case ErrorCode::AddressNotFound:
        return "error.address_not_found";
    case ErrorCode::ConnectionLost:
        return "error.connection_lost";
    case ErrorCode::BluetoothFailed:
        return "error.bluetooth_failed";
    case ErrorCode::BluetoothOff:
        return "error.bluetooth_off";
    case ErrorCode::BluetoothToolMissing:
        return "error.bluetooth_tool_missing";
    case ErrorCode::BluetoothUnsupported:
        return "error.bluetooth_unsupported";
    case ErrorCode::WrongBoardPassword:
        return "error.wrong_board_password";
    case ErrorCode::LibraryTooNew:
        return "error.library_too_new";
    case ErrorCode::ToolCannotRun:
#if defined(__APPLE__) && (defined(__aarch64__) || defined(__arm64__))
        return "error.rosetta_missing";
#else
        return "error.tool_wrong_cpu";
#endif
    }
    return "error.unknown";
}

} // namespace emboite
