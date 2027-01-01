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
 * @file test_core.cpp
 * @brief Tests for the vector and matrix helpers, the conversions and the ShutdownSignaler.
 */
#include <gtest/gtest.h>

#include <atomic>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <marinholab/sas/core/eigen3_std_conversions.hpp>
#include <marinholab/sas/core/sas_core.hpp>
#include <marinholab/sas/core/sas_object.hpp>
#include <marinholab/sas/core/sas_shutdown_signaler.hpp>

using namespace marinholab::sas::core;

namespace
{
Eigen::VectorXd vector(const std::vector<double>& values)
{
    return Eigen::Map<const Eigen::VectorXd>(values.data(), static_cast<Eigen::Index>(values.size()));
}

struct NamedObject : Object
{
    explicit NamedObject(const std::string& name) : Object(name) {}
};

int count(const std::string& text, const std::string& word)
{
    int times = 0;
    for (std::size_t i = text.find(word); i != std::string::npos; i = text.find(word, i + word.size()))
        times++;
    return times;
}
}  // namespace

TEST(Object, PrintsTheLicenseOncePerClass)
{
    testing::internal::CaptureStdout();
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; i++)
        threads.emplace_back([] { NamedObject("first_class"); });
    for (std::thread& thread : threads)
        thread.join();
    const NamedObject other("second_class");
    const NamedObject again("first_class");
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_EQ(count(output, "first_class (c) Murilo M. Marinho"), 1);
    EXPECT_EQ(count(output, "second_class (c) Murilo M. Marinho"), 1);
    EXPECT_EQ(count(output, "LGPLv3"), 2);
    EXPECT_EQ(again.get_class_name(), "first_class");
}

TEST(IncrementalMean, MatchesTheMean)
{
    double mean = 0.0;
    const std::vector<double> samples{1.0, 4.0, -2.0, 7.0};
    for (int i = 0; i < 4; i++)
        mean = incremental_mean(mean, i, samples[i]);
    EXPECT_DOUBLE_EQ(mean, 2.5);
    EXPECT_THROW(incremental_mean(1.0, -1, 1.0), std::range_error);
}

TEST(Concatenate, KeepsTheOrder)
{
    EXPECT_EQ(concatenate(vector({1, 2}), vector({3})), vector({1, 2, 3}));
    EXPECT_EQ(concatenate(vector({}), vector({3})), vector({3}));
    EXPECT_EQ(concatenate({vector({1}), vector({2, 3}), vector({4})}), vector({1, 2, 3, 4}));
    EXPECT_EQ(concatenate(std::vector<Eigen::VectorXd>{}).size(), 0);
}

TEST(Split, UndoesConcatenate)
{
    const auto pieces = split(vector({1, 2, 3, 4, 5, 6}), {2, 1, 3});
    ASSERT_EQ(pieces.size(), 3U);
    EXPECT_EQ(pieces[0], vector({1, 2}));
    EXPECT_EQ(pieces[1], vector({3}));
    EXPECT_EQ(pieces[2], vector({4, 5, 6}));
}

TEST(Vstack, PutsTheFirstOnTop)
{
    const Eigen::MatrixXd a = Eigen::MatrixXd::Constant(1, 2, 1.0);
    const Eigen::MatrixXd b = Eigen::MatrixXd::Constant(2, 2, 2.0);
    Eigen::MatrixXd expected(3, 2);
    expected << 1, 1, 2, 2, 2, 2;
    EXPECT_EQ(vstack(a, b), expected);
    EXPECT_EQ(vstack(Eigen::MatrixXd(), b), b);
    EXPECT_EQ(vstack(a, Eigen::MatrixXd()), a);
    EXPECT_EQ(vstack(Eigen::MatrixXd(), Eigen::MatrixXd()).size(), 0);
    EXPECT_THROW(vstack(a, Eigen::MatrixXd::Zero(1, 3)), std::range_error);
}

TEST(BlockDiag, PutsZerosAroundTheBlocks)
{
    const Eigen::MatrixXd a = Eigen::MatrixXd::Constant(1, 2, 1.0);
    const Eigen::MatrixXd b = Eigen::MatrixXd::Constant(2, 1, 2.0);
    Eigen::MatrixXd expected(3, 3);
    expected << 1, 1, 0, 0, 0, 2, 0, 0, 2;
    EXPECT_EQ(block_diag({a, b}), expected);
    EXPECT_EQ(block_diag({}).size(), 0);
}

TEST(Conversions, RoundTrip)
{
    const std::vector<double> doubles{1.5, -2.5, 3.5};
    EXPECT_EQ(std_vector_double_to_vectorxd(doubles), vector(doubles));
    EXPECT_EQ(vectorxd_to_std_vector_double(std_vector_double_to_vectorxd(doubles)), doubles);
    const std::vector<int> ints{1, 0, -3};
    EXPECT_EQ(vectorxi_to_std_vector_int(std_vector_int_to_vectorxi(ints)), ints);

    const std::vector<double> dq_values{1, 2, 3, 4, 5, 6, 7, 8};
    EXPECT_EQ(DQ_robotics::vec8(std_vector_double_to_dq(dq_values)), vector(dq_values));
}

// Drivers without joint velocities or torques send empty vectors in every message.
TEST(Conversions, AcceptEmptyVectors)
{
    EXPECT_EQ(std_vector_double_to_vectorxd({}).size(), 0);
    EXPECT_EQ(std_vector_int_to_vectorxi({}).size(), 0);
    EXPECT_TRUE(vectorxd_to_std_vector_double(Eigen::VectorXd()).empty());
    EXPECT_TRUE(vectorxi_to_std_vector_int(Eigen::VectorXi()).empty());
}

TEST(ShutdownSignaler, UsesItsOwnFlagOrTheOneGiven)
{
    ShutdownSignaler own;
    EXPECT_FALSE(own.should_shutdown());
    own.shutdown();
    EXPECT_TRUE(own.should_shutdown());

    std::atomic_bool flag{false};
    ShutdownSignaler external(&flag);
    EXPECT_FALSE(external.should_shutdown());
    flag = true;
    EXPECT_TRUE(external.should_shutdown());
    flag = false;
    external.shutdown();
    EXPECT_TRUE(flag);
}
