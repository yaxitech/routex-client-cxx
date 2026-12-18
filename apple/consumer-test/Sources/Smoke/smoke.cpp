#include "smoke.h"

#include <yaxi/routex-client.h>

#include <stdexcept>
#include <type_traits>
#include <variant>

static_assert(std::is_default_constructible_v<yaxi::RoutexClient>,
              "the built-in HTTP stack is available on Apple platforms");

// Offline: the transport refuses every request and the calls fail before reaching
// it. Rethrowing the typed error and catching it by its own type checks that the
// exception types resolve to the library's type information.
int yaxiConsumerSmoke() {
    const yaxi::HttpTransport offline = [](const yaxi::HttpRequest &) -> yaxi::HttpResponse {
        throw std::runtime_error("offline");
    };

    try {
        yaxi::RoutexClient client(offline, "not a url");
        return 1;
    } catch (const std::invalid_argument &) {
    }

    const yaxi::RoutexClient client(offline);
    auto result = client.search("not-a-ticket", {}, false, 1);
    auto *error = std::get_if<yaxi::Error>(&result);
    if (error == nullptr) {
        return 2;
    }
    try {
        std::visit([](const auto &e) { throw e; }, *error);
    } catch (const yaxi::TicketError &) {
    } catch (...) {
        return 3;
    }

    // The built-in HTTP stack. The invalid ticket fails before any request is sent.
    const yaxi::RoutexClient builtin;
    auto builtinResult = builtin.search("not-a-ticket", {}, false, 1);
    if (!std::holds_alternative<yaxi::Error>(builtinResult)) {
        return 4;
    }
    return 0;
}
