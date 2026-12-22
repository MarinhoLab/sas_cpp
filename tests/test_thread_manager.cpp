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
 * @file test_thread_manager.cpp
 * @brief Tests for the ThreadManager: life cycle and, on Linux, thread name, priority and CPU core.
 */
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

#ifdef __linux__
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#endif

#include <marinholab/sas/core/sas_thread_manager.hpp>

using marinholab::sas::core::ThreadManager;

namespace
{
// Waits for the callback to have run at least once.
bool ran(const std::atomic_int& calls, const int& at_least = 1)
{
    for (int i = 0; i < 1000 && calls < at_least; i++)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return calls >= at_least;
}
}  // namespace

TEST(ThreadManager, KeepsItsConfiguration)
{
    const ThreadManager manager("Worker", 0.01, []() {}, ThreadManager::PRIORITY::BACKGROUND, 3);
    EXPECT_EQ(manager.get_thread_name(), "Worker");
    EXPECT_NEAR(manager.get_period(), 0.01, 1e-9);
    EXPECT_EQ(manager.get_priority(), ThreadManager::PRIORITY::BACKGROUND);
    EXPECT_EQ(manager.get_cpu_core(), 3);
    EXPECT_FALSE(manager.is_running());
}

TEST(ThreadManager, RejectsAPeriodThatIsNotPositive)
{
    EXPECT_THROW(ThreadManager("Worker", 0.0, []() {}), std::invalid_argument);
    EXPECT_THROW(ThreadManager("Worker", -1.0, []() {}), std::invalid_argument);
}

TEST(ThreadManager, StartsStopsAndStartsAgain)
{
    std::atomic_int calls{0};
    ThreadManager manager("Worker", 0.005, [&calls]() { calls++; });
    for (int i = 0; i < 2; i++)
    {
        calls = 0;
        manager.start();
        manager.start();  // Already running: nothing happens
        EXPECT_TRUE(manager.is_running());
        EXPECT_TRUE(ran(calls, 3));
        manager.stop();
        EXPECT_FALSE(manager.is_running());
        const int calls_when_stopped = calls;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        EXPECT_EQ(calls, calls_when_stopped);
    }
    manager.stop();  // Already stopped: nothing happens
}

TEST(ThreadManager, DestructorStopsTheThread)
{
    std::atomic_int calls{0};
    {
        ThreadManager manager("Worker", 0.005, [&calls]() { calls++; });
        manager.start();
        EXPECT_TRUE(ran(calls));
    }
    const int calls_when_destroyed = calls;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_EQ(calls, calls_when_destroyed);
}

// Without the permission for real-time scheduling the thread only prints a warning.
TEST(ThreadManager, RunsWithARealTimePriority)
{
    std::atomic_int calls{0};
    ThreadManager manager("Worker", 0.005, [&calls]() { calls++; }, ThreadManager::PRIORITY::REALTIME);
    manager.start();
    EXPECT_TRUE(ran(calls));
}

#ifdef __linux__
TEST(ThreadManager, SetsTheNameAndTheNiceValue)
{
    std::atomic_int calls{0};
    std::string name;
    int nice_value = 0;
    ThreadManager manager(
        "A name of more than 15 characters", 0.005,
        [&]()
        {
            if (calls == 0)
            {
                char buffer[16] = {};
                pthread_getname_np(pthread_self(), buffer, sizeof(buffer));
                name = buffer;
                nice_value = getpriority(PRIO_PROCESS, 0);
            }
            calls++;
        },
        ThreadManager::PRIORITY::LOWEST);
    manager.start();
    EXPECT_TRUE(ran(calls));
    manager.stop();
    EXPECT_EQ(name, "A name of more ");
    EXPECT_EQ(nice_value, 19);
}

// The thread pins itself while start() may still be storing its handle, so
// it must not read that handle. Many short runs make the order vary.
TEST(ThreadManager, PinsTheThreadToTheCpuCore)
{
    cpu_set_t allowed;
    CPU_ZERO(&allowed);
    ASSERT_EQ(sched_getaffinity(0, sizeof(allowed), &allowed), 0);
    int core = 0;
    while (!CPU_ISSET(core, &allowed))
        core++;

    for (int i = 0; i < 100; i++)
    {
        std::atomic_int calls{0};
        cpu_set_t used;
        CPU_ZERO(&used);
        ThreadManager manager(
            "Pinned", 0.001,
            [&]()
            {
                if (calls == 0)
                    pthread_getaffinity_np(pthread_self(), sizeof(used), &used);
                calls++;
            },
            ThreadManager::PRIORITY::NORMAL, core);
        manager.start();
        ASSERT_TRUE(ran(calls));
        manager.stop();
        ASSERT_EQ(CPU_COUNT(&used), 1);
        ASSERT_TRUE(CPU_ISSET(core, &used));
    }
}
#endif
