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

TEST(DbusMessageListenerTest, ExternalMfdMessagePrefixedOnLine3ScrollsAndPersists) {
    NiceMock<x52::testing::MockX52Device> dev;
    x52::engine::MfdPresenter presenter(dev);

    presenter.UpdateDisplay(false, false, true, "Cessna 172");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(2, "IFR-1: COM1")).Times(1);
    presenter.ShowIfr1Message("COM1");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // "IFR-1: LIGHTING CONTROLS" is 24 chars (> 16), so it scrolls on line 3
    // and never times out.
    EXPECT_CALL(dev, SetMfdLine(2, "IFR-1: LIGHTING ")).Times(1);
    presenter.ShowIfr1Message("LIGHTING CONTROLS");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(2, "FR-1: LIGHTING C")).Times(1);
    presenter.Update(1.05f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Advancing past the 4 s action timeout does not clear line 3; it keeps scrolling.
    EXPECT_CALL(dev, SetMfdLine(2, testing::_)).Times(testing::AtLeast(1));
    presenter.Update(5.0f);
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Button Info temporarily overrides line 3, then restores the IFR-1 message.
    EXPECT_CALL(dev, SetMfdLine(0, "Cessna 172")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "[Button Info]")).Times(1);
    presenter.UpdateDisplay(false, true, true, "Cessna 172");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    EXPECT_CALL(dev, SetMfdLine(0, "Cessna 172")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "IFR-1: LIGHTING ")).Times(1);
    presenter.UpdateDisplay(false, false, true, "Cessna 172");
    ::testing::Mock::VerifyAndClearExpectations(&dev);

    // Unloading the aircraft clears the stored IFR-1 message.
    EXPECT_CALL(dev, SetMfdLine(0, "X52 Pro Config")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(1, "Copyright 2026")).Times(1);
    EXPECT_CALL(dev, SetMfdLine(2, "Kyle D. Ross")).Times(1);
    presenter.UpdateDisplay(false, false, false);
}

} // namespace
