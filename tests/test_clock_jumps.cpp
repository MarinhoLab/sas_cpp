/*
# Copyright (c) 2026 Murilo Marques Marinho
#
#    This file is part of sas_core.
#
#    sas_core is free software: you can redistribute it and/or modify
#    it under the terms of the GNU Lesser General Public License as published by
#    the Free Software Foundation, either version 3 of the License, or
#    (at your option) any later version.
#
#    sas_core is distributed in the hope that it will be useful,
#    but WITHOUT ANY WARRANTY; without even the implied warranty of
#    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#    GNU Lesser General Public License for more details.
#
#    You should have received a copy of the GNU Lesser General Public License
#    along with sas_core.  If not, see <https://www.gnu.org/licenses/>.
*/
/**
 * @file test_clock_jumps.cpp
 * @brief Tests that a jump of the system time does not affect the Clock.
 *
 * The system time of the machine is not touched. This file replaces clock_gettime()
 * in the test executable, and adds an offset to the system time only. Linux only.
 */
#include <gtest/gtest.h>

#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>

#include <marinholab/sas/core/sas_clock.hpp>

using marinholab::sas::core::Clock;
using marinholab::sas::core::Statistics;

namespace
{
std::atomic<long> system_time_offset_in_seconds{0};
}  // namespace

extern "C" int clock_gettime(clockid_t clock_id, struct timespec* time) noexcept
{
    const int result = static_cast<int>(syscall(SYS_clock_gettime, clock_id, time));
    if (result == 0 && clock_id == CLOCK_REALTIME)
        time->tv_sec += system_time_offset_in_seconds;
    return result;
}

namespace
{
double seconds_between(const std::chrono::system_clock::time_point& start,
                       const std::chrono::system_clock::time_point& end)
{
    return std::chrono::duration<double>(end - start).count();
}
}  // namespace

// The parameter is the size of the jump in seconds.
class ClockJump : public ::testing::TestWithParam<long>
{
protected:
    void SetUp() override { system_time_offset_in_seconds = 0; }
    void TearDown() override { system_time_offset_in_seconds = 0; }
};

TEST_P(ClockJump, DoesNotAffectTheLoop)
{
    const double jump = static_cast<double>(GetParam());
    Clock clock(0.02);
    clock.init();
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 5; i++)
        clock.update_and_sleep();

    const auto before_jump = std::chrono::system_clock::now();
    system_time_offset_in_seconds = GetParam();
    // Without this the test would pass if clock_gettime() was not replaced.
    ASSERT_NEAR(seconds_between(before_jump, std::chrono::system_clock::now()), jump, 1.0);

    double longest_period = 0.0;
    for (int i = 0; i < 5; i++)
    {
        clock.update_and_sleep();
        longest_period = std::max(longest_period, clock.get_time(Clock::TimeType::EffectiveSampling));
        EXPECT_GE(clock.get_time(Clock::TimeType::Computational), 0.0);
    }
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

    EXPECT_GE(elapsed, 0.195);
    EXPECT_LT(elapsed, 2.0);
    EXPECT_LT(longest_period, 2.0);
    EXPECT_LT(clock.get_overrun_count(), 100);
    EXPECT_NEAR(clock.get_elapsed_time_sec(), elapsed, 0.1);
    EXPECT_LT(clock.get_statistics(Statistics::Mean, Clock::TimeType::EffectiveSampling), 0.2);

    // The time points for the user are still in system time.
    EXPECT_NEAR(seconds_between(clock.get_initial_time(), clock.get_last_update_time()), jump + elapsed, 1.0);
}

INSTANTIATE_TEST_SUITE_P(Seconds, ClockJump, ::testing::Values(3600, -5));
