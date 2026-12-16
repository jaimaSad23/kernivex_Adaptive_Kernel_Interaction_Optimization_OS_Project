#include "test_framework.hpp"
#include "kernivex/process/session.hpp"
#include "kernivex/core/text.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>
#include <ranges>

using namespace kernivex;
using namespace kernivex::process;
using namespace std::chrono_literals;
using protocol::Type;
namespace {
template<class T> T take(core::Result<T> result) {
    if (!result) throw testing::TestFailure(result.error().to_string());
    return std::move(result).value();
}
void check(core::Result<void> result) {
    if (!result) throw testing::TestFailure(result.error().to_string());
}
std::filesystem::path consumer_exe() { return take(sibling_executable(L"kernivex_consumer.exe")); }
std::filesystem::path test_exe() { return take(sibling_executable(L"kernivex_tests.exe")); }
struct FaultEnv {
    explicit FaultEnv(const wchar_t* mode) {
        // Every CTest case has its own process; this variable is test-only.
        KX_CHECK(::SetEnvironmentVariableW(L"KERNIVEX_M04_TEST_FAULT", mode));
    }
    ~FaultEnv() { ::SetEnvironmentVariableW(L"KERNIVEX_M04_TEST_FAULT", nullptr); }
    FaultEnv(const FaultEnv&) = delete;
    FaultEnv& operator=(const FaultEnv&) = delete;
};
core::UniqueHandle raw_client(const SessionId& id) {
    auto name = control_name(id);
    core::UniqueHandle client(::CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
        OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr));
    if (!client) throw testing::TestFailure(core::Error::last_win32("raw control client").to_string());
    return client;
}
void write_raw(HANDLE client, std::span<const std::uint8_t> bytes) {
    DWORD written = 0;
    KX_CHECK(::WriteFile(client, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr));
    KX_CHECK(written == bytes.size()); // test only: small writes fit the empty pipe buffer
}
}

// Test-only child entry. Called from kernivex_tests before normal test dispatch.
// No fault switches or environment-controlled behavior in kernivex_consumer.exe.
int run_m04_fault_child(int argc, wchar_t** argv) {
    if (argc != 2) return -1;
    auto id = parse_id(argv[1]);
    if (!id) return -1;
    wchar_t mode[40]{};
    const DWORD n = ::GetEnvironmentVariableW(L"KERNIVEX_M04_TEST_FAULT", mode, 40);
    if (n == 0 || n >= 40) return -1;
    const std::wstring_view fault(mode, n);
    try {
        if (fault == L"exit_before_connect") return 42;
        if (fault == L"ignore_shutdown") {
            memory::Budget budget;
            auto child = take(ConsumerSession::start(id.value(), budget, after(startup_timeout)));
            ::Sleep(15000); // parent must terminate this test-owned child well before it exits
            return 0;
        }
        memory::Budget budget;
        auto channel = take(ControlChannel::connect(id.value(), budget, after(startup_timeout)));
        if (fault == L"connect_only") { ::Sleep(15000); return 0; }
        auto hello = take(channel->receive(after(startup_timeout)));
        auto identity = take(decode_hello(hello, id.value()));
        if (fault == L"no_hello_ack") { ::Sleep(15000); return 0; }
        if (fault == L"wrong_token") {
            identity.token[0] ^= 1;
            check(channel->send(Type::hello_ack, initial_epoch, hello_payload(identity), after(startup_timeout)));
            ::Sleep(15000); // let parent reject the ACK rather than race peer exit
            return 0;
        }
    } catch (...) { return exit_code::kRuntimeError; }
    return exit_code::kUsageError;
}

