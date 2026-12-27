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
 * @file test_robot_driver.cpp
 * @brief Tests for what the RobotDriver base class does itself: defaults, control loop callback and watchdog.
 */
#include <gtest/gtest.h>

#include <chrono>
#include <ctime>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

#include <marinholab/sas/core/sas_robot_driver.hpp>

using marinholab::sas::core::RobotDriver;
using marinholab::sas::core::ShutdownSignaler;
using std::chrono::milliseconds;
using std::chrono::system_clock;

namespace
{
class FakeRobotDriver : public RobotDriver
{
public:
    explicit FakeRobotDriver(const std::shared_ptr<ShutdownSignaler>& signaler) : RobotDriver(signaler) {}
    Eigen::VectorXd get_joint_positions() override { return q_; }
    void set_target_joint_positions(const Eigen::VectorXd& q) override { q_ = q; }
    void connect() override {}
    void disconnect() override {}
    void initialize() override {}
    void deinitialize() override {}

private:
    Eigen::VectorXd q_;
};

// The message of the watchdog's exception, or an empty string while there is none.
std::string alarm(RobotDriver& driver)
{
    try
    {
        driver.check_for_watchdog_exceptions();
    }
    catch (const std::exception& e)
    {
        return e.what();
    }
    return "";
}

// Runs feed() every 10 ms until the watchdog raises an alarm or the time is up. Returns the alarm.
std::string alarm_within(RobotDriver& driver, const milliseconds& time, const std::function<void()>& feed = []() {})
{
    const auto end = std::chrono::steady_clock::now() + time;
    while (std::chrono::steady_clock::now() < end && alarm(driver).empty())
    {
        feed();
        std::this_thread::sleep_for(milliseconds(10));
    }
    return alarm(driver);
}

bool contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}
}  // namespace

class RobotDriverTest : public ::testing::Test
{
protected:
    std::shared_ptr<ShutdownSignaler> signaler_ = std::make_shared<ShutdownSignaler>();
    FakeRobotDriver driver_{signaler_};
};

TEST_F(RobotDriverTest, OptionalFunctionsThrowUntilImplemented)
{
    EXPECT_THROW(driver_.get_joint_velocities(), std::runtime_error);
    EXPECT_THROW(driver_.set_target_joint_velocities(Eigen::VectorXd::Zero(6)), std::runtime_error);
    EXPECT_THROW(driver_.get_joint_torques(), std::runtime_error);
    EXPECT_THROW(driver_.set_target_joint_torques(Eigen::VectorXd::Zero(6)), std::runtime_error);
}

TEST_F(RobotDriverTest, KeepsTheJointLimits)
{
    const Eigen::VectorXd lower = Eigen::VectorXd::Constant(6, -1.0);
    const Eigen::VectorXd upper = Eigen::VectorXd::Constant(6, 2.0);
    driver_.set_joint_limits({lower, upper});
    EXPECT_EQ(std::get<0>(driver_.get_joint_limits()), lower);
    EXPECT_EQ(std::get<1>(driver_.get_joint_limits()), upper);
}

TEST_F(RobotDriverTest, RunsTheControlLoopCallback)
{
    EXPECT_FALSE(driver_.control_loop_callback_is_set());
    EXPECT_NO_THROW(driver_.execute_control_loop_callback());

    int calls = 0;
    driver_.set_control_loop_callback([&calls]() { calls++; });
    EXPECT_TRUE(driver_.control_loop_callback_is_set());
    driver_.execute_control_loop_callback();
    EXPECT_EQ(calls, 1);

    driver_.set_control_loop_callback([]() { throw std::runtime_error("the reason"); });
    try
    {
        driver_.execute_control_loop_callback();
        FAIL() << "The exception of the callback was lost";
    }
    catch (const std::runtime_error& e)
    {
        EXPECT_TRUE(contains(e.what(), "the reason")) << e.what();
    }
}

TEST_F(RobotDriverTest, WatchdogIsQuietWhileFedAndRaisesAnAlarmWhenNot)
{
    const auto feed = [this]() { driver_.watchdog_trigger(system_clock::now(), system_clock::now(), true); };
    feed();
    driver_.watchdog_start(milliseconds(500));
    EXPECT_EQ(alarm_within(driver_, milliseconds(1000), feed), "");
    EXPECT_TRUE(contains(alarm_within(driver_, milliseconds(5000)), "signal was lost"));
    feed();  // Too late: an alarm is final
    EXPECT_TRUE(contains(alarm(driver_), "signal was lost"));
}

// RobotDriverROS starts the watchdog just before it feeds it for the first time.
// The watchdog thread must not raise an alarm in between.
TEST_F(RobotDriverTest, WatchdogWaitsOnePeriodForTheFirstTrigger)
{
    driver_.watchdog_start(milliseconds(1000));
    EXPECT_EQ(alarm_within(driver_, milliseconds(200)), "");
    EXPECT_TRUE(contains(alarm_within(driver_, milliseconds(5000)), "signal was lost"));
}

// RobotDriverROS passes the last signal again in each cycle, also when no new one arrives.
TEST_F(RobotDriverTest, WatchdogRaisesAnAlarmWhenItOnlyGetsTheSameSignal)
{
    const auto last = system_clock::now();
    const auto feed = [this, last]() { driver_.watchdog_trigger(last, last, true); };
    feed();
    driver_.watchdog_start(milliseconds(500));
    EXPECT_TRUE(contains(alarm_within(driver_, milliseconds(2000), feed), "signal was lost"));
}

TEST_F(RobotDriverTest, WatchdogRaisesAnAlarmWhenTheFirstSignalIsOld)
{
    const auto old = system_clock::now() - milliseconds(6000);
    driver_.watchdog_trigger(old, old, true);
    driver_.watchdog_start(milliseconds(5000));
    EXPECT_TRUE(contains(alarm_within(driver_, milliseconds(500)), "signal was lost"));
}

TEST_F(RobotDriverTest, WatchdogRaisesAnAlarmWhenTheClientAsksForIt)
{
    driver_.watchdog_trigger(system_clock::now(), system_clock::now(), false);
    driver_.watchdog_start(milliseconds(5000));
    EXPECT_TRUE(contains(alarm_within(driver_, milliseconds(5000)), "status is false"));
}

TEST_F(RobotDriverTest, WatchdogRaisesAnAlarmWhenTheSignalIsDelayed)
{
    driver_.watchdog_set_maximum_acceptable_delay(0.1);
    driver_.watchdog_trigger(system_clock::now() - milliseconds(400), system_clock::now(), true);
    driver_.watchdog_start(milliseconds(5000));
    EXPECT_TRUE(contains(alarm_within(driver_, milliseconds(5000)), "delayed"));
}

#ifndef _WIN32  // std::clock() is not the CPU time there
// After an alarm the watchdog thread used to take a whole CPU core.
TEST_F(RobotDriverTest, WatchdogUsesNoCpuTimeAfterAnAlarm)
{
    driver_.watchdog_start(milliseconds(50));
    ASSERT_FALSE(alarm_within(driver_, milliseconds(5000)).empty());
    const std::clock_t cpu_time = std::clock();
    std::this_thread::sleep_for(milliseconds(500));
    EXPECT_LT(static_cast<double>(std::clock() - cpu_time) / CLOCKS_PER_SEC, 0.25);
}
#endif

TEST(RobotDriver, DestructorStopsTheWatchdog)
{
    const auto signaler = std::make_shared<ShutdownSignaler>();
    {
        FakeRobotDriver driver(signaler);
        driver.watchdog_start(milliseconds(100));
    }
    EXPECT_TRUE(signaler->should_shutdown());
}
