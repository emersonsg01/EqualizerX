#include "eqx/ipc/endpoint.hpp"

#include <cstdlib>

namespace eqx::ipc {

std::string endpointPath(std::string_view name) {
#ifdef _WIN32
    return std::string(R"(\\.\pipe\)") + std::string(name);
#else
    if (!name.empty() && name.front() == '/')
        return std::string(name);

    const char* tmp = std::getenv("TMPDIR");
    std::string dir = (tmp != nullptr && *tmp != '\0') ? tmp : "/tmp";
    while (dir.size() > 1 && dir.back() == '/')
        dir.pop_back();
    return dir + "/" + std::string(name);
#endif
}

} // namespace eqx::ipc