KX_TEST(m04_identity_and_names) {
    const auto first = take(new_identity());
    const auto second = take(new_identity());
    KX_CHECK(first.id != second.id);
    KX_CHECK(first.token != second.token);
    KX_CHECK(first.id != first.token);
    const auto text = id_hex(first.id);
    KX_CHECK(text.size() == 32);
    KX_CHECK(take(parse_id(text)) == first.id);
    KX_CHECK(!parse_id(L"bad-id"));
    auto invalid = text;
    invalid[0] = L'G';
    KX_CHECK(!parse_id(invalid));
    KX_CHECK(control_name(first.id) == L"\\\\.\\pipe\\kernivex-" + text + L"-control");
}
KX_TEST(m04_current_user_dacl) {
    auto security = take(CurrentUserSecurity::create());
    auto sa = security.attributes();
    KX_CHECK(sa.bInheritHandle == FALSE);
    BOOL present = FALSE, defaulted = FALSE;
    PACL dacl = nullptr;
    KX_CHECK(::GetSecurityDescriptorDacl(sa.lpSecurityDescriptor, &present, &dacl, &defaulted));
    KX_CHECK(present && dacl && dacl->AceCount == 1);
    SECURITY_DESCRIPTOR_CONTROL flags{};
    DWORD revision = 0;
    KX_CHECK(::GetSecurityDescriptorControl(sa.lpSecurityDescriptor, &flags, &revision));
    KX_CHECK((flags & SE_DACL_PROTECTED) != 0);
    void* ace_ptr = nullptr;
    KX_CHECK(::GetAce(dacl, 0, &ace_ptr));
    auto* ace = static_cast<ACCESS_ALLOWED_ACE*>(ace_ptr);
    KX_CHECK(ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE);
    core::UniqueHandle token;
    KX_CHECK(::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, token.put()));
    DWORD bytes = 0;
    KX_CHECK(!::GetTokenInformation(token.get(), TokenUser, nullptr, 0, &bytes));
    KX_CHECK(bytes > 0 && bytes <= 65536);
    std::vector<std::uint8_t> info(bytes);
    KX_CHECK(::GetTokenInformation(token.get(), TokenUser, info.data(), bytes, &bytes));
    KX_CHECK(::EqualSid(&ace->SidStart, reinterpret_cast<TOKEN_USER*>(info.data())->User.Sid));
}
KX_TEST(m04_quoting_and_deadline) {
    KX_CHECK(quote_argument(L"") == L"\"\"");
    KX_CHECK(quote_argument(L"a b") == L"\"a b\"");
    KX_CHECK(quote_argument(L"a\"b") == L"\"a\\\"b\"");
    KX_CHECK(quote_argument(L"a\\") == L"\"a\\\\\"");
    KX_CHECK(remaining_ms(after(-1ms)) == 0);
    KX_CHECK(remaining_ms(after(5s)) <= 5000);
}
KX_TEST(m04_lifecycle) {
    Lifecycle life;
    KX_CHECK(!life.advance(State::ready));
    KX_CHECK(life.state() == State::init);
    check(life.advance(State::spawned));
    check(life.advance(State::handshake));
    check(life.advance(State::ready));
    check(life.advance(State::running));
    KX_CHECK(!life.advance(State::ready));
    check(life.advance(State::draining));
    check(life.advance(State::closed));
    KX_CHECK(!life.advance(State::aborting));
    Lifecycle failed;
    check(failed.advance(State::aborting));
    check(failed.advance(State::closed));
    KX_CHECK(!failed.advance(State::spawned));
}
KX_TEST(m04_handshake_payload_validation) {
    const auto identity = take(new_identity());
    auto payload = hello_payload(identity);
    protocol::FrameView hello{{Type::hello, initial_epoch, 1, 0}, payload};
    auto decoded = take(decode_hello(hello, identity.id));
    KX_CHECK(decoded.token == identity.token);
    auto wrong = identity.id;
    wrong[0] ^= 1;
    KX_CHECK(!decode_hello(hello, wrong));
    hello.fields.type = Type::hello_ack;
    check(validate_hello_ack(hello, identity));
    payload[16] ^= 1;
    KX_CHECK(!validate_hello_ack(hello, identity));
    payload[16] ^= 1;
    hello.fields.epoch = 2;
    KX_CHECK(!validate_hello_ack(hello, identity));
    hello.fields.epoch = initial_epoch;
    hello.payload = std::span<const std::uint8_t>(payload).first(31);
    KX_CHECK(!validate_hello_ack(hello, identity));
    protocol::FrameView shutdown{{Type::shutdown, initial_epoch, 2, 0}, identity.id};
    check(validate_shutdown(shutdown, Type::shutdown, identity.id));
    KX_CHECK(!validate_shutdown(shutdown, Type::shutdown_ack, identity.id));
}
KX_TEST(m04_control_first_instance_and_budget) {
    const auto id = take(new_identity()).id;
    memory::Budget budget;
    auto server = take(ControlChannel::listen(id, budget));
    KX_CHECK(budget.usage().current == protocol::max_frame);
    KX_CHECK(!ControlChannel::listen(id, budget));
    server.reset();
    KX_CHECK(budget.usage().current == 0);
    memory::Budget insufficient(protocol::max_frame - 1);
    KX_CHECK(!ControlChannel::listen(id, insufficient));
    KX_CHECK(insufficient.usage().current == 0);
    // Failed allocation must release the pipe's name.
    server = take(ControlChannel::listen(id, budget));
}
KX_TEST(m04_control_round_trip) {
    const auto id = take(new_identity()).id;
    memory::Budget budget;
    auto server = take(ControlChannel::listen(id, budget));
    auto client = take(ControlChannel::connect(id, budget, after(5s)));
    check(server->accept(::GetCurrentProcessId(), nullptr, after(5s)));
    const std::array<std::uint8_t, 3> payload{0, 1, 255};
    check(server->send(Type::feedback, initial_epoch, payload, after(5s)));
    auto frame = take(client->receive(after(5s)));
    KX_CHECK(frame.fields.sequence == 1 && frame.fields.type == Type::feedback);
    KX_CHECK(std::ranges::equal(frame.payload, payload));
    // Sending a borrowed payload back is allowed; codec handles aliasing.
    check(client->send(Type::feedback, initial_epoch, frame.payload, after(5s)));
    frame = take(server->receive(after(5s)));
    KX_CHECK(frame.fields.sequence == 1 && std::ranges::equal(frame.payload, payload));
    check(server->send(Type::feedback, 2, {}, after(5s)));
    frame = take(client->receive(after(5s)));
    KX_CHECK(frame.fields.sequence == 2 && frame.fields.epoch == 2 && frame.payload.empty());
}
KX_TEST(m04_control_fragmentation) {
    const auto id = take(new_identity()).id;
    memory::Budget budget;
    auto server = take(ControlChannel::listen(id, budget));
    auto client = raw_client(id);
    check(server->accept(::GetCurrentProcessId(), nullptr, after(5s)));
    std::array<std::uint8_t, 80> wire{};
    const std::array<std::uint8_t, 7> payload{1, 2, 3, 4, 5, 6, 7};
    auto size = take(protocol::encode(protocol::Channel::control, {Type::feedback, 1, 1, 0}, payload, wire));
    auto bytes = std::span<const std::uint8_t>(wire).first(size);
    write_raw(client.get(), bytes.first(3));
    write_raw(client.get(), bytes.subspan(3, 38));
    write_raw(client.get(), bytes.subspan(41));
    auto frame = take(server->receive(after(5s)));
    KX_CHECK(frame.fields.sequence == 1 && std::ranges::equal(frame.payload, payload));
}
KX_TEST(m04_control_rejects_malformed_frames) {
    for (int fault = 0; fault < 3; ++fault) {
        const auto id = take(new_identity()).id;
        memory::Budget budget;
        auto server = take(ControlChannel::listen(id, budget));
        auto client = raw_client(id);
        check(server->accept(::GetCurrentProcessId(), nullptr, after(5s)));
        std::array<std::uint8_t, 80> wire{};
        const std::array<std::uint8_t, 2> payload{1, 2};
        auto n = take(protocol::encode(protocol::Channel::control,
            {Type::feedback, 1, static_cast<std::uint64_t>(fault == 2 ? 2 : 1), 0}, payload, wire));
        if (fault == 0) wire[4] = 2; // unsupported version
        if (fault == 1) wire[n - 1] ^= 1; // bad CRC
        write_raw(client.get(), std::span<const std::uint8_t>(wire).first(n));
        const auto result = server->receive(after(5s));
        KX_CHECK(!result && result.error().exit_code() == exit_code::kIntegrityFailure);
        KX_CHECK(!server->connected());
    }
}
KX_TEST(m04_connect_and_accept_timeout) {
    const auto id = take(new_identity()).id;
    memory::Budget budget;
    auto absent = ControlChannel::connect(id, budget, after(50ms));
    KX_CHECK(!absent && absent.error().exit_code() == exit_code::kTimeout);
    auto server = take(ControlChannel::listen(id, budget));
    const auto result = server->accept(::GetCurrentProcessId(), nullptr, after(50ms));
    KX_CHECK(!result && result.error().exit_code() == exit_code::kTimeout);
    KX_CHECK(!server->connected());
    server.reset();
    KX_CHECK(budget.usage().current == 0);
}
KX_TEST(m04_control_cancel_read_timeout) {
    const auto id = take(new_identity()).id;
    memory::Budget budget;
    auto server = take(ControlChannel::listen(id, budget));
    auto client = take(ControlChannel::connect(id, budget, after(5s)));
    check(server->accept(::GetCurrentProcessId(), nullptr, after(5s)));
    const auto result = server->receive(after(50ms));
    KX_CHECK(!result && result.error().exit_code() == exit_code::kTimeout);
    KX_CHECK(!server->connected());
    server.reset(); client.reset();
    KX_CHECK(budget.usage().current == 0);
}
KX_TEST(m04_reject_foreign_pid) {
    const auto id = take(new_identity()).id;
    memory::Budget budget;
    auto server = take(ControlChannel::listen(id, budget));
    FaultEnv fault(L"connect_only");
    auto child = take(ChildProcess::spawn(test_exe(), id));
    KX_CHECK(child->pid() != ::GetCurrentProcessId());
    const auto result = server->accept(::GetCurrentProcessId(), child->handle(), after(5s));
    KX_CHECK(!result && result.error().exit_code() == exit_code::kIntegrityFailure);
    KX_CHECK(!server->connected());
    check(child->terminate(after(2s)));
}
KX_TEST(m04_spawn_failure) {
    const auto id = take(new_identity()).id;
    const auto missing = consumer_exe().parent_path() / (id_hex(id) + L"-missing.exe");
    auto result = ChildProcess::spawn(missing, id);
    KX_CHECK(!result && result.error().exit_code() == exit_code::kRuntimeError);
}
KX_TEST(m04_real_session_shutdown) {
    memory::Budget budget;
    auto session = take(ProducerSession::start(consumer_exe(), budget, after(startup_timeout)));
    KX_CHECK(session->state() == State::ready);
    KX_CHECK(session->child_pid() != 0 && session->child_pid() != ::GetCurrentProcessId());
    KX_CHECK(::WaitForSingleObject(session->child_handle(), 0) == WAIT_TIMEOUT);
    check(session->shutdown(after(shutdown_timeout)));
    KX_CHECK(session->state() == State::closed);
    KX_CHECK(session->child_handle() == nullptr && session->control() == nullptr);
    KX_CHECK(budget.usage().current == 0);
    check(session->shutdown(after(shutdown_timeout))); // idempotent
}
KX_TEST(m04_reject_wrong_token) {
    memory::Budget budget;
    FaultEnv fault(L"wrong_token");
    auto session = ProducerSession::start(test_exe(), budget, after(startup_timeout));
    KX_CHECK(!session && session.error().exit_code() == exit_code::kIntegrityFailure);
    KX_CHECK(budget.usage().current == 0);
}
KX_TEST(m04_handshake_timeout) {
    memory::Budget budget;
    FaultEnv fault(L"no_hello_ack");
    auto session = ProducerSession::start(test_exe(), budget, after(3s));
    KX_CHECK(!session && session.error().exit_code() == exit_code::kTimeout);
    KX_CHECK_MSG(session.error().operation() == "ReadFile(control)", session.error().to_string());
    KX_CHECK(budget.usage().current == 0);
}
KX_TEST(m04_child_exit_before_connect) {
    memory::Budget budget;
    FaultEnv fault(L"exit_before_connect");
    auto session = ProducerSession::start(test_exe(), budget, after(startup_timeout));
    KX_CHECK(!session && session.error().exit_code() == exit_code::kRuntimeError);
    KX_CHECK(budget.usage().current == 0);
}
KX_TEST(m04_ignored_shutdown_terminates_child) {
    memory::Budget budget;
    FaultEnv fault(L"ignore_shutdown");
    auto session = take(ProducerSession::start(test_exe(), budget, after(startup_timeout)));
    // Duplicate ONLY the test-owned child's handle for post-cleanup verification.
    core::UniqueHandle observe;
    KX_CHECK(::DuplicateHandle(::GetCurrentProcess(), session->child_handle(), ::GetCurrentProcess(),
        observe.put(), 0, FALSE, DUPLICATE_SAME_ACCESS));
    const auto result = session->shutdown(after(150ms));
    KX_CHECK(!result && result.error().exit_code() == exit_code::kTimeout);
    KX_CHECK(session->state() == State::closed);
    KX_CHECK(::WaitForSingleObject(observe.get(), 0) == WAIT_OBJECT_0);
    DWORD code = 0;
    KX_CHECK(::GetExitCodeProcess(observe.get(), &code));
    KX_CHECK(code == exit_code::kRuntimeError);
    KX_CHECK(budget.usage().current == 0);
}
KX_TEST(m04_unexpected_peer_exit) {
    memory::Budget budget;
    auto session = take(ProducerSession::start(consumer_exe(), budget, after(startup_timeout)));
    KX_CHECK(::TerminateProcess(session->child_handle(), 42));
    KX_CHECK(::WaitForSingleObject(session->child_handle(), 2000) == WAIT_OBJECT_0);
    const auto result = session->shutdown(after(shutdown_timeout));
    KX_CHECK(!result && result.error().exit_code() == exit_code::kRuntimeError);
    KX_CHECK(session->state() == State::closed && budget.usage().current == 0);
}
KX_TEST(m04_repeated_sessions_release_budget) {
    memory::Budget budget;
    for (int i = 0; i < 8; ++i) {
        auto session = take(ProducerSession::start(consumer_exe(), budget, after(startup_timeout)));
        check(session->shutdown(after(shutdown_timeout)));
        KX_CHECK(budget.usage().current == 0);
    }
    KX_CHECK(budget.usage().peak == protocol::max_frame);
}
