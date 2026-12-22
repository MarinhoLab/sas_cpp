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
 * @file test_serial_manipulator_simulator_friendly.cpp
 * @brief Tests for SerialManipulatorSimulatorFriendly.
 *
 * The forward kinematics is compared with the product of the joint
 * transformations. The Jacobian and its time derivative are compared with
 * finite differences, for an arm that has all six types of joints and
 * offsets that rotate the joint axes.
 */
#include <gtest/gtest.h>

#include <cmath>
#include <stdexcept>
#include <vector>

#include <marinholab/sas/core/modeling/serial_manipulator_simulator_friendly.hpp>

using marinholab::sas::core::modeling::SerialManipulatorSimulatorFriendly;
using ActuationType = SerialManipulatorSimulatorFriendly::ActuationType;
using namespace DQ_robotics;

namespace
{
const std::vector<ActuationType> ALL_TYPES{ActuationType::RZ, ActuationType::TX, ActuationType::RY,
                                           ActuationType::TZ, ActuationType::RX, ActuationType::TY};
constexpr double STEP = 1e-6;
constexpr double TOLERANCE = 1e-7;

DQ rotation_dq(const double& angle, const DQ& axis)
{
    return cos(angle / 2.0) + axis * sin(angle / 2.0);
}

DQ translation_dq(const double& distance, const DQ& axis)
{
    return 1 + 0.5 * E_ * axis * distance;
}

// The transformation of one joint, written independently of the class.
DQ actuation(const ActuationType& type, const double& q)
{
    switch (type)
    {
        case ActuationType::RZ:
            return rotation_dq(q, k_);
        case ActuationType::RY:
            return rotation_dq(q, j_);
        case ActuationType::RX:
            return rotation_dq(q, i_);
        case ActuationType::TZ:
            return translation_dq(q, k_);
        case ActuationType::TY:
            return translation_dq(q, j_);
        default:
            return translation_dq(q, i_);
    }
}

class ArmWithOffsets : public ::testing::Test
{
protected:
    ArmWithOffsets()
    {
        for (int i = 0; i < 6; i++)
        {
            before_.push_back(rotation_dq(0.3 + 0.2 * i, i % 2 == 0 ? i_ : j_) * translation_dq(0.1 * (i + 1), k_));
            after_.push_back(translation_dq(0.05 * (i + 1), i_) * rotation_dq(-0.4 + 0.1 * i, k_));
        }
        q_.resize(6);
        q_ << 0.3, -0.2, 0.7, 0.15, -1.1, 0.25;
        q_dot_.resize(6);
        q_dot_ << 0.5, 0.1, -0.8, -0.3, 0.9, 0.2;
    }

    SerialManipulatorSimulatorFriendly arm() const { return {before_, after_, ALL_TYPES}; }

    std::vector<DQ> before_;
    std::vector<DQ> after_;
    Eigen::VectorXd q_;
    Eigen::VectorXd q_dot_;
};
}  // namespace

TEST(SerialManipulatorSimulatorFriendly, NeedsOneOffsetPairPerJoint)
{
    const std::vector<DQ> one{DQ(1)};
    const std::vector<DQ> two{DQ(1), DQ(1)};
    const std::vector<ActuationType> types{ActuationType::RX, ActuationType::RY};
    EXPECT_THROW(SerialManipulatorSimulatorFriendly(one, two, types), std::runtime_error);
    EXPECT_THROW(SerialManipulatorSimulatorFriendly(two, one, types), std::runtime_error);
    EXPECT_NO_THROW(SerialManipulatorSimulatorFriendly(two, two, types));
}

TEST_F(ArmWithOffsets, HasDefaultJointLimits)
{
    EXPECT_EQ(arm().get_dim_configuration_space(), 6);
    EXPECT_EQ(arm().get_lower_q_limit(), Eigen::VectorXd::Constant(6, -10.0));
    EXPECT_EQ(arm().get_upper_q_limit(), Eigen::VectorXd::Constant(6, 10.0));
}

TEST_F(ArmWithOffsets, ForwardKinematicsIsTheProductOfTheJoints)
{
    DQ expected(1);
    for (int i = 0; i < 6; i++)
    {
        expected = expected * before_[i] * actuation(ALL_TYPES[i], q_(i)) * after_[i];
        EXPECT_LT((vec8(arm().raw_fkm(q_, i)) - vec8(expected)).norm(), 1e-12) << "link " << i;
    }
}

TEST_F(ArmWithOffsets, JacobianMatchesFiniteDifferences)
{
    const auto robot = arm();
    for (int link = 0; link < 6; link++)
    {
        Eigen::MatrixXd expected(8, link + 1);
        for (int i = 0; i <= link; i++)
        {
            const Eigen::VectorXd step = STEP * Eigen::VectorXd::Unit(6, i);
            expected.col(i) =
                (vec8(robot.raw_fkm(q_ + step, link)) - vec8(robot.raw_fkm(q_ - step, link))) / (2 * STEP);
        }
        EXPECT_LT((robot.raw_pose_jacobian(q_, link) - expected).norm(), TOLERANCE) << "link " << link;
    }
}

TEST_F(ArmWithOffsets, JacobianDerivativeMatchesFiniteDifferences)
{
    const auto robot = arm();
    for (int link = 0; link < 6; link++)
    {
        const Eigen::MatrixXd expected =
            (robot.raw_pose_jacobian(q_ + STEP * q_dot_, link) - robot.raw_pose_jacobian(q_ - STEP * q_dot_, link)) /
            (2 * STEP);
        EXPECT_LT((robot.raw_pose_jacobian_derivative(q_, q_dot_, link) - expected).norm(), TOLERANCE)
            << "link " << link;
    }
}
