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
 * @file test_clock.cpp
 * @brief Tests for the Clock: sampling time, statistics, overruns and sleeps.
 *
 * Lower bounds on the time spent are tight, because a sleep that starts right
 * after init() must never be shorter than requested. Upper bounds are loose, because the machine running
 * the tests can be busy.
 */
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

#include <marinholab/sas/core/sas_clock.hpp>

using marinholab::sas::core::Clock;
using marinholab::sas::core::ShutdownSignaler;
using marinholab::sas::core::Statistics;

namespace
{
double seconds_since(const std::chrono::steady_clock::time_point& start)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}
}  // namespace

class ClockSamplingTime : public ::testing::TestWithParam<double>
{
};

// Sampling times over 2.147 s used to overflow a 32-bit integer of nanoseconds.
TEST_P(ClockSamplingTime, IsKept)
{
    EXPECT_NEAR(Clock(GetParam()).get_desired_thread_sampling_time_sec(), GetParam(), 1e-9);
}

INSTANTIATE_TEST_SUITE_P(Seconds, ClockSamplingTime, ::testing::Values(0.0005, 0.008, 1.0, 2.0, 2.5, 60.0));

TEST(Clock, UpdateAndSleepKeepsThePeriod)
{
    Clock clock(0.02);
    clock.init();
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 10; i++)
        clock.update_and_sleep();
    const double elapsed = seconds_since(start);
    EXPECT_GE(elapsed, 0.195);
    EXPECT_LT(elapsed, 2.0);
    EXPECT_NEAR(clock.get_elapsed_time_sec(), elapsed, 0.1);
}

// Windows used to wake up only in the ticks of the system, so a loop of 2 ms ran every 15.6 ms.
// The limit is between both, because macOS can wake up some milliseconds late. The median does not
// change if the machine is busy during some of the periods.
TEST(Clock, KeepsShortPeriods)
{
    Clock clock(0.002);
    clock.init();
    std::vector<double> periods;
    for (int i = 0; i < 201; i++)
    {
        clock.update_and_sleep();
        periods.push_back(clock.get_time(Clock::TimeType::EffectiveSampling));
    }
    std::nth_element(periods.begin(), periods.begin() + 100, periods.end());
    EXPECT_LT(periods[100], 0.01);
}

TEST(Clock, EffectiveSamplingIsComputationalPlusIdle)
{
    Clock clock(0.1);
    clock.init();
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
    clock.update_and_sleep();
    EXPECT_GE(clock.get_time(Clock::TimeType::Computational), 0.0029);
    EXPECT_GT(clock.get_time(Clock::TimeType::Idle), 0.0);
    EXPECT_NEAR(clock.get_time(Clock::TimeType::EffectiveSampling),
                clock.get_time(Clock::TimeType::Computational) + clock.get_time(Clock::TimeType::Idle), 1e-12);
}

TEST(Clock, CountsMissedPeriods)
{
    Clock clock(0.01);
    clock.init();
    EXPECT_EQ(clock.get_overrun_count(), 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(55));
    clock.update_and_sleep();
    EXPECT_GE(clock.get_overrun_count(), 4);
    clock.init();
    EXPECT_EQ(clock.get_overrun_count(), 0);
}

// The mean used to be kept in whole nanoseconds. Each update then rounded down,
// and after some thousand samples the mean had sunk towards the shortest sample.
TEST(Clock, MeanMatchesTheSamplesAfterManyUpdates)
{
    Clock clock(1e-6);
    clock.init();
    double sum = 0.0;
    long samples = 0;
    while (clock.get_elapsed_time_sec() < 1.0)
    {
        clock.update_and_sleep();
        sum += clock.get_time(Clock::TimeType::EffectiveSampling);
        samples++;
    }
    const double mean = sum / static_cast<double>(samples);
    EXPECT_NEAR(clock.get_statistics(Statistics::Mean, Clock::TimeType::EffectiveSampling), mean, 1e-3 * mean);
}

TEST(Clock, StatisticsCanBeTurnedOff)
{
    Clock clock(0.001, false);
    clock.init();
    clock.update_and_sleep();
    EXPECT_THROW(clock.get_statistics(Statistics::Mean, Clock::TimeType::Computational), std::runtime_error);
}

// 0.3 s is three periods of 0.1 s, but 0.3 / 0.1 is slightly less than 3.
TEST(Clock, BlockingSleepIsNeverTooShort)
{
    Clock clock(0.1);
    clock.init();
    const auto start = std::chrono::steady_clock::now();
    clock.blocking_sleep_seconds(0.3);
    EXPECT_GE(seconds_since(start), 0.295);
    EXPECT_LT(seconds_since(start), 2.0);
}

TEST(Clock, SafeSleepIsNeverTooShort)
{
    std::atomic_bool break_loop{false};
    Clock clock(0.1);
    clock.init();
    auto start = std::chrono::steady_clock::now();
    clock.safe_sleep_seconds(0.3, &break_loop);
    EXPECT_GE(seconds_since(start), 0.295);

    clock.init();
    start = std::chrono::steady_clock::now();
    clock.safe_sleep_seconds(0.3, std::make_shared<ShutdownSignaler>());
    EXPECT_GE(seconds_since(start), 0.295);
}

TEST(Clock, SafeSleepStopsEarly)
{
    std::atomic_bool break_loop{false};
    const auto signaler = std::make_shared<ShutdownSignaler>(&break_loop);
    Clock clock(0.01);
    for (const bool use_signaler : {false, true})
    {
        break_loop = false;
        clock.init();
        std::thread stopper(
            [&break_loop]()
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                break_loop = true;
            });
        const auto start = std::chrono::steady_clock::now();
        if (use_signaler)
            clock.safe_sleep_seconds(30.0, signaler);
        else
            clock.safe_sleep_seconds(30.0, &break_loop);
        EXPECT_LT(seconds_since(start), 5.0);
        stopper.join();
    }
}
