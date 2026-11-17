#pragma once

#include <string>
#include <string_view>

namespace eqx::ipc {

// Name of the control endpoint exposed by EqualizerXService.
inline constexpr std::string_view kServiceEndpoint = "EqualizerX.Service";

// Resolve an endpoint name to the platform path. The mapping matches
// QLocalSocket::connectToServer(name), so the Qt UI can talk to the service:
//   Windows: \\.\pipe\<name>
//   POSIX:   $TMPDIR/<name> (or /tmp/<name>); absolute names are used as-is.
[[nodiscard]] std::string endpointPath(std::string_view name);

} // namespace eqx::ipc
