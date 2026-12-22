#include <iterator>
#include <memory>
#include <stdexcept>

#include "routex-client-cxx/src/internal.h"
#include "routex-client-cxx/src/lib.rs.h"
#include "rust/cxx.h"
#include "yaxi/routex-client.h"

using namespace std;
using namespace yaxi::internal;

namespace yaxi {
namespace {
template <typename T> inline unique_ptr<T> to_ptr(optional<T> opt) {
    return opt ? make_unique<T>(std::move(*opt)) : nullptr;
}

inline TriBool to_tri_bool(optional<bool> opt) {
    return opt ? opt.value() ? TriBool::True : TriBool::False : TriBool::None;
}

template <typename U, typename T, typename F> vector<U> convert_vec(T const &in, F f) {
    vector<U> out;
    out.reserve(in.size());
    transform(in.cbegin(), in.cend(), back_inserter(out), f);
    return out;
}

inline vector<uint8_t> bytes(rust::Vec<uint8_t> const &bytes) {
    return vector<uint8_t>(make_move_iterator(bytes.begin()), make_move_iterator(bytes.end()));
}

inline optional<vector<uint8_t>> optional_bytes(rust::Vec<uint8_t> const &b) {
    return b.empty() ? nullopt : optional(bytes(b));
}

inline rust::Vec<internal::ResponseHeader> rust_headers(vector<yaxi::HttpHeader> &&in) {
    rust::Vec<internal::ResponseHeader> out;
    out.reserve(in.size());
    for (auto &header : in) {
        out.push_back(internal::ResponseHeader{
            rust::String(header.name), make_unique<vector<uint8_t>>(std::move(header.value))});
    }
    return out;
}

inline optional<string> optional_string(rust::String const &str) {
    return str.empty() ? nullopt : optional(string(str));
}

inline optional<uint32_t> optional_u32(unique_ptr<U32> const &val) {
    return val ? optional(val->val) : nullopt;
}

template <typename T> inline optional<T> optional_code(unique_ptr<U8> const &val) {
    return val ? optional(static_cast<T>(val->val)) : nullopt;
}

yaxi::ConnectionInfo convert_connection_info(yaxi::internal::ConnectionInfo info) {
    return {
        yaxi::ConnectionId(info.id),
        convert_vec<string>(info.countries, [](rust::String c) { return string(c); }),
        string(info.display_name),
        {info.credentials_full, info.credentials_user, info.credentials_none},
        optional_string(info.user_id),
        optional_string(info.password),
        optional_string(info.advice),
        string(info.logo_id),
        info.bics_set
            ? optional(convert_vec<string>(info.bics, [](rust::String bic) { return string(bic); }))
            : nullopt,
        info.bank_codes_set
            ? optional(convert_vec<string>(info.bank_codes,
                                           [](rust::String bankCode) { return string(bankCode); }))
            : nullopt,
        convert_vec<string>(info.labels, [](rust::String label) { return string(label); })};
}

yaxi::Error error(internal::Error const &error) {
    switch (error.kind) {
    case ErrorKind::RequestError:
        return RequestError(string(error.string));
    case ErrorKind::UnexpectedError:
        return UnexpectedError(optional_string(error.string));
    case ErrorKind::Canceled:
        return Canceled();
    case ErrorKind::InvalidCredentials:
        return InvalidCredentials(optional_string(error.string));
    case ErrorKind::ServiceBlocked:
        return ServiceBlocked(optional_string(error.string),
                              optional_code<ServiceBlocked::Code>(error.code));
    case ErrorKind::Unauthorized:
        return Unauthorized(optional_string(error.string));
    case ErrorKind::AccessExceeded:
        return AccessExceeded(optional_string(error.string));
    case ErrorKind::PeriodOutOfBounds:
        return PeriodOutOfBounds(optional_string(error.string));
    case ErrorKind::UnsupportedProduct:
        return UnsupportedProduct(optional_string(error.string),
                                  optional_code<UnsupportedProduct::Reason>(error.code));
    case ErrorKind::PaymentFailed:
        return PaymentFailed(optional_string(error.string),
                             optional_code<PaymentFailed::Code>(error.code));
    case ErrorKind::UnexpectedValue:
        return UnexpectedValue(string(error.string));
    case ErrorKind::TicketError:
        return TicketError(string(error.string), static_cast<TicketError::Code>(error.code->val));
    case ErrorKind::ProviderError:
        return ProviderError(optional_string(error.string),
                             optional_code<ProviderError::Code>(error.code));
    case ErrorKind::ResponseError:
        return ResponseError(string(error.string));
    case ErrorKind::NotFound:
        return NotFound();
    case ErrorKind::InterruptError:
        return InterruptError();
    default:
        return ResponseError(string(error.string));
    }
}

Result<string> string_result(internal::StringResult result) {
    if (result.error) {
        return Result<string>(error(*result.error));
    } else {
        return Result<string>(string(result.value));
    }
}

Result<ServiceResponse> service_result(internal::ServiceResult result) {
    if (result.error) {
        return Result<ServiceResponse>(error(*result.error));
    } else if (result.result) {
        return Result<ServiceResponse>(ServiceResult{
            string(result.result->jwt),
            optional_bytes(result.result->session),
            optional_bytes(result.result->connection_data),
        });
    } else if (result.dialog) {
        variant<Confirmation, Selection, Field> input;
        if (result.dialog->confirmation) {
            input = Confirmation{
                bytes(result.dialog->confirmation->context),
                optional_u32(result.dialog->confirmation->polling_delay_secs),
            };
        } else if (result.dialog->selection) {
            input = Selection{
                convert_vec<DialogOption>(result.dialog->selection->options,
                                          [](internal::DialogOption option) {
                                              return DialogOption{
                                                  string(option.key),
                                                  string(option.label),
                                                  optional_string(option.explanation),
                                              };
                                          }),
                bytes(result.dialog->selection->context),
            };
        } else if (result.dialog->field) {
            input = Field{
                result.dialog->field->type_,
                result.dialog->field->secrecy_level,
                optional_u32(result.dialog->field->min_length),
                optional_u32(result.dialog->field->max_length),
                bytes(result.dialog->field->context),
            };
        } else {
            throw runtime_error("Unexpected dialog variant");
        }

        return Result<ServiceResponse>(Dialog{
            result.dialog->context ? optional(*result.dialog->context) : nullopt,
            optional_string(result.dialog->message),
            result.dialog->image ? optional(Image{
                                       string(result.dialog->image->mime_type),
                                       bytes(result.dialog->image->data),
                                       optional_bytes(result.dialog->image->hhd_uc_data),
                                   })
                                 : nullopt,
            std::move(input),
        });
    } else if (result.redirect) {
        return Result<ServiceResponse>(Redirect{
            string(result.redirect->url),
            bytes(result.redirect->context),
        });
    } else if (result.redirect_handle) {
        return Result<ServiceResponse>(RedirectHandle{
            string(result.redirect_handle->handle),
            bytes(result.redirect_handle->context),
        });
    } else {
        throw runtime_error("Unexpected result variant");
    }
}

template <typename... Ts> struct overloaded : Ts... {
    using Ts::operator()...;
};
template <typename... Ts> overloaded(Ts...) -> overloaded<Ts...>;

internal::AccountReference convert_account_reference(const AccountReference &ref) {
    return visit(
        overloaded{[](const IbanAccountReference &r) {
                       return internal::AccountReference{make_unique<string>(r.iban), nullptr,
                                                         nullptr, to_ptr(r.currency)};
                   },
                   [](const NumberAccountReference &r) {
                       return internal::AccountReference{nullptr, make_unique<string>(r.number),
                                                         nullptr, to_ptr(r.currency)};
                   },
                   [](const MaskedPanAccountReference &r) {
                       return internal::AccountReference{
                           nullptr, nullptr, make_unique<string>(r.maskedPan), to_ptr(r.currency)};
                   }},
        ref);
}

internal::DebtorAccountReference
convert_debtor_account_reference(const DebtorAccountReference &ref) {
    return visit(overloaded{[](const IbanAccountReference &r) {
                     return internal::DebtorAccountReference{r.iban, to_ptr(r.currency)};
                 }},
                 ref);
}
} // namespace

const AccountField::OptionalStringField AccountField::Iban{uint8_t(internal::AccountField::Iban)};
const AccountField::OptionalStringField AccountField::Number{
    uint8_t(internal::AccountField::Number)};
const AccountField::OptionalStringField AccountField::MaskedPan{
    uint8_t(internal::AccountField::MaskedPan)};
const AccountField::OptionalStringField AccountField::Bic{uint8_t(internal::AccountField::Bic)};
const AccountField::OptionalStringField AccountField::BankCode{
    uint8_t(internal::AccountField::BankCode)};
const AccountField::CurrencyField AccountField::Currency{uint8_t(internal::AccountField::Currency)};
const AccountField::OptionalStringField AccountField::Name{uint8_t(internal::AccountField::Name)};
const AccountField::OptionalStringField AccountField::DisplayName{
    uint8_t(internal::AccountField::DisplayName)};
const AccountField::OptionalStringField AccountField::OwnerName{
    uint8_t(internal::AccountField::OwnerName)};
const AccountField::OptionalStringField AccountField::ProductName{
    uint8_t(internal::AccountField::ProductName)};
const AccountField::StatusField AccountField::Status{uint8_t(internal::AccountField::Status)};
const AccountField::TypeField AccountField::Type{uint8_t(internal::AccountField::Type)};

struct AccountFilter::Inner {
    Inner(internal::AccountFilter inner) : inner(std::move(inner)) {}
    internal::AccountFilter inner;
};

AccountFilter::AccountFilter(AccountFilter::Inner inner)
    : inner(make_unique<AccountFilter::Inner>(std::move(inner))) {}
AccountFilter::~AccountFilter() = default;
AccountFilter::AccountFilter(AccountFilter &&) noexcept = default;
AccountFilter &AccountFilter::operator=(AccountFilter &&) noexcept = default;

AccountFilter AccountFilter::operator&&(AccountFilter &&filter) && {
    return AccountFilter(internal::AccountFilter{
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        make_unique<internal::AccountFilter>(std::move(this->inner->inner)),
        make_unique<internal::AccountFilter>(std::move(filter.inner->inner)),
        nullptr,
        nullptr,
    });
}

AccountFilter AccountFilter::operator||(AccountFilter &&filter) && {
    return AccountFilter(internal::AccountFilter{
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        make_unique<internal::AccountFilter>(std::move(this->inner->inner)),
        nullptr,
        make_unique<internal::AccountFilter>(std::move(filter.inner->inner)),
        nullptr,
    });
}

AccountFilter AccountFilter::supports(const SupportedService &service) {
    return AccountFilter(internal::AccountFilter{
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        make_unique<SupportedService>(service),
    });
}

AccountFilter AccountField::OptionalStringField::operator==(const optional<string> &val) const {
    return AccountFilter(internal::AccountFilter{
        make_unique<internal::AccountField>(static_cast<internal::AccountField>(value)),
        nullptr,
        to_ptr(val),
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
    });
}

AccountFilter AccountField::OptionalStringField::operator!=(const optional<string> &val) const {
    return AccountFilter(internal::AccountFilter{
        nullptr,
        make_unique<internal::AccountField>(static_cast<internal::AccountField>(value)),
        to_ptr(val),
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
    });
}

AccountFilter AccountField::CurrencyField::operator==(const string &val) const {
    return AccountFilter(internal::AccountFilter{
        make_unique<internal::AccountField>(static_cast<internal::AccountField>(value)),
        nullptr,
        make_unique<string>(val),
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
    });
}

AccountFilter AccountField::CurrencyField::operator!=(const string &val) const {
    return AccountFilter(internal::AccountFilter{
        nullptr,
        make_unique<internal::AccountField>(static_cast<internal::AccountField>(value)),
        make_unique<string>(val),
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
    });
}

AccountFilter AccountField::StatusField::operator==(const optional<AccountStatus> &val) const {
    return AccountFilter(internal::AccountFilter{
        make_unique<internal::AccountField>(static_cast<internal::AccountField>(value)),
        nullptr,
        nullptr,
        to_ptr(val),
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
    });
}
AccountFilter AccountField::StatusField::operator!=(const optional<AccountStatus> &val) const {
    return AccountFilter(internal::AccountFilter{
        nullptr,
        make_unique<internal::AccountField>(static_cast<internal::AccountField>(value)),
        nullptr,
        to_ptr(val),
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
    });
}

AccountFilter AccountField::TypeField::operator==(const optional<AccountType> &val) const {
    return AccountFilter(internal::AccountFilter{
        make_unique<internal::AccountField>(static_cast<internal::AccountField>(value)),
        nullptr,
        nullptr,
        nullptr,
        to_ptr(val),
        nullptr,
        nullptr,
        nullptr,
        nullptr,
    });
}
AccountFilter AccountField::TypeField::operator!=(const optional<AccountType> &val) const {
    return AccountFilter(internal::AccountFilter{
        nullptr,
        make_unique<internal::AccountField>(static_cast<internal::AccountField>(value)),
        nullptr,
        nullptr,
        to_ptr(val),
        nullptr,
        nullptr,
        nullptr,
        nullptr,
    });
}

namespace internal {
HttpResponse execute_request(const HttpTransport &transport, HttpRequest request) {
    yaxi::HttpRequest req{
        string(request.method),
        string(request.url),
        convert_vec<yaxi::HttpHeader>(request.headers,
                                      [](internal::RequestHeader const &header) {
                                          return yaxi::HttpHeader{string(header.name),
                                                                  bytes(header.value)};
                                      }),
        bytes(request.body),
    };

    yaxi::HttpResponse resp{};
    try {
        resp = transport(req);
    } catch (const std::exception &) {
        throw; // surfaced as RequestError by the cxx shim
    } catch (...) {
        throw std::runtime_error("HTTP transport threw a non-std::exception");
    }

    return HttpResponse{
        resp.status,
        rust_headers(std::move(resp.headers)),
        make_unique<vector<uint8_t>>(std::move(resp.body)),
    };
}
} // namespace internal

struct RoutexClient::Inner {
    rust::Box<internal::RoutexClient> bridge;

