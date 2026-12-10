// Regression coverage for capacity-one MPSC and SPMC publication.
//
// A correct capacity-one slot has distinct empty and published states.
// The previous sequence encoding used pos + 1 for publication and
// pos + Capacity for recycling. Those values are identical when
// Capacity is 1, so a second push overwrites a slot the consumer
// still owns.

#include <mpsc/RingBuffer.h>
#include <spmc/RingBuffer.h>

#include <gtest/gtest.h>

TEST(MpscCapacityOne, SecondPushDoesNotOverwriteUnreadSlot)
{
    ouroboros::mpsc::RingBuffer<int, 1> ring;
    ASSERT_TRUE(ring.push(1));
    ASSERT_FALSE(ring.push(2));

    int value = 0;
    ASSERT_TRUE(ring.pop(value));
    EXPECT_EQ(value, 1);
    EXPECT_FALSE(ring.pop(value));
}

TEST(SpmcCapacityOne, SecondPushDoesNotOverwriteUnreadSlot)
{
    ouroboros::spmc::RingBuffer<int, 1> ring;
    ASSERT_TRUE(ring.push(1));
    ASSERT_FALSE(ring.push(2));

    int value = 0;
    ASSERT_TRUE(ring.pop(value));
    EXPECT_EQ(value, 1);
    EXPECT_FALSE(ring.pop(value));
}
