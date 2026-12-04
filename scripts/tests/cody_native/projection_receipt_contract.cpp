// Exercise activity and account receivers with a deterministic clock and lost UDP receipts.
#include "LUNASHELL_device_snapshot.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "projection_vectors.inc"
#include "LUNASHELL_snapshot_aging.hpp"
#include "LUNASHELL_codex_presence.hpp"

using LUNASHELL::codex_presence::find_profile;
static_assert(find_profile(false, false, 0));   // Prefer the compact exchange on a new association.
static_assert(!find_profile(false, true, 1));   // A legacy broker can answer the second probe.
static_assert(find_profile(false, false, 2));   // Loss during discovery still offers the new format.
static_assert(find_profile(true, true, 1));     // One unanswered heartbeat cannot demote a live link.
static_assert(!find_profile(true, false, 2));   // An established legacy link keeps its agreed format.

namespace LUNASHELL::codex_saved {
// peer: Synthetic paired PC. Sample: Published observation; this fixture has no persistence layer.
void remember_weekly(const char *, const CodexWeeklyLimitSnapshot &) {}
void remember_account(const char *, const CodexAccountSnapshot &) {}
void remember_vouchers(const char *, const CodexVoucherSnapshot &) {}
void observe_account_series(const char *, uint64_t, int64_t) {}
}

