# Changelog

## [0.4.2] - 2026-12-18

### Added

- `trace(ticket)` retrieves the trace of the ticket's service invocation without a trace ID

### Fixed

- `UnsupportedProduct::Reason::Scheduled` for rejected scheduled payments, which carried an undefined `Reason` value before

## [0.4.1] - 2026-11-26

### Changed

- Dependency updates

## [0.4.0] - 2026-11-24

### Added

- `standingOrders`, `respondStandingOrders` and `confirmStandingOrders`
- `AccountField::MaskedPan`, the masked payment card number
- `MaskedPanAccountReference` as another `AccountReference`
- Built-in HTTP stack (reqwest, rustls, tokio), used if the `RoutexClient` constructor gets no `HttpTransport` (not on Android)

### Changed

- **Breaking:** `balances` takes a single `AccountReference`
- `traceId()` is reset with every request, so it is empty if a request fails without a response
- The `HttpTransport` argument of the `RoutexClient` constructor is optional, except on Android

## [0.3.0] - 2026-10-21

### Added

- `HttpTransport`, the callback through which `RoutexClient` sends its HTTP requests, with `HttpRequest`, `HttpResponse` and `HttpHeader`.

### Changed

- **Breaking:** The `RoutexClient` constructor takes an `HttpTransport` as its first argument. The application supplies the HTTP stack.
- **Breaking:** `AccountReference` is a variant of `IbanAccountReference` and `NumberAccountReference`, so `balances` supports accounts without an IBAN.
- **Breaking:** `collectPayment` and `transfer` take a `DebtorAccountReference`, a variant of `IbanAccountReference`, instead of an `AccountReference`.

### Removed

- The bundled HTTP stack (reqwest, hyper, rustls, tokio). The library no longer does any networking or TLS itself.

### Fixed

- An invalid connection ID is reported as an `UnexpectedValue` error (`info` and all services taking `Credentials`).
- An invalid `TransferDetails.amount` or `requestedExecutionDate` is reported as an `UnexpectedValue` error by `transfer`.
- `systemVersion` returns `std::nullopt` for an invalid ticket ID instead of throwing.
- The `RoutexClient` constructor and `setRedirectUri` throw `std::invalid_argument` for an invalid URL or redirect URI.

## [0.2.0] - 2026-07-31

### Added

- `ConnectionInfo.bankCodes`, the national bank codes. Request it by passing `Details::BankCodes` to `search`.
- `ConnectionInfo.labels`, the labels categorizing a connection (e.g. `beta`, `fints`).
- `InterruptError`, indicating that a request without credentials cannot complete without user interaction.

### Changed

- **Breaking (ABI):** `accounts`, `balances` and `transactions` take a `std::variant<Credentials, ConnectionData>` instead of `Credentials`, so a service can be run with the `connectionData` of an earlier `ServiceResult` instead of credentials. `recurringConsents` has no effect then, as no consent gets established.

### Removed

- **Breaking:** `ConsentExpired`. Expired consents now surface as `Unauthorized`.

## [0.1.0] - 2026-05-27

Initial release.
