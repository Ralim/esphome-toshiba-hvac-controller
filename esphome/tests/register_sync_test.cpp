#include "../toshiba_controller/register_sync.h"

#include <cassert>
#include <cstdint>
#include <limits>

namespace {
using namespace esphome;
constexpr uint32_t SETTLE_MS = ToshibaRegisterSync::SETTLE_TIME_MS;

void test_queued_power_and_mode_writes_block_stale_reports() {
    ToshibaRegisterSync sync;
    assert(sync.accept_report(POWER_STATE, false, 0));
    sync.queue_read(MODE);
    assert(sync.take_next_read(100) == MODE);

    sync.queue_write(POWER_STATE);
    sync.queue_write(MODE);
    assert(!sync.accept_report(MODE, true, 101));
    assert(!sync.accept_report(POWER_STATE, false, 101));
    assert(sync.accept_report(FAN_MODE, false, 101));

    sync.mark_write_sent(POWER_STATE, 150);
    assert(!sync.accept_report(MODE, true, 5000));  // Still queued, not merely settling.
    sync.mark_write_sent(MODE, 5000);
    assert(!sync.take_next_read(5000 + SETTLE_MS - 1));
    assert(!sync.accept_report(POWER_STATE, true, 5000 + SETTLE_MS - 1));
    assert(sync.take_next_read(5000 + SETTLE_MS) == POWER_STATE);
    assert(sync.accept_report(POWER_STATE, true, 5000 + SETTLE_MS));
    assert(sync.take_next_read(5050 + SETTLE_MS) == MODE);
    assert(sync.accept_report(MODE, false, 5050 + SETTLE_MS));
}

void test_temperature_readback_uses_transmit_time_and_special_mode_first() {
    ToshibaRegisterSync sync;
    sync.queue_read(TARGET_TEMPERATURE);
    assert(sync.take_next_read(100) == TARGET_TEMPERATURE);
    sync.queue_write(SPECIAL_MODE);
    assert(!sync.accept_report(TARGET_TEMPERATURE, true, 110));

    sync.queue_read(TARGET_TEMPERATURE);
    sync.queue_read(ROOM_TEMPERATURE);
    sync.mark_write_sent(SPECIAL_MODE, 150);
    assert(sync.take_next_read(200) == ROOM_TEMPERATURE);
    assert(!sync.take_next_read(200));
    assert(sync.take_next_read(150 + SETTLE_MS) == SPECIAL_MODE);
    assert(!sync.accept_report(TARGET_TEMPERATURE, true, 150 + SETTLE_MS));

    // Even after a long queue delay the reply window starts when the poll is sent.
    assert(sync.take_next_read(10000) == TARGET_TEMPERATURE);
    assert(!sync.accept_report(TARGET_TEMPERATURE, false, 10001));
    assert(sync.accept_report(TARGET_TEMPERATURE, true, 10002));
    assert(!sync.accept_report(TARGET_TEMPERATURE, true, 10003));
    sync.queue_read(TARGET_TEMPERATURE);
    assert(sync.take_next_read(10100) == TARGET_TEMPERATURE);
    assert(!sync.accept_report(TARGET_TEMPERATURE, true, 10100 + SETTLE_MS));
}

void test_repeated_writes_restart_settling_and_deduplicate_readback() {
    ToshibaRegisterSync sync;
    sync.queue_write(FAN_MODE);
    sync.mark_write_sent(FAN_MODE, 100);
    sync.queue_read(FAN_MODE);
    sync.queue_write(FAN_MODE);
    sync.mark_write_sent(FAN_MODE, 150);
    assert(!sync.take_next_read(100 + SETTLE_MS));
    assert(!sync.accept_report(FAN_MODE, true, 100 + SETTLE_MS));
    assert(sync.take_next_read(150 + SETTLE_MS) == FAN_MODE);
    assert(!sync.take_next_read(150 + SETTLE_MS));
    assert(sync.accept_report(FAN_MODE, false, 150 + SETTLE_MS));
}

void test_millisecond_counter_wrap_and_write_only_registers() {
    ToshibaRegisterSync sync;
    constexpr auto sent_ms = std::numeric_limits<uint32_t>::max() - 99;
    sync.queue_write(POWER_SELECT);
    sync.mark_write_sent(POWER_SELECT, sent_ms);
    assert(!sync.accept_report(POWER_SELECT, false, SETTLE_MS - 101));
    assert(sync.take_next_read(SETTLE_MS - 100) == POWER_SELECT);

    sync.queue_write(WIFILED1);
    sync.mark_write_sent(WIFILED1, 3000);
    assert(!sync.take_next_read(3000 + SETTLE_MS));
}
}  // namespace

int main() {
    test_queued_power_and_mode_writes_block_stale_reports();
    test_temperature_readback_uses_transmit_time_and_special_mode_first();
    test_repeated_writes_restart_settling_and_deduplicate_readback();
    test_millisecond_counter_wrap_and_write_only_registers();
}
