#pragma once

#include "swasthyam/types.hpp"

namespace swasthyam {

class Clock {
public:
    virtual ~Clock() = default;
    virtual InstantMs now_ms() const = 0;
};

class FrozenClock : public Clock {
public:
    explicit FrozenClock(InstantMs now_ms) : now_ms_(now_ms) {}
    InstantMs now_ms() const override { return now_ms_; }
    void set(InstantMs now_ms) { now_ms_ = now_ms; }

private:
    InstantMs now_ms_;
};

}  // namespace swasthyam