    explicit Inner(rust::Box<internal::RoutexClient> b) : bridge(std::move(b)) {}
};

namespace {
// Throws `std::invalid_argument` with the reason from the Rust side, unless it is empty.
void require_valid(const rust::String &error) {
    if (!error.empty()) {
        throw std::invalid_argument(string(error));
    }
}

unique_ptr<string> require_valid_url(const optional<string> &url) {
    auto ptr = to_ptr(url);
    require_valid(validate_url(ptr));
    return ptr;
}

rust::Box<internal::RoutexClient> new_client(HttpTransport transport, const optional<string> &url) {
    auto url_ptr = require_valid_url(url);
#ifdef YAXI_NO_BUILTIN_HTTP
    if (!transport) {
        throw std::invalid_argument("HttpTransport must not be empty");
    }
#endif
    try {
        return new_routex_client(
            transport ? std::make_shared<HttpTransport>(std::move(transport)) : nullptr, url_ptr);
    } catch (const rust::Error &err) {
        throw std::runtime_error(err.what());
    }
}
} // namespace

RoutexClient::RoutexClient(HttpTransport transport, const optional<string> &url)
    : inner(make_unique<Inner>(new_client(std::move(transport), url))) {}

RoutexClient::~RoutexClient() = default;

RoutexClient::RoutexClient(RoutexClient &&) noexcept = default;
RoutexClient &RoutexClient::operator=(RoutexClient &&) noexcept = default;

/**
 * System version for the currently established session
 */
optional<string> RoutexClient::systemVersion(const string &ticketId) const {
    return optional_string(inner->bridge->system_version(ticketId));
};

optional<TraceId> RoutexClient::traceId() const {
    return optional_bytes(inner->bridge->trace_id());
}

Result<string> RoutexClient::trace(const string &ticket) const {
    return string_result(inner->bridge->invocation_trace(ticket));
}

Result<string> RoutexClient::trace(const string &ticket, const TraceId &traceId) const {
    return string_result(inner->bridge->trace(ticket, traceId));
}

void RoutexClient::setRedirectUri(const string &redirectUri) {
    require_valid(inner->bridge->set_redirect_uri(redirectUri));
}

void RoutexClient::setRecurringConsents(bool enabled) {
    inner->bridge->set_recurring_consents(enabled);
}

Result<string> RoutexClient::registerRedirectUri(const string &ticket, const string &handle,
                                                 const string &redirectUri) const {
    return string_result(inner->bridge->register_redirect_uri(ticket, handle, redirectUri));
}

Result<vector<ConnectionInfo>>
RoutexClient::search(const string &ticket, const vector<SearchFilter> &filters, bool ibanDetection,
                     const optional<size_t> &limit, const vector<Details> &details) const {
    auto result = inner->bridge->search(
        ticket,
        convert_vec<internal::SearchFilter>(
            filters,
            [](SearchFilter filter) {
                return visit(
                    overloaded{
                        [](const CountriesSearchFilter &f) {
                            return internal::SearchFilter{
                                make_unique<vector<string>>(f.countries),
                                nullptr,
                                nullptr,
                                nullptr,
                                nullptr,
                            };
                        },
                        [](const NameSearchFilter &f) {
                            return internal::SearchFilter{
                                nullptr, make_unique<string>(f.name), nullptr, nullptr, nullptr,
                            };
                        },
                        [](const BicSearchFilter &f) {
                            return internal::SearchFilter{
                                nullptr, nullptr, make_unique<string>(f.bic), nullptr, nullptr,
                            };
                        },
                        [](const BankCodeSearchFilter &f) {
                            return internal::SearchFilter{
                                nullptr, nullptr, nullptr, make_unique<string>(f.bankCode), nullptr,
                            };
                        },
                        [](const TermSearchFilter &f) {
                            return internal::SearchFilter{
                                nullptr, nullptr, nullptr, nullptr, make_unique<string>(f.term),
                            };
                        }},
                    filter);
            }),
        ibanDetection, limit ? make_unique<Usize>(Usize{std::move(*limit)}) : nullptr, details);

    if (result.error) {
        return Result<vector<ConnectionInfo>>(error(*result.error));
    } else {
        return Result<vector<ConnectionInfo>>(
            convert_vec<ConnectionInfo>(result.value, convert_connection_info));
    }
}

Result<ConnectionInfo> RoutexClient::info(const string &ticket, ConnectionId connectionId) const {
    auto result = inner->bridge->info(ticket, connectionId);

    if (result.error) {
        return Result<ConnectionInfo>(error(*result.error));
    } else {
        return Result<ConnectionInfo>(convert_connection_info(*result.value));
    }
}

Result<ServiceResponse>
RoutexClient::accounts(const std::variant<Credentials, ConnectionData> &access,
                       const string &ticket, const vector<AccountField> &fields,
                       const optional<AccountFilter> &filter, const optional<Session> &session,
                       const optional<bool> &recurringConsents) const {
    auto convertedFields = convert_vec<internal::AccountField>(
        fields, [](uint8_t field) { return static_cast<internal::AccountField>(field); });
    auto convertedFilter =
        filter ? make_unique<internal::AccountFilter>(std::move(filter->inner->inner)) : nullptr;

    return visit(overloaded{[&](const Credentials &credentials) {
                                return service_result(inner->bridge->accounts(
                                    credentials.connectionId, to_ptr(credentials.userId),
                                    to_ptr(credentials.password),
                                    to_ptr(credentials.connectionData), ticket, convertedFields,
                                    convertedFilter, to_ptr(session),
                                    to_tri_bool(recurringConsents)));
                            },
                            [&](const ConnectionData &connectionData) {
                                return service_result(inner->bridge->accounts_without_credentials(
                                    connectionData, ticket, convertedFields, convertedFilter,
                                    to_ptr(session)));
                            }},
                 access);
}

Result<ServiceResponse> RoutexClient::respondAccounts(const string &ticket,
                                                      const InputContext &context,
                                                      const string &response) const {
    return service_result(inner->bridge->respond_accounts(ticket, context, response));
}

Result<ServiceResponse> RoutexClient::confirmAccounts(const string &ticket,
                                                      const ConfirmationContext &context) const {
    return service_result(inner->bridge->confirm_accounts(ticket, context));
}

Result<ServiceResponse>
RoutexClient::balances(const std::variant<Credentials, ConnectionData> &access,
                       const string &ticket, const AccountReference &account,
                       const optional<Session> &session,
                       const optional<bool> &recurringConsents) const {
    auto convertedAccount = convert_account_reference(account);

    return visit(overloaded{[&](const Credentials &credentials) {
                                return service_result(inner->bridge->balances(
                                    credentials.connectionId, to_ptr(credentials.userId),
                                    to_ptr(credentials.password),
                                    to_ptr(credentials.connectionData), ticket, convertedAccount,
                                    to_ptr(session), to_tri_bool(recurringConsents)));
                            },
                            [&](const ConnectionData &connectionData) {
                                return service_result(inner->bridge->balances_without_credentials(
                                    connectionData, ticket, convertedAccount, to_ptr(session)));
                            }},
                 access);
}

Result<ServiceResponse> RoutexClient::respondBalances(const string &ticket,
                                                      const InputContext &context,
                                                      const string &response) const {
    return service_result(inner->bridge->respond_balances(ticket, context, response));
}

Result<ServiceResponse> RoutexClient::confirmBalances(const string &ticket,
                                                      const ConfirmationContext &context) const {
    return service_result(inner->bridge->confirm_balances(ticket, context));
}

Result<ServiceResponse>
RoutexClient::transactions(const std::variant<Credentials, ConnectionData> &access,
                           const string &ticket, const optional<Session> &session,
                           const optional<bool> &recurringConsents) const {
    return visit(
        overloaded{[&](const Credentials &credentials) {
                       return service_result(inner->bridge->transactions(
                           credentials.connectionId, to_ptr(credentials.userId),
                           to_ptr(credentials.password), to_ptr(credentials.connectionData), ticket,
                           to_ptr(session), to_tri_bool(recurringConsents)));
                   },
                   [&](const ConnectionData &connectionData) {
                       return service_result(inner->bridge->transactions_without_credentials(
                           connectionData, ticket, to_ptr(session)));
                   }},
        access);
}

Result<ServiceResponse> RoutexClient::respondTransactions(const string &ticket,
                                                          const InputContext &context,
                                                          const string &response) const {
    return service_result(inner->bridge->respond_transactions(ticket, context, response));
}

Result<ServiceResponse>
RoutexClient::confirmTransactions(const string &ticket, const ConfirmationContext &context) const {
    return service_result(inner->bridge->confirm_transactions(ticket, context));
}

Result<ServiceResponse>
RoutexClient::standingOrders(const Credentials &credentials, const string &ticket,
                             const optional<Session> &session,
                             const optional<bool> &recurringConsents) const {
    return service_result(inner->bridge->standing_orders(
        credentials.connectionId, to_ptr(credentials.userId), to_ptr(credentials.password),
        to_ptr(credentials.connectionData), ticket, to_ptr(session),
        to_tri_bool(recurringConsents)));
}

Result<ServiceResponse> RoutexClient::respondStandingOrders(const string &ticket,
                                                            const InputContext &context,
                                                            const string &response) const {
    return service_result(inner->bridge->respond_standing_orders(ticket, context, response));
}

Result<ServiceResponse>
RoutexClient::confirmStandingOrders(const string &ticket,
                                    const ConfirmationContext &context) const {
    return service_result(inner->bridge->confirm_standing_orders(ticket, context));
}

Result<ServiceResponse>
RoutexClient::collectPayment(const Credentials &credentials, const string &ticket,
                             const optional<DebtorAccountReference> &account,
                             const optional<Session> &session,
                             const optional<bool> &recurringConsents) const {
    return service_result(inner->bridge->collect_payment(
        credentials.connectionId, to_ptr(credentials.userId), to_ptr(credentials.password),
        to_ptr(credentials.connectionData), ticket,
        account ? make_unique<internal::DebtorAccountReference>(
                      convert_debtor_account_reference(*account))
                : nullptr,
        to_ptr(session), to_tri_bool(recurringConsents)));
}

Result<ServiceResponse> RoutexClient::respondCollectPayment(const string &ticket,
                                                            const InputContext &context,
                                                            const string &response) const {
    return service_result(inner->bridge->respond_collect_payment(ticket, context, response));
}

Result<ServiceResponse>
RoutexClient::confirmCollectPayment(const string &ticket,
                                    const ConfirmationContext &context) const {
    return service_result(inner->bridge->confirm_collect_payment(ticket, context));
}

Result<ServiceResponse> RoutexClient::transfer(
    const Credentials &credentials, const string &ticket, const PaymentProduct &product,
    const vector<TransferDetails> &details, const optional<DebtorAccountReference> &debtorAccount,
    const optional<string> &debtorName,
    const optional<chrono::time_point<chrono::system_clock>> &requestedExecutionDate,
    const optional<Session> &session, const optional<bool> &recurringConsents) const {
    return service_result(inner->bridge->transfer(
        credentials.connectionId, to_ptr(credentials.userId), to_ptr(credentials.password),
        to_ptr(credentials.connectionData), ticket, product,
        convert_vec<internal::TransferDetails>(
            details,
            [](TransferDetails details) {
                return internal::TransferDetails{
                    to_ptr(details.endToEndIdentification),
                    make_unique<string>(details.amount),
                    make_unique<string>(details.currency),
                    make_unique<string>(details.creditorIban),
                    to_ptr(details.creditorAgentBic),
                    make_unique<string>(details.creditorName),
                    details.creditorAddress ? make_unique<string>(details.creditorAddress->townName)
                                            : nullptr,
                    details.creditorAddress ? make_unique<string>(details.creditorAddress->country)
                                            : nullptr,
                    to_ptr(details.remittance),
                    to_ptr(details.chargeBearer),
                };
            }),
        debtorAccount ? make_unique<internal::DebtorAccountReference>(
                            convert_debtor_account_reference(*debtorAccount))
                      : nullptr,
        to_ptr(debtorName),
        requestedExecutionDate
            ? make_unique<I64>(I64{chrono::duration_cast<chrono::seconds>(
                                       (*requestedExecutionDate).time_since_epoch())
                                       .count()})
            : nullptr,
        to_ptr(session), to_tri_bool(recurringConsents)));
}

Result<ServiceResponse> RoutexClient::respondTransfer(const string &ticket,
                                                      const InputContext &context,
                                                      const string &response) const {
    return service_result(inner->bridge->respond_transfer(ticket, context, response));
}

Result<ServiceResponse> RoutexClient::confirmTransfer(const string &ticket,
                                                      const ConfirmationContext &context) const {
    return service_result(inner->bridge->confirm_transfer(ticket, context));
}
} // namespace yaxi