namespace {
constexpr esp_err_t ESP_ERR_INVALID_CRC = 0x109;
constexpr size_t kMaximumActivityDatagramBytes = 2048;
constexpr size_t kMaximumEventDatagramBytes = 4096;
constexpr unsigned kPluginPort = 42118;
constexpr size_t kMaximumDatagramBytes = 512;
constexpr int64_t kReadyExpiryUs = 8'000'000;
constexpr uint64_t kLastAccountEpoch = 253402300799;
constexpr char kAccountPrefix[] = "CCP1|ACCOUNT|", kAccountSubscriptionPrefix[] = "CCP1|ACCOUNT2|";
constexpr char kVoucherPrefix[] = "CCP1|VOUCHERS|";
enum class AccountPacket : uint8_t { WeeklyLimit, Summary, Subscription, Vouchers };
enum class WeeklyLimitExchange : uint8_t { Idle, Requested, Received };
enum class VoucherExchange : uint8_t { Idle, Requested, Received };
enum class AllowanceCapability : uint8_t { Legacy = 1, ExtendedDays = 2, Subscription = 3 };
WeeklyLimitExchange s_weekly_limit_exchange = WeeklyLimitExchange::Idle;
VoucherExchange s_voucher_exchange = VoucherExchange::Idle;
AllowanceCapability s_allowance_capability = AllowanceCapability::Subscription;
bool s_account_received_for_nonce = false;
char s_published_allowance_proof[65]{}, s_published_account_proof[65]{}, s_published_voucher_proof[65]{};
int64_t s_last_ready_at_us = 0, s_allowance_requested_at_us = 0, s_vouchers_requested_at_us = 0;
LUNASHELL::CodexAccountSnapshot s_account_candidate;
LUNASHELL::CodexVoucherSnapshot s_voucher_candidate;
LUNASHELL::CodexAccountSnapshot account_report;
LUNASHELL::CodexWeeklyLimitSnapshot weekly_report;
LUNASHELL::CodexVoucherSnapshot voucher_report;
int weekly_publications = 0, account_publications = 0, voucher_publications = 0;
bool reject_weekly_publication = false;
std::mutex s_mutex;
char s_event_proof_input[4097]{}, s_event_parse_buffer[4097]{}, s_event_ack_packet[513]{};
char s_published_activity_proof[65]{}, s_published_technical_proof[65]{}, s_ready_nonce[33]{};
bool s_activity_received_for_nonce = false, s_technical_received_for_nonce = false;
struct { uint8_t link_key[32]{}; } s_persisted_link;
LUNASHELL::CodexLinkSnapshot s_link_snapshot;
LUNASHELL::CodexTechnicalSnapshot s_technical_snapshot;
int activity_publications = 0, technical_publications = 0;
int64_t now_us = 1000000;
int64_t technical_publication_us = 0;
bool lose_receipt = true;
std::vector<std::string> emitted;
struct sockaddr_in { unsigned sin_addr = 1, sin_port = kPluginPort; };
unsigned ntohs(unsigned port) { return port; }
struct in_addr { uint32_t s_addr = 0; };
constexpr uint32_t INADDR_BROADCAST = UINT32_MAX;
constexpr int AF_INET = 2;
// Only the all-ones address is converted by the helper; it has the same bytes in either order.
uint32_t htonl(uint32_t value) { return value; }
// Synthetic IPv4 parser at the host fixture's socket boundary.
int inet_pton(int family, const char *text, in_addr *address)
{
    if (family != AF_INET) return -1;
    if (std::strcmp(text, "192.0.2.10") == 0) address->s_addr = 10;
    else if (std::strcmp(text, "192.0.2.20") == 0) address->s_addr = 20;
    else return 0;
    return 1;
}
int64_t esp_timer_get_time() { return now_us; }
LUNASHELL::codex_presence::FindExchange s_find_exchange{};
LUNASHELL::ConnectivityObservation s_ready_connectivity{};
uint32_t s_find_retries_sent = 0, last_find_destination = 0;
int64_t s_next_find_at_us = 0;
esp_err_t retry_observed = ESP_OK;
unsigned retry_reads = 0;

#define ESP_LOGI(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
using State = LUNASHELL::CodexLinkState;
enum class Command { None };
enum class ObservationCapability : uint8_t { AppPresence, WeeklyLimit, Vouchers };
Command s_pending = Command::None;
bool s_link_present = true, s_candidate_present = false;
char s_counter_retry_nonce[33]{};
sockaddr_in s_counter_retry_source{};
int64_t s_counter_retry_at_us = 0;
unsigned s_counter_retries = 0;
enum class InboundCommand { Maintenance };

// source: Fixture's authenticated READY endpoint.
// device: Recipient from the incoming packet.
// pc: Signed broker identity.
// nonce: Signed current poll.
// command: Maintenance projection, distinct from questions.
esp_err_t admitEventEnvelopeLocked(const sockaddr_in &source, const char *device, const char *pc,
                                   const char *nonce, InboundCommand)
{
    return source.sin_addr == 1 && source.sin_port == kPluginPort &&
        std::strcmp(device, s_link_snapshot.device_id) == 0 && std::strcmp(pc, s_link_snapshot.paired_pc_id) == 0 &&
        std::strcmp(nonce, s_ready_nonce) == 0 ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t decodeHex(const char *value, uint8_t *output, size_t output_size);

// key: Test pairing context supplied by the caller.
// size: Exact link-key width.
// canonical: Complete canonical input from the real firmware receiver or receipt encoder.
// result: Known-answer SHA-256 HMAC generated by the Python broker for that precise input.
// Exception: Returns an authentication error for any unmatched message.
esp_err_t hmacSha256(const uint8_t *, size_t size, const char *canonical, uint8_t *result)
{
    for (const auto &entry : authentic_vectors) {
        if (size == 32 && std::strcmp(canonical, entry.input) == 0) return decodeHex(entry.tag, result, 32);
    }
    return ESP_ERR_INVALID_CRC;
}

// payload: Real wire receipt emitted by the receiver.
// address: Fixture address.
// port: Fixture port.
// operation: Transport's diagnostic label.
// Exception: One receipt per stage is dropped after recording its bytes.
esp_err_t sendDatagram(const char *payload, unsigned, unsigned, const char *)
{
    emitted.emplace_back(payload);
    if (lose_receipt) { lose_receipt = false; return ESP_FAIL; }
    return ESP_OK;
}

esp_err_t sendDatagram(const char *payload, in_addr address, unsigned port, const char *operation)
{
    last_find_destination = address.s_addr;
    return sendDatagram(payload, address.s_addr, port, operation);
}

esp_err_t publishLinkObservationLocked() { ++activity_publications; return ESP_OK; }

#define CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION 1
const char *s_name_executor = "available";
unsigned s_inbox_offset = 2;
char s_inbox_dismiss[33] = "11111111111111111111111111111111";

#include "projection_receivers.inc"

// condition: Required observable result from the actual firmware handlers.
// message: Failing transport contract.
// Exception: Exits with a failure if a receiver republishes or confirms the wrong packet.
void require(bool condition, const char *message)
{
    if (!condition) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
} // namespace

LUNASHELL::DeviceSnapshotService &LUNASHELL::DeviceSnapshotService::instance()
{
    static DeviceSnapshotService owner;
    return owner;
}

// technical: Actual data delivered to the host double for the firmware snapshot owner.
esp_err_t LUNASHELL::DeviceSnapshotService::reportCodexTechnical(const CodexTechnicalSnapshot &technical)
{
    ++technical_publications;
    technical_publication_us = technical.received_at_us;
    return ESP_OK;
}

// limit: Complete observation delivered by the real receiver.
// Exception: The fixture can refuse publication to verify that it produces no receipt.
esp_err_t LUNASHELL::DeviceSnapshotService::reportCodexWeeklyLimit(const CodexWeeklyLimitSnapshot &limit)
{
    if (reject_weekly_publication) return ESP_FAIL;
    ++weekly_publications;
    weekly_report = limit;
    return ESP_OK;
}

// observation: A read by the socket worker when an unanswered FIND becomes eligible for retry.
esp_err_t LUNASHELL::DeviceSnapshotService::readConnectivityObservation(ConnectivityObservation &observation) const
{
    ++retry_reads;
    auto &wifi = observation.radios.wifi;
    wifi.data_valid = wifi.started = wifi.connected = wifi.ip_acquired = true;
    wifi.data_stale = false;
    wifi.last_error = ESP_OK;
    wifi.health = DeviceHealth::Ready;
    std::memcpy(wifi.ip_address, "192.0.2.99", sizeof("192.0.2.99"));
    std::memcpy(wifi.mac_address, "00:11:22:33:44:55", sizeof("00:11:22:33:44:55"));
    return retry_observed;
}

// sample: Complete account publication. The fixture does not store token history.
esp_err_t LUNASHELL::DeviceSnapshotService::reportCodexAccount(const CodexAccountSnapshot &sample,
                                                              const CodexTokenIntervalObservation &)
{
    ++account_publications;
    account_report = sample;
    return ESP_OK;
}

// sample: Complete voucher data supplied to the canonical owner.
esp_err_t LUNASHELL::DeviceSnapshotService::reportCodexVouchers(const CodexVoucherSnapshot &sample)
{
    ++voucher_publications;
    voucher_report = sample;
    return ESP_OK;
}

// No parameters. Exercise the worker's real retry admission and wire bytes.
void check_find_retry()
{
    constexpr char packet[] = "CCP1|FIND|synthetic-authenticated-packet";
    const auto begin = [&]() {
        retireFind();
        s_find_exchange = {1700000, 3000000};
        s_next_find_at_us = 3000000;
        std::memcpy(s_find_retry.wire, packet, sizeof(packet));
        std::memcpy(s_find_retry.station_ip, "192.0.2.99", sizeof("192.0.2.99"));
        s_find_retry.destination.s_addr = 10;
        s_find_retry.attempt = s_link_snapshot.attempt_id;
    };
    s_link_snapshot.state = State::Connected;
    std::memcpy(s_link_snapshot.peer_ip_address, "192.0.2.10", sizeof("192.0.2.10"));
    lose_receipt = false;
    begin();
    retryFind(now_us = 1699999);
    require(emitted.empty() && retry_reads == 0, "A healthy FIND gets time to receive its first READY");
    s_find_exchange.ready = true;
    retryFind(now_us = 1800000);
    require(emitted.empty() && retry_reads == 0, "No extra packet or radio read after an authenticated READY");
    begin();
    retryFind(now_us = 1700000);
    retryFind(now_us = 2200000);
    require(emitted.size() == 1 && emitted[0] == packet && last_find_destination == 10 &&
        s_find_retries_sent == 1 && s_find_exchange.retransmitted, "Retry exact FIND bytes at most once to its original peer");
    begin();
    ++s_link_snapshot.attempt_id;
    retryFind(now_us = 1800000);
    require(emitted.size() == 1 && !s_find_exchange.current(now_us) && s_find_retry.wire[0] == 0,
        "Retire the signed FIND when the association changes");
    begin();
    std::memcpy(s_link_snapshot.peer_ip_address, "192.0.2.20", sizeof("192.0.2.20"));
    retryFind(now_us = 1800000);
    require(emitted.size() == 1 && !s_find_exchange.current(now_us), "Never deliver an old FIND to a changed address");
    begin();
    retryFind(now_us = 3000000);
    require(emitted.size() == 1 && !s_find_exchange.current(now_us), "Do not retry an expired challenge");
    retireFind();
    emitted.clear();
    lose_receipt = true;
    now_us = 1000000;
    s_link_snapshot = {};
}

// No parameters: the vectors contain synthetic broker-signed data for one followed chat.
int main()
{
    check_find_retry();
    s_link_snapshot.state = State::Discovering;
    std::memcpy(s_link_snapshot.peer_ip_address, "192.0.2.10", sizeof("192.0.2.10"));
    require(findDestinationLocked().s_addr == INADDR_BROADCAST, "Discovery must ignore stale peer addresses");
    s_link_snapshot.state = State::Connected;
    require(findDestinationLocked().s_addr == 10, "Heartbeat must target the authenticated PC");
    s_link_snapshot.state = State::Discovering;
    require(findDestinationLocked().s_addr == INADDR_BROADCAST, "Expiry must resume broadcast discovery");
    std::memcpy(s_link_snapshot.peer_ip_address, "192.0.2.20", sizeof("192.0.2.20"));
    s_link_snapshot.state = State::Connected;
    require(findDestinationLocked().s_addr == 20, "Reconnected heartbeat must follow the new PC address");
    s_candidate_present = true;
    require(findDestinationLocked().s_addr == INADDR_BROADCAST, "A candidate cannot inherit the former PC route");
    s_candidate_present = false;
    s_link_snapshot.peer_ip_address[0] = '\0';
    require(findDestinationLocked().s_addr == INADDR_BROADCAST, "Missing endpoint must allow discovery");
    s_link_snapshot = {};
    sockaddr_in source{};
    ActivityResponse activity{};
    require(parseActivity(activity_packet, activity), "ACTIVITY wire parse failed");
    std::memcpy(s_link_snapshot.device_id, activity.device_id, sizeof(activity.device_id));
    std::memcpy(s_link_snapshot.paired_pc_id, activity.pc_id, sizeof(activity.pc_id));
    std::memcpy(s_ready_nonce, activity.nonce, sizeof(activity.nonce));
    ReadyResponse ready{};
    std::memcpy(ready.device_id, activity.device_id, sizeof(ready.device_id));
    std::memcpy(ready.pc_id, activity.pc_id, sizeof(ready.pc_id));
    std::memcpy(ready.nonce, activity.nonce, sizeof(ready.nonce));
    std::memset(ready.challenge, 'e', 32);
    std::strcpy(ready.address, "192.0.2.10");
    std::strcpy(ready.port, "42117");
    lose_receipt = false;
    require(sendCommittedLocked(ready, source, true) == ESP_OK && emitted.size() == 1 &&
        emitted.back() == profile2_commit, "Preview-capable profile 2 commit differs from signed broker vector");
    require(sendCommittedLocked(ready, source, false) == ESP_OK && emitted.size() == 2 &&
        emitted.back() == legacy_commit, "Legacy commit changed while offering a new profile");
    s_candidate_present = true;
    require(sendCommittedLocked(ready, source, true) == ESP_ERR_INVALID_STATE && emitted.size() == 2,
        "Uncommitted candidate emitted a profile");
    s_candidate_present = false;
    emitted.clear();
    lose_receipt = true;
    require(acceptTechnical(tech_packet, source) != ESP_OK && emitted.empty() && !technical_publications,
        "Early TECH generated a publication or receipt");
    require(acceptActivity(activity, source) == ESP_FAIL && activity_publications == 1,
        "First ACTIVITY must publish even when sending its acknowledgement fails");
    const auto activity_time = s_link_snapshot.activity.last_success_at_us;
    now_us += 350000;
    require(acceptActivity(activity, source) == ESP_OK && activity_publications == 1 &&
        s_link_snapshot.activity.last_success_at_us == activity_time &&
        std::strcmp(s_link_snapshot.activity.description, "git status") == 0, "Duplicate ACTIVITY reapplied");
    require(emitted.size() == 2 && emitted[0] == activity_receipt && emitted[1] == activity_receipt,
        "ACTIVITY duplicate lost the original receipt identity");
    lose_receipt = true;
    require(acceptTechnical(tech_packet, source) == ESP_FAIL && technical_publications == 1 &&
        s_technical_snapshot.context_valid && s_technical_snapshot.used == 12000, "TECH publication failed");
    const auto technical_time = technical_publication_us;
    now_us += 350000;
    require(acceptTechnical(tech_packet, source) == ESP_OK && technical_publications == 1 &&
        s_technical_snapshot.received_at_us == technical_time, "Duplicate TECH refreshed the measurement");
    require(emitted.size() == 4 && emitted[2] == tech_receipt && emitted[3] == tech_receipt,
        "TECH duplicate lost the original receipt identity");
    activity.description[0] = '3';
    require(acceptActivity(activity, source) != ESP_OK && activity_publications == 1 && emitted.size() == 4,
        "Altered duplicate received a receipt");

    std::memcpy(s_ready_nonce, account2_nonce, sizeof(s_ready_nonce));
    s_last_ready_at_us = s_allowance_requested_at_us = s_vouchers_requested_at_us = now_us;
    s_weekly_limit_exchange = WeeklyLimitExchange::Requested;
    s_voucher_exchange = VoucherExchange::Requested;
    now_us += 350000;
    lose_receipt = true;
    require(acceptAccount(account2_packet, source, AccountPacket::Subscription) == ESP_FAIL &&
        account_publications == 1 && account_report.credit_milliunits == 8293000 &&
        account_report.source_age_at_receive_ms == 5350, "ACCOUNT2 did not publish independently with its original age");
    const auto account_time = account_report.last_success_at_us;
    now_us += 350000;
    require(acceptAccount(account2_packet, source, AccountPacket::Subscription) == ESP_OK &&
        account_publications == 1 && account_report.last_success_at_us == account_time &&
        emitted[4] == account2_receipt && emitted[5] == account2_receipt, "Lost ACCOUNT2 receipt reapplied data");

    reject_weekly_publication = true;
    require(acceptWeeklyLimit(allowance_packet, source) == ESP_FAIL && emitted.size() == 6 &&
        weekly_publications == 0, "Failed ALLOWANCE publication issued receipt");
    reject_weekly_publication = false;
    lose_receipt = true;
    require(acceptWeeklyLimit(allowance_packet, source) == ESP_FAIL && weekly_publications == 1 &&
        weekly_report.remaining_basis_points == 7200, "ALLOWANCE publication failed");
    const auto weekly_time = weekly_report.last_success_at_us;
    now_us += 350000;
    require(acceptWeeklyLimit(allowance_packet, source) == ESP_OK && weekly_publications == 1 &&
        weekly_report.last_success_at_us == weekly_time && emitted[6] == allowance_receipt &&
        emitted[7] == allowance_receipt, "Duplicate ALLOWANCE reapplied");

    lose_receipt = true;
    require(acceptVouchers(vouchers_packet, source) == ESP_FAIL && voucher_publications == 1 &&
        voucher_report.available == 2 && voucher_report.expiry_count == 2, "VOUCHERS publication failed");
    const auto voucher_time = voucher_report.last_success_at_us;
    now_us += 350000;
    require(acceptVouchers(vouchers_packet, source) == ESP_OK && voucher_publications == 1 &&
        voucher_report.last_success_at_us == voucher_time && emitted[8] == vouchers_receipt &&
        emitted[9] == vouchers_receipt, "Duplicate VOUCHERS reapplied");

    std::string altered = account2_packet;
    altered.replace(altered.find("credits=8293000"), 14, "credits=8293001");
    require(acceptAccount(altered.c_str(), source, AccountPacket::Subscription) != ESP_OK &&
        emitted.size() == 10, "Altered ACCOUNT2 reused the original receipt");
    std::memcpy(s_ready_nonce, account_nonce, sizeof(s_ready_nonce));
    s_allowance_capability = AllowanceCapability::Legacy;
    s_weekly_limit_exchange = WeeklyLimitExchange::Requested;
    s_account_received_for_nonce = false;
    require(acceptVouchers(vouchers_packet, source) != ESP_OK && emitted.size() == 10,
        "An earlier nonce received a voucher receipt");
    require(acceptAccount(account_packet, source, AccountPacket::Summary) == ESP_OK &&
        acceptAccount(account_packet, source, AccountPacket::Summary) == ESP_OK && account_publications == 2 &&
        emitted[10] == account_receipt && emitted[11] == account_receipt, "Legacy ACCOUNT receipt or deduplication failed");

    // Lose the original capability and one retry. ACKs for a different counter cannot release this budget.
    std::memcpy(s_ready_nonce, account2_nonce, sizeof(s_ready_nonce));
    std::memcpy(s_counter_retry_nonce, account2_nonce, sizeof(s_counter_retry_nonce));
    s_link_snapshot.state = State::Connected;
    s_link_snapshot.data_valid = true;
    s_link_snapshot.data_stale = false;
    s_link_snapshot.ready_at_us = now_us;
    s_counter_retry_at_us = now_us;
    s_allowance_capability = AllowanceCapability::Subscription;
    s_weekly_limit_exchange = WeeklyLimitExchange::Requested;
    s_account_received_for_nonce = false;
    s_voucher_exchange = VoucherExchange::Requested;
    const auto first_cap_at = s_allowance_requested_at_us;
    const auto first_voucher_at = s_vouchers_requested_at_us;
    maintainCounterCapabilities();
    require(emitted.size() == 15 && emitted[12].find("part=ready2|") != std::string::npos &&
        emitted[13].find("CCP1|ALLOWANCECAP3|") == 0 && emitted[14].find("CCP1|VOUCHERCAP|") == 0,
        "Dropped capability was not requested again");
    maintainCounterCapabilities();
    require(emitted.size() == 15, "Counter request retry ran ahead of its deadline");
    s_voucher_exchange = VoucherExchange::Received;
    now_us += 350000;
    maintainCounterCapabilities();
    require(emitted.size() == 17 && emitted[16] == emitted[13] && s_allowance_requested_at_us == first_cap_at &&
        s_vouchers_requested_at_us == first_voucher_at, "Resent data or request changed its original age");
    now_us += 350000;
    maintainCounterCapabilities();
    require(emitted.size() == 17, "Counter capability exceeded its bounded retry budget");
    return 0;
}
