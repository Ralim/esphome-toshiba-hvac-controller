#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace esphome {

enum ToshibaCommand : uint8_t {
    POWER_STATE = 0x80,
    POWER_SELECT = 0x87,
    FAN_MODE = 0xA0,
    SWING_MODE = 0xA3,
    MODE = 0xB0,
    TARGET_TEMPERATURE = 0xB3,
    ROOM_TEMPERATURE = 0xBB,
    OUTDOOR_TEMPERATURE = 0xBE,
    IONIZER = 0xC7,
    WIFILED1 = 0xDE,  // variant 1: on=0x05, off=0x00
    WIFILED2 = 0xDF,  // variant 2: on=0x00, off=0x80
    SPECIAL_MODE = 0xF7,
    IDU_STATUS = 0xE4,
    ODU_STATUS = 0xE5,
};

class ToshibaRegisterSync {
public:
    // Use the same settling window as the thermostat's poll/write scheduling.
    static constexpr uint32_t SETTLE_TIME_MS = 2500;

    void queue_read(ToshibaCommand command) {
        if (std::find(reads_.begin(), reads_.end(), command) == reads_.end()) {
            reads_.push_back(command);
        }
    }

    void queue_write(ToshibaCommand command) {
        if (auto* state = get_write_state(command)) {
            ++state->queued_writes;
        }
        if (get_group(command) == Group::TEMPERATURE) {
            target_read_sent_ms_.reset();
        }
    }

    void mark_write_sent(ToshibaCommand command, uint32_t now_ms) {
        auto* state = get_write_state(command);
        if (!state || --state->queued_writes != 0) {
            return;
        }
        state->last_write_sent_ms = now_ms;

        // Replace pre-write polls with readback in dependency order. Power affects mode,
        // and special mode determines how to decode the raw setpoint.
        const auto group = get_group(command);
        const auto is_same_group = [group](ToshibaCommand read) { return get_group(read) == group; };
        reads_.erase(std::remove_if(reads_.begin(), reads_.end(), is_same_group), reads_.end());
        if (group == Group::POWER_AND_MODE) {
            queue_read(POWER_STATE);
            queue_read(MODE);
        } else if (group == Group::TEMPERATURE) {
            queue_read(SPECIAL_MODE);
            queue_read(TARGET_TEMPERATURE);
        } else {
            queue_read(command);
        }
    }

    // Return the next poll that can be sent now, or no command if the queue is empty or settling.
    std::optional<ToshibaCommand> take_next_read(uint32_t now_ms) {
        for (auto it = reads_.begin(); it != reads_.end(); ++it) {
            if (is_write_pending(*it, now_ms)) {
                continue;
            }
            const auto command = *it;
            reads_.erase(it);
            if (command == TARGET_TEMPERATURE) {
                target_read_sent_ms_ = now_ms;
            }
            return command;
        }
        return std::nullopt;
    }

    // The unit supplies no transaction ID. Ignore reports for affected registers while
    // writes are queued or settling, then let readback restore the actual device state.
    bool accept_report(ToshibaCommand command, bool is_read_reply, uint32_t now_ms) {
        if (is_write_pending(command, now_ms)) {
            return false;
        }
        if (command != TARGET_TEMPERATURE) {
            return true;
        }
        // A 15-byte unsolicited setpoint change is unreliable across units; require a fresh poll.
        if (!is_read_reply || !target_read_sent_ms_) {
            return false;
        }
        const bool fresh = now_ms - *target_read_sent_ms_ < SETTLE_TIME_MS;
        target_read_sent_ms_.reset();
        return fresh;
    }

private:
    enum class Group { POWER_AND_MODE, TEMPERATURE, FAN, SWING, IONIZER, POWER_SELECT, UNSYNCED };

    struct WriteState {
        std::size_t queued_writes = 0;
        std::optional<uint32_t> last_write_sent_ms;
    };

    static Group get_group(ToshibaCommand command) {
        switch (command) {
            case POWER_STATE:
            case MODE:
                return Group::POWER_AND_MODE;
            case SPECIAL_MODE:
            case TARGET_TEMPERATURE:
                return Group::TEMPERATURE;
            case FAN_MODE:
                return Group::FAN;
            case SWING_MODE:
                return Group::SWING;
            case IONIZER:
                return Group::IONIZER;
            case POWER_SELECT:
                return Group::POWER_SELECT;
            default:
                return Group::UNSYNCED;
        }
    }

    WriteState* get_write_state(ToshibaCommand command) {
        const auto group = get_group(command);
        return group == Group::UNSYNCED ? nullptr : &writes_[static_cast<std::size_t>(group)];
    }

    bool is_write_pending(ToshibaCommand command, uint32_t now_ms) {
        auto* state = get_write_state(command);
        if (!state) {
            return false;
        }
        if (state->queued_writes != 0) {
            return true;
        }
        if (state->last_write_sent_ms && now_ms - *state->last_write_sent_ms < SETTLE_TIME_MS) {
            return true;
        }
        state->last_write_sent_ms.reset();
        return false;
    }

    std::array<WriteState, static_cast<std::size_t>(Group::UNSYNCED)> writes_{};
    std::vector<ToshibaCommand> reads_;
    std::optional<uint32_t> target_read_sent_ms_;
};

}  // namespace esphome
