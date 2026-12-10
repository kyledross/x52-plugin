/*
 * Copyright 2026 Kyle D. Ross
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "MockX52Device.h"
#include "engine/MfdPresenter.h"
#include "ipc/DbusMessageListener.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <string>

namespace {

using ::testing::_;
using ::testing::NiceMock;

TEST(DbusMessageListenerTest, LifecycleWithoutSessionBus) {
    x52::ipc::DbusMessageListener listener;
    listener.Start();
    EXPECT_TRUE(listener.DrainMessages().empty());
    listener.Stop();
    listener.Stop();
}

TEST(DbusMessageListenerTest, QueueBoundsAndDrainsMessages) {
    x52::ipc::DbusMessageListener listener;
    listener.EnqueueMessageForTest("");
    EXPECT_TRUE(listener.DrainMessages().empty());

    for (std::size_t i = 0; i < x52::ipc::DbusMessageListener::kMaxQueueSize + 5; ++i) {
        listener.EnqueueMessageForTest("MSG_" + std::to_string(i));
    }

    const auto drained = listener.DrainMessages();
    ASSERT_EQ(drained.size(), x52::ipc::DbusMessageListener::kMaxQueueSize);
    EXPECT_EQ(drained.front(), "MSG_5");
    EXPECT_EQ(drained.back(), "MSG_36");
    EXPECT_TRUE(listener.DrainMessages().empty());
}

TEST(DbusMessageListenerTest, ExternalMfdMessageScrollsAndClears) {
    NiceMock<x52::testing::MockX52Device> dev;
    x52::engine::MfdPresenter presenter(dev);

    presenter.UpdateDisplay(false, false, true, "Cessna 172");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // "LIGHTING CONTROLS" is 17 chars: maxOffset = 1, cycle = 1.0s + 0*0.33s + 2.0s = 3.0s;
    // minDisplaySec is max(4.0s, 3.0s) = 4.0s.
    EXPECT_CALL(dev, SetMfdLine(1, "LIGHTING CONTROL")).Times(1);
    presenter.ShowAction("LIGHTING CONTROLS");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "IGHTING CONTROLS")).Times(1);
    presenter.Update(1.05f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    presenter.Update(3.0f);
}

} // namespace
